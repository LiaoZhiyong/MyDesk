#include "appstate.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSet>
#include <QThread>
#include <QUuid>

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <objbase.h>

#include <algorithm>

namespace {

const char *const kGroupColors[] = {
    "#1f8f76", "#d2673b", "#3374d1", "#695ad6", "#c65383", "#b3872f"
};

struct ComScope {
    HRESULT hr;
    ComScope() { hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); }
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

QString iconCacheDir()
{
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty())
        base = QDir::tempPath();
    return QDir(base).filePath(QStringLiteral("MyDesk/icons"));
}

QString shellErrorText(const QString &prefix, INT_PTR code)
{
    return QStringLiteral("%1（系统错误码 %2）").arg(prefix).arg(static_cast<int>(code));
}

// Convert HICON via DrawIconEx into a freshly allocated 32bpp DIB section. Unlike GetDIBits on
// an HICON's internal color bitmap (which may be partial, device-dependent or alpha-inconsistent),
// DrawIconEx renders the complete icon with its alpha mask deterministically.
QImage imageFromHIcon(HICON hIcon, int size)
{
    if (!hIcon || size <= 0) return QImage();
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage result;
    if (dib && bits && memDc) {
        memset(bits, 0, static_cast<size_t>(size) * size * 4);
        HBITMAP old = static_cast<HBITMAP>(SelectObject(memDc, dib));
        if (DrawIconEx(memDc, 0, 0, hIcon, size, size, 0, nullptr, DI_NORMAL)) {
            result = QImage(static_cast<uchar *>(bits), size, size, size * 4,
                            QImage::Format_ARGB32_Premultiplied).copy();
        }
        SelectObject(memDc, old);
        DeleteObject(dib);
    }
    if (memDc) DeleteDC(memDc);
    if (screenDc) ReleaseDC(nullptr, screenDc);

    if (!result.isNull()) {
        bool anyAlpha = false;
        for (int y = 0; y < result.height() && !anyAlpha; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(result.constScanLine(y));
            for (int x = 0; x < result.width(); ++x) {
                if (qAlpha(line[x]) != 0) { anyAlpha = true; break; }
            }
        }
        if (!anyAlpha) result = QImage();
    }
    return result;
}

QImage imageFromHBitmap(HBITMAP hbm)
{
    if (!hbm) return QImage();
    BITMAP bmp{};
    if (!GetObjectW(hbm, sizeof(bmp), &bmp) || bmp.bmWidth <= 0 || bmp.bmHeight <= 0)
        return QImage();

    // Draw into a zero-initialized 32bpp DIB section via BitBlt: avoids partial GetDIBits reads
    // leaving uninitialized/black pixels in the destination QImage.
    const int w = bmp.bmWidth, h = bmp.bmHeight;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HDC dstDc = CreateCompatibleDC(screenDc);
    HDC srcDc = CreateCompatibleDC(screenDc);
    HBITMAP dib = (dstDc && srcDc) ? CreateDIBSection(dstDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    QImage img;
    if (dib && bits) {
        HBITMAP oldDst = static_cast<HBITMAP>(SelectObject(dstDc, dib));
        HBITMAP oldSrc = static_cast<HBITMAP>(SelectObject(srcDc, hbm));
        if (oldDst && oldSrc && BitBlt(dstDc, 0, 0, w, h, srcDc, 0, 0, SRCCOPY)) {
            img = QImage(static_cast<const uchar *>(bits), w, h, w * 4,
                         QImage::Format_ARGB32_Premultiplied).copy();
        }
        if (oldSrc) SelectObject(srcDc, oldSrc);
        if (oldDst) SelectObject(dstDc, oldDst);
        DeleteObject(dib);
    }
    if (srcDc) DeleteDC(srcDc);
    if (dstDc) DeleteDC(dstDc);
    if (screenDc) ReleaseDC(nullptr, screenDc);
    if (img.isNull()) return QImage();

    bool anyAlpha = false;
    for (int y = 0; y < img.height() && !anyAlpha; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(line[x]) != 0) { anyAlpha = true; break; }
        }
    }
    if (!anyAlpha) return QImage();
    return img;
}

QImage extractShellIcon(const QString &nativePath, int size)
{
    ComScope com;
    IShellItemImageFactory *factory = nullptr;
    const QString native = QDir::toNativeSeparators(nativePath);
    HRESULT hr = SHCreateItemFromParsingName(
        reinterpret_cast<LPCWSTR>(native.utf16()), nullptr,
        IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) return QImage();

    SIZE sz{size, size};
    HBITMAP hbm = nullptr;
    hr = factory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hbm);
    factory->Release();
    if (FAILED(hr) || !hbm) return QImage();

    QImage img = imageFromHBitmap(hbm);
    DeleteObject(hbm);
    return img;
}

struct FileStamp {
    qint64 mtimeMs = -1;
    qint64 size = -1;
    bool valid = false;
};

// GetFileAttributesExW reads the physical file itself. QFileInfo on Windows resolves .lnk
// shortcuts to their target, which would keep using a stale cache entry when the shortcut
// is edited but the target executable is unchanged.
FileStamp fileStampForPath(const QString &path)
{
    FileStamp stamp;
    if (path.trimmed().isEmpty()) return stamp;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    const QString native = QDir::toNativeSeparators(path);
    if (!GetFileAttributesExW(reinterpret_cast<LPCWSTR>(native.utf16()),
                              GetFileExInfoStandard, &data))
        return stamp;
    const ULONGLONG ticks = (static_cast<ULONGLONG>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                            static_cast<ULONGLONG>(data.ftLastWriteTime.dwLowDateTime);
    stamp.mtimeMs = static_cast<qint64>(ticks / 10000ULL) - 11644473600000LL;
    const ULONGLONG bytes = (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) |
                            static_cast<ULONGLONG>(data.nFileSizeLow);
    stamp.size = static_cast<qint64>(bytes);
    stamp.valid = true;
    return stamp;
}

QString stampString(const FileStamp &stamp)
{
    return stamp.valid
               ? QStringLiteral("%1:%2").arg(stamp.mtimeMs).arg(stamp.size)
               : QStringLiteral("missing");
}

QString cleanIconPath(const QString &raw)
{
    QString path = raw.trimmed();
    if (path.size() >= 2 && path.startsWith('"') && path.endsWith('"'))
        path = path.mid(1, path.size() - 2).trimmed();
    return path;
}

QString iconDependencySignature(const AppEntry &entry, qint64 *newestMtimeMs)
{
    QString signature;
    qint64 newest = -1;
    auto appendPath = [&](const QString &path) {
        const FileStamp stamp = fileStampForPath(cleanIconPath(path));
        if (stamp.valid && stamp.mtimeMs > newest) newest = stamp.mtimeMs;
        signature += stampString(stamp);
        signature += QLatin1Char('|');
    };
    appendPath(entry.filePath);
    appendPath(entry.target);
    appendPath(entry.iconSource);
    signature += QStringLiteral("idx:%1").arg(entry.iconIndex);
    if (newestMtimeMs) *newestMtimeMs = newest;
    return signature;
}

struct CachedIcon {
    QString signature;
    QImage image;
};

QHash<QString, CachedIcon> &iconMemoryCache()
{
    static QHash<QString, CachedIcon> cache;
    return cache;
}

QMutex &iconCacheMutex()
{
    static QMutex mutex;
    return mutex;
}

QImage iconForEntry(const AppEntry &entry, const QFileInfo &info)
{
    const QString key = entry.id;
    qint64 newestMtimeMs = -1;
    const QString signature = iconDependencySignature(entry, &newestMtimeMs);

    {
        QMutexLocker locker(&iconCacheMutex());
        auto &cache = iconMemoryCache();
        auto it = cache.find(key);
        if (it != cache.end() && it->signature == signature && !it->image.isNull())
            return it->image;
    }

    // Keep the legacy filename formula (QFileInfo metadata + |256|v2) so existing cache files
    // stay valid; shortcut/target changes are detected through the dependency signature.
    const qint64 mtime = info.lastModified().toMSecsSinceEpoch();
    const qint64 size = info.size();
    QCryptographicHash hash(QCryptographicHash::Md5);
    hash.addData(entry.id.toUtf8());
    hash.addData("|");
    hash.addData(QByteArray::number(mtime));
    hash.addData("|");
    hash.addData(QByteArray::number(size));
    hash.addData("|256|v2");
    const QString diskFile = QDir(iconCacheDir()).filePath(
        QString::fromLatin1(hash.result().toHex()) + QStringLiteral(".png"));

    QImage img;
    if (QFileInfo::exists(diskFile)) {
        const qint64 cachedMtime = QFileInfo(diskFile).lastModified().toMSecsSinceEpoch();
        const bool stale = newestMtimeMs >= 0 && cachedMtime < newestMtimeMs;
        if (stale) QFile::remove(diskFile);
        else img.load(diskFile, "PNG");
    }
    if (img.isNull()) {
        img = extractShellIcon(entry.filePath, 256);
        if (!img.isNull()) {
            QDir().mkpath(iconCacheDir());
            QSaveFile out(diskFile);
            if (out.open(QIODevice::WriteOnly)) {
                img.save(&out, "PNG");
                out.commit();
            }
        }
    }

    if (!img.isNull()) {
        QMutexLocker locker(&iconCacheMutex());
        iconMemoryCache().insert(key, CachedIcon{signature, img});
    }
    return img;
}

bool isOpaqueTileIconUncached(const QImage &img)
{
    if (img.isNull()) return false;
    // Square artwork (Photoshop, Illustrator, draw.io, ...) may have slightly transparent
    // rounded corners in its 256px source; use opaque coverage instead of corner pixels.
    const QImage scaled = img.width() > 32 || img.height() > 32
                              ? img.scaled(32, 32, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              : img;
    const QImage sample = scaled.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (sample.isNull() || sample.width() <= 0 || sample.height() <= 0) return false;
    int opaque = 0;
    for (int y = 0; y < sample.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(sample.constScanLine(y));
        for (int x = 0; x < sample.width(); ++x) {
            if (qAlpha(line[x]) > 128) ++opaque;
        }
    }
    return opaque >= sample.width() * sample.height() * 0.80;
}

bool isOpaqueTileIcon(const QImage &img)
{
    if (img.isNull()) return false;
    static QHash<qint64, bool> cache;
    static QMutex mutex;
    const qint64 key = img.cacheKey();
    {
        QMutexLocker locker(&mutex);
        auto it = cache.constFind(key);
        if (it != cache.constEnd()) return it.value();
    }
    const bool opaque = isOpaqueTileIconUncached(img);
    {
        QMutexLocker locker(&mutex);
        if (cache.size() > 512) cache.clear();
        cache.insert(key, opaque);
    }
    return opaque;
}

struct CachedMetadata {
    QString signature;
    QString category;
    QString target;
    QString arguments;
    QString workingDir;
    QString iconSource;
    int iconIndex = 0;
};

QHash<QString, CachedMetadata> &metadataCache()
{
    static QHash<QString, CachedMetadata> cache;
    return cache;
}

QMutex &metadataCacheMutex()
{
    static QMutex mutex;
    return mutex;
}

bool resolveShellLink(AppEntry &entry)
{
    bool loaded = false;
    ComScope com;
    IShellLinkW *link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkW, reinterpret_cast<void **>(&link));
    if (FAILED(hr) || !link) return false;

    IPersistFile *persist = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persist))) && persist) {
        const QString native = QDir::toNativeSeparators(entry.filePath);
        if (SUCCEEDED(persist->Load(reinterpret_cast<LPCOLESTR>(native.utf16()), STGM_READ))) {
            loaded = true;
            wchar_t buffer[1024] = {0};
            QString target;
            if (SUCCEEDED(link->GetPath(buffer, 1024, nullptr, 0)) && buffer[0]) {
                target = QString::fromWCharArray(buffer);
            } else {
                for (wchar_t &c : buffer) c = 0;
                if (SUCCEEDED(link->GetPath(buffer, 1024, nullptr, SLGP_RAWPATH)) && buffer[0])
                    target = QString::fromWCharArray(buffer);
            }
            if (target.contains(QLatin1Char('%'))) {
                const QString nativeTarget = QDir::toNativeSeparators(target);
                QVector<wchar_t> expanded(32768, L'\0');
                const DWORD len = ExpandEnvironmentStringsW(
                    reinterpret_cast<LPCWSTR>(nativeTarget.utf16()),
                    expanded.data(), static_cast<DWORD>(expanded.size()));
                if (len > 0 && len <= static_cast<DWORD>(expanded.size()))
                    target = QString::fromWCharArray(expanded.data());
            }
            if (!target.isEmpty()) entry.target = target;

            for (wchar_t &c : buffer) c = 0;
            if (SUCCEEDED(link->GetArguments(buffer, 1024)))
                entry.arguments = QString::fromWCharArray(buffer);
            for (wchar_t &c : buffer) c = 0;
            if (SUCCEEDED(link->GetWorkingDirectory(buffer, 1024)))
                entry.workingDir = QString::fromWCharArray(buffer);

            for (wchar_t &c : buffer) c = 0;
            int iconIndex = 0;
            if (SUCCEEDED(link->GetIconLocation(buffer, 1024, &iconIndex))) {
                entry.iconSource = QString::fromWCharArray(buffer);
                entry.iconIndex = iconIndex;
            }
        }
        persist->Release();
    }
    link->Release();
    return loaded;
}

QString decodeInternetShortcutText(const QByteArray &raw)
{
    auto ucharAt = [&](int i) { return static_cast<uchar>(raw.at(i)); };
    if (raw.size() >= 2 && ucharAt(0) == 0xFF && ucharAt(1) == 0xFE) {
        QString out;
        for (int i = 2; i + 1 < raw.size(); i += 2) {
            const ushort ch = static_cast<ushort>(ucharAt(i) | (ucharAt(i + 1) << 8));
            out.append(QChar(ch));
        }
        return out;
    }
    if (raw.size() >= 2 && ucharAt(0) == 0xFE && ucharAt(1) == 0xFF) {
        QString out;
        for (int i = 2; i + 1 < raw.size(); i += 2) {
            const ushort ch = static_cast<ushort>((ucharAt(i) << 8) | ucharAt(i + 1));
            out.append(QChar(ch));
        }
        return out;
    }
    if (raw.size() >= 3 && ucharAt(0) == 0xEF && ucharAt(1) == 0xBB && ucharAt(2) == 0xBF)
        return QString::fromUtf8(raw.constData() + 3, raw.size() - 3);

    // No BOM: prefer UTF-8 when the byte sequence is valid, otherwise fall back to ANSI.
    QString text = QString::fromUtf8(raw.constData(), raw.size());
    if (text.toUtf8() != raw)
        text = QString::fromLocal8Bit(raw);
    return text;
}

bool resolveInternetShortcut(AppEntry &entry)
{
    QFile file(entry.filePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    QString text = decodeInternetShortcutText(file.readAll());
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const int eq = line.indexOf('=');
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed().toLower();
        const QString value = line.mid(eq + 1).trimmed();
        if (key == QStringLiteral("url")) entry.target = value;
        else if (key == QStringLiteral("iconfile")) entry.iconSource = value;
        else if (key == QStringLiteral("iconindex")) entry.iconIndex = value.toInt();
    }
    return true;
}

AppEntry buildEntry(const QFileInfo &info)
{
    AppEntry entry;
    entry.filePath = QDir::toNativeSeparators(info.absoluteFilePath());
    entry.id = Backend::normalizedId(info.absoluteFilePath());
    const QString suffix = info.suffix().toLower();
    // Keep hiding launcher extensions so names stay clean; show the full filename with
    // extension for ordinary files so different types with the same stem remain distinct.
    entry.name = (suffix == QStringLiteral("lnk") || suffix == QStringLiteral("url") ||
                  suffix == QStringLiteral("exe"))
                     ? info.completeBaseName()
                     : info.fileName();
    if (entry.name.isEmpty()) entry.name = info.fileName();

    const QString metaSignature = stampString(fileStampForPath(info.absoluteFilePath()));
    bool metadataHit = false;
    {
        QMutexLocker locker(&metadataCacheMutex());
        auto it = metadataCache().constFind(entry.id);
        if (it != metadataCache().constEnd() && it->signature == metaSignature) {
            entry.category = it->category;
            entry.target = it->target;
            entry.arguments = it->arguments;
            entry.workingDir = it->workingDir;
            entry.iconSource = it->iconSource;
            entry.iconIndex = it->iconIndex;
            metadataHit = true;
        }
    }
    if (!metadataHit) {
        bool metadataOk = true;
        if (suffix == QStringLiteral("lnk")) {
            entry.category = QStringLiteral("快捷方式");
            metadataOk = resolveShellLink(entry);
        } else if (suffix == QStringLiteral("url")) {
            entry.category = QStringLiteral("网址快捷方式");
            metadataOk = resolveInternetShortcut(entry);
        } else if (suffix == QStringLiteral("exe")) {
            entry.category = QStringLiteral("程序");
            entry.target = entry.filePath;
        } else {
            entry.category = suffix.isEmpty()
                                 ? QStringLiteral("文件")
                                 : QStringLiteral("%1 文件").arg(info.suffix().toUpper());
            entry.target = entry.filePath;
        }
        if (metadataOk) {
            CachedMetadata meta;
            meta.signature = metaSignature;
            meta.category = entry.category;
            meta.target = entry.target;
            meta.arguments = entry.arguments;
            meta.workingDir = entry.workingDir;
            meta.iconSource = entry.iconSource;
            meta.iconIndex = entry.iconIndex;
            QMutexLocker locker(&metadataCacheMutex());
            metadataCache().insert(entry.id, meta);
        }
    }

    entry.icon = iconForEntry(entry, info);
    entry.iconOpaque = isOpaqueTileIcon(entry.icon);
    return entry;
}

QImage extractStockFolderIcon()
{
    ComScope com;
    SHSTOCKICONINFO info{};
    info.cbSize = sizeof(info);
    if (FAILED(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICON | SHGSI_LARGEICON, &info)) || !info.hIcon)
        return QImage();

    QImage img = imageFromHIcon(info.hIcon, GetSystemMetrics(SM_CXICON));
    DestroyIcon(info.hIcon);
    return img;
}

QImage folderIconFor(const QString &path)
{
    static QHash<QString, QImage> cache;
    static QMutex mutex;
    const QString key = QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
    {
        QMutexLocker locker(&mutex);
        auto it = cache.constFind(key);
        if (it != cache.constEnd() && !it->isNull()) return it.value();
    }

    // Use the system shell's own folder icon (256px source). Right after worker threads
    // initialize COM, the first few shell image extractions can fail transiently; retry with a
    // short backoff so cold-start rows do not end up with a different fallback icon style.
    QImage img;
    for (int attempt = 0; attempt < 4 && img.isNull(); ++attempt) {
        if (attempt > 0) QThread::msleep(40);
        img = extractShellIcon(path, 256);
    }
    if (img.isNull()) {
        // Shared stock fallback (cached once) keeps all fallback folders visually consistent.
        static QImage sharedStockIcon;
        QMutexLocker locker(&mutex);
        if (sharedStockIcon.isNull()) sharedStockIcon = extractStockFolderIcon();
        img = sharedStockIcon;
    }
    if (!img.isNull()) {
        QMutexLocker locker(&mutex);
        if (cache.size() > 512) cache.clear();
        cache.insert(key, img);
    }
    return img;
}

void scanGroupImpl(Group &group)
{
    group.apps.clear();
    group.dirs.clear();
    group.exists = false;
    group.scanning = false;
    if (group.path.trimmed().isEmpty()) return;

    QDir dir(group.path);
    if (!dir.exists()) return;
    group.exists = true;

    const QFileInfoList infos = dir.entryInfoList(
        QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable,
        QDir::Name | QDir::IgnoreCase);

    for (const QFileInfo &info : infos) {
        const QString nativePath = QDir::toNativeSeparators(info.absoluteFilePath());
        const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(nativePath.utf16()));
        if (attrs != INVALID_FILE_ATTRIBUTES &&
            (attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) {
            continue;
        }
        if (info.isDir()) {
            DirEntry entry{info.fileName(), QDir::toNativeSeparators(info.absoluteFilePath()), QImage(), false};
            entry.icon = folderIconFor(entry.path);
            entry.iconOpaque = isOpaqueTileIcon(entry.icon);
            group.dirs.append(entry);
            continue;
        }
        group.apps.append(buildEntry(info));
    }
}

} // namespace

namespace Backend {

QString defaultConfigPath()
{
    const QString env = qEnvironmentVariable("MYDESK_CONFIG");
    if (!env.trimmed().isEmpty())
        return QDir::cleanPath(env.trimmed());
    QString base = qEnvironmentVariable("APPDATA");
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir(base).filePath(QStringLiteral("MyDesk/config.json"));
}

LoadResult loadConfig(AppState &state, QString *error)
{
    QFile file(state.configPath);
    if (!file.exists()) {
        state.groups.clear();
        state.viewMode = ViewMode::List;
        state.pinned = false;
        state.singleClickLaunch = false;
        state.fontFamily.clear();
        state.fontSize = 12;
        state.autoCheckUpdate = true;
        state.placement = WindowPlacement();
        return LoadResult::Missing;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法读取配置文件：%1").arg(state.configPath);
        return LoadResult::Error;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        const QString reason = parseError.error != QJsonParseError::NoError
                                   ? parseError.errorString()
                                   : QStringLiteral("根节点不是 JSON 对象");
        if (error) *error = QStringLiteral("配置文件格式有误：%1").arg(reason);
        return LoadResult::Error;
    }

    AppState next;
    next.configPath = state.configPath;
    const QJsonObject root = doc.object();
    next.viewMode = root.value(QStringLiteral("view")).toString() == QStringLiteral("grid")
                        ? ViewMode::Grid
                        : ViewMode::List;
    next.pinned = root.value(QStringLiteral("pinned")).toBool(false);
    next.singleClickLaunch = root.value(QStringLiteral("launchMode")).toString() == QStringLiteral("single");
    next.fontFamily = root.value(QStringLiteral("fontFamily")).toString().trimmed();
    next.fontSize = qBound(10, root.value(QStringLiteral("fontSize")).toInt(12), 20);
    next.autoCheckUpdate = root.value(QStringLiteral("autoCheckUpdate")).toBool(true);

    const QJsonValue windowValue = root.value(QStringLiteral("window"));
    if (windowValue.isObject()) {
        const QJsonObject win = windowValue.toObject();
        WindowPlacement p;
        p.dockedTop = win.value(QStringLiteral("dockedTop")).toBool(false);
        p.dockedCollapsed = p.dockedTop && win.value(QStringLiteral("dockedCollapsed")).toBool(false);
        p.screenName = win.value(QStringLiteral("screenName")).toString();
        p.centerXRatio = win.value(QStringLiteral("centerXRatio")).toDouble(0.5);
        p.centerYRatio = win.value(QStringLiteral("centerYRatio")).toDouble(0.5);
        p.widthRatio = win.value(QStringLiteral("widthRatio")).toDouble(0.0);
        p.heightRatio = win.value(QStringLiteral("heightRatio")).toDouble(0.0);
        p.valid = p.widthRatio >= 0.05 && p.widthRatio <= 2.0 &&
                  p.heightRatio >= 0.05 && p.heightRatio <= 2.0 &&
                  p.centerXRatio >= -0.5 && p.centerXRatio <= 1.5 &&
                  p.centerYRatio >= -0.5 && p.centerYRatio <= 1.5;
        next.placement = p;
    }

    const QJsonArray groups = root.value(QStringLiteral("groups")).toArray();
    for (const QJsonValue &value : groups) {
        const QJsonObject obj = value.toObject();
        Group group;
        group.id = obj.value(QStringLiteral("id")).toString();
        if (group.id.isEmpty()) group.id = createGroupId();
        group.name = obj.value(QStringLiteral("name")).toString().trimmed();
        group.path = obj.value(QStringLiteral("path")).toString().trimmed();
        group.expanded = obj.value(QStringLiteral("expanded")).toBool(true);
        group.viewMode = obj.contains(QStringLiteral("view"))
                             ? (obj.value(QStringLiteral("view")).toString() == QStringLiteral("grid")
                                    ? ViewMode::Grid : ViewMode::List)
                             : next.viewMode;
        if (group.name.isEmpty() && group.path.isEmpty()) continue;
        if (group.name.isEmpty()) group.name = QFileInfo(group.path).fileName();
        normalizeGroupPath(group);
        next.groups.append(group);
    }

    // Legacy favorites/recent entries in older config files are ignored.
    assignGroupColors(next);
    state = next;
    return LoadResult::Loaded;
}

bool saveConfig(const AppState &state, QString *error)
{
    const QString path = state.configPath.isEmpty() ? defaultConfigPath() : state.configPath;
    if (QFileInfo(path).absolutePath().isEmpty()) {
        if (error) *error = QStringLiteral("配置路径无效。");
        return false;
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error) *error = QStringLiteral("无法创建配置目录。");
        return false;
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("view"), state.viewMode == ViewMode::Grid ? QStringLiteral("grid") : QStringLiteral("list"));
    root.insert(QStringLiteral("pinned"), state.pinned);
    root.insert(QStringLiteral("launchMode"), state.singleClickLaunch ? QStringLiteral("single") : QStringLiteral("double"));
    root.insert(QStringLiteral("fontFamily"), state.fontFamily);
    root.insert(QStringLiteral("fontSize"), qBound(10, state.fontSize, 20));
    root.insert(QStringLiteral("autoCheckUpdate"), state.autoCheckUpdate);
    if (state.placement.valid) {
        QJsonObject win;
        win.insert(QStringLiteral("centerXRatio"), state.placement.centerXRatio);
        win.insert(QStringLiteral("centerYRatio"), state.placement.centerYRatio);
        win.insert(QStringLiteral("widthRatio"), state.placement.widthRatio);
        win.insert(QStringLiteral("heightRatio"), state.placement.heightRatio);
        win.insert(QStringLiteral("dockedTop"), state.placement.dockedTop);
        win.insert(QStringLiteral("dockedCollapsed"), state.placement.dockedCollapsed);
        win.insert(QStringLiteral("screenName"), state.placement.screenName);
        root.insert(QStringLiteral("window"), win);
    }

    QJsonArray groups;
    for (const Group &group : state.groups) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), group.id);
        obj.insert(QStringLiteral("name"), group.name);
        obj.insert(QStringLiteral("path"), group.path);
        obj.insert(QStringLiteral("expanded"), group.expanded);
        obj.insert(QStringLiteral("view"), group.viewMode == ViewMode::Grid ? QStringLiteral("grid") : QStringLiteral("list"));
        groups.append(obj);
    }
    root.insert(QStringLiteral("groups"), groups);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("无法写入配置文件：%1").arg(path);
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error) *error = QStringLiteral("保存配置文件失败：%1").arg(path);
        return false;
    }
    return true;
}

void assignGroupColors(AppState &state)
{
    const int count = static_cast<int>(sizeof(kGroupColors) / sizeof(kGroupColors[0]));
    for (int i = 0; i < state.groups.size(); ++i)
        state.groups[i].color = QString::fromLatin1(kGroupColors[i % count]);
}

void normalizeGroupPath(Group &group)
{
    QString path = group.path.trimmed();
    if (path.isEmpty()) return;
    path = QDir::cleanPath(QDir::fromNativeSeparators(path));
    while (path.size() > 3 && path.endsWith('/')) path.chop(1);
    group.path = QDir::toNativeSeparators(path);
}

void scanGroup(Group &group)
{
    scanGroupImpl(group);
}

void scanAllGroups(AppState &state)
{
    assignGroupColors(state);
    for (Group &group : state.groups) scanGroupImpl(group);
}

int uniqueAppCount(const AppState &state)
{
    QSet<QString> ids;
    for (const Group &group : state.groups)
        for (const AppEntry &app : group.apps) ids.insert(app.id);
    return ids.size();
}

const AppEntry *findApp(const AppState &state, const QString &id)
{
    for (const Group &group : state.groups) {
        for (const AppEntry &app : group.apps) {
            if (app.id == id) return &app;
        }
    }
    return nullptr;
}

AppEntry *findAppMutable(AppState &state, const QString &id)
{
    for (Group &group : state.groups) {
        for (AppEntry &app : group.apps) {
            if (app.id == id) return &app;
        }
    }
    return nullptr;
}

QString normalizedId(const QString &path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
}

QString createGroupId()
{
    return QStringLiteral("g-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
}

QString createGroup(AppState &state, const QString &name, const QString &path)
{
    Group group;
    group.id = createGroupId();
    group.name = name.trimmed();
    group.path = path.trimmed();
    group.expanded = true;
    group.viewMode = state.viewMode;
    normalizeGroupPath(group);
    state.groups.append(group);
    assignGroupColors(state);
    return group.id;
}

bool removeGroup(AppState &state, const QString &groupId)
{
    // Only removes the group from the workspace; the mapped directory and its files stay untouched.
    for (int i = 0; i < state.groups.size(); ++i) {
        if (state.groups[i].id != groupId) continue;
        state.groups.removeAt(i);
        assignGroupColors(state);
        return true;
    }
    return false;
}

bool launchEntry(const AppEntry &entry, QString *error)
{
    QString file = entry.filePath;
    bool usedTarget = false;
    if (!QFileInfo::exists(file) && !entry.target.isEmpty() && QFileInfo::exists(entry.target)) {
        file = entry.target;
        usedTarget = true;
    }
    if (file.isEmpty()) {
        if (error) *error = QStringLiteral("找不到这个应用对应的快捷方式或程序。");
        return false;
    }

    const QString nativeFile = QDir::toNativeSeparators(file);
    const bool isShortcutFile = nativeFile.endsWith(QStringLiteral(".lnk"), Qt::CaseInsensitive) ||
                                nativeFile.endsWith(QStringLiteral(".url"), Qt::CaseInsensitive);
    QString params;
    if (!isShortcutFile && (usedTarget || nativeFile.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)))
        params = entry.arguments;
    QString workDir = entry.workingDir;
    if (!workDir.isEmpty() && !QDir(workDir).exists()) workDir.clear();
    if (workDir.isEmpty() && !isShortcutFile)
        workDir = QFileInfo(file).absolutePath();
    const QString nativeWorkDir = QDir::toNativeSeparators(workDir);

    const HINSTANCE result = ShellExecuteW(
        nullptr, L"open",
        reinterpret_cast<LPCWSTR>(nativeFile.utf16()),
        params.isEmpty() ? nullptr : reinterpret_cast<LPCWSTR>(params.utf16()),
        nativeWorkDir.isEmpty() ? nullptr : reinterpret_cast<LPCWSTR>(nativeWorkDir.utf16()),
        SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        if (error) *error = shellErrorText(QStringLiteral("系统无法启动该应用"), reinterpret_cast<INT_PTR>(result));
        return false;
    }
    return true;
}

bool openFolder(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (path.trimmed().isEmpty() || !info.exists() || !info.isDir()) {
        if (error) *error = QStringLiteral("映射目录不存在或无法访问：%1").arg(path);
        return false;
    }
    const QString native = QDir::toNativeSeparators(info.absoluteFilePath());
    const HINSTANCE result = ShellExecuteW(
        nullptr, L"open",
        reinterpret_cast<LPCWSTR>(native.utf16()),
        nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        if (error) *error = shellErrorText(QStringLiteral("无法打开目录"), reinterpret_cast<INT_PTR>(result));
        return false;
    }
    return true;
}

bool openConfigDirectory(const AppState &state, QString *error)
{
    const QString path = state.configPath.isEmpty() ? defaultConfigPath() : state.configPath;
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (error) *error = QStringLiteral("无法创建配置目录：%1").arg(dir);
        return false;
    }
    return openFolder(dir, error);
}

bool isLaunchAtLoginEnabled(const QString &valueName)
{
    if (valueName.trimmed().isEmpty()) return false;
    const QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                             QSettings::NativeFormat);
    return settings.contains(valueName);
}

bool setLaunchAtLoginEnabled(bool enabled, const QString &executablePath,
                             const QString &valueName, QString *error)
{
    if (valueName.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("开机启动项名称无效。");
        return false;
    }

    QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                       QSettings::NativeFormat);
    if (enabled) {
        QString path = executablePath.trimmed();
        if (path.isEmpty()) path = QCoreApplication::applicationFilePath();
        path = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
        if (path.isEmpty()) {
            if (error) *error = QStringLiteral("无法确定程序路径。");
            return false;
        }
        settings.setValue(valueName, QStringLiteral("\"%1\"").arg(path));
    } else {
        settings.remove(valueName);
    }
    settings.sync();

    if (settings.status() != QSettings::NoError || isLaunchAtLoginEnabled(valueName) != enabled) {
        if (error) *error = QStringLiteral("无法更新 Windows 启动项，请检查系统权限或安全软件设置。");
        return false;
    }
    return true;
}

} // namespace Backend
