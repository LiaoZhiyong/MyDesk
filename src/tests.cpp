#include "appstate.h"
#include "icondraw.h"
#include "updatemanager.h"
#include "version.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QUuid>

#include <windows.h>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool condition, const QString &label)
{
    if (condition) {
        ++g_pass;
    } else {
        ++g_fail;
        QTextStream(stdout) << "FAIL: " << label << "\n";
    }
}

const AppEntry *findByName(const AppState &state, const QString &name)
{
    for (const Group &group : state.groups)
        for (const AppEntry &app : group.apps)
            if (app.name == name) return &app;
    return nullptr;
}

int countIcons(const AppState &state)
{
    int n = 0;
    QSet<QString> seen;
    for (const Group &g : state.groups) {
        for (const AppEntry &a : g.apps) {
            if (seen.contains(a.id)) continue;
            seen.insert(a.id);
            if (!a.icon.isNull() && a.icon.width() >= 96) ++n;
        }
    }
    return n;
}

int countResolvedLinks(const AppState &state)
{
    QSet<QString> seen;
    int n = 0;
    for (const Group &g : state.groups) {
        for (const AppEntry &a : g.apps) {
            if (a.category != QStringLiteral("快捷方式") || seen.contains(a.id)) continue;
            seen.insert(a.id);
            if (a.target.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) ++n;
        }
    }
    return n;
}

QByteArray utf16Bytes(const QString &text, bool littleEndian)
{
    QByteArray out;
    out.reserve(text.size() * 2);
    for (const QChar c : text) {
        const ushort u = c.unicode();
        if (littleEndian) {
            out.append(static_cast<char>(u & 0xFF));
            out.append(static_cast<char>((u >> 8) & 0xFF));
        } else {
            out.append(static_cast<char>((u >> 8) & 0xFF));
            out.append(static_cast<char>(u & 0xFF));
        }
    }
    return out;
}

AppState populatedState(const QString &configPath)
{
    AppState state;
    state.configPath = configPath;
    state.viewMode = ViewMode::Grid;
    state.pinned = true;
    state.singleClickLaunch = true;
    state.fontFamily = QStringLiteral("KeepFont");
    state.fontSize = 15;
    Group g;
    g.id = QStringLiteral("g-keep");
    g.name = QStringLiteral("保留分组");
    g.path = QStringLiteral("D:\\KeepDir");
    g.color = QStringLiteral("#123456");
    state.groups.append(g);
    return state;
}

bool unchangedState(const AppState &state, const AppState &snapshot)
{
    return state.configPath == snapshot.configPath &&
           state.viewMode == snapshot.viewMode &&
           state.pinned == snapshot.pinned &&
           state.singleClickLaunch == snapshot.singleClickLaunch &&
           state.fontFamily == snapshot.fontFamily &&
           state.fontSize == snapshot.fontSize &&
           state.groups.size() == snapshot.groups.size() &&
           !state.groups.isEmpty() &&
           state.groups[0].id == snapshot.groups[0].id &&
           state.groups[0].name == snapshot.groups[0].name &&
           state.groups[0].path == snapshot.groups[0].path &&
           state.groups[0].color == snapshot.groups[0].color;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QTemporaryDir temp;
    check(temp.isValid(), QStringLiteral("temporary directory"));
    const QString tempDir = temp.path();

    // --- 1. Sample data: load, scan, icons --------------------------------
    {
        AppState state;
        state.configPath = QDir(QStringLiteral(MYDESK_SAMPLE_DIR)).filePath(QStringLiteral("config.json"));
        QString error;
        const Backend::LoadResult sampleLoad = Backend::loadConfig(state, &error);
        check(sampleLoad == Backend::LoadResult::Loaded, QStringLiteral("sample config loads"));
        check(state.groups.size() == 5, QStringLiteral("sample has 5 groups"));
        if (sampleLoad != Backend::LoadResult::Loaded || state.groups.size() < 2) {
            QTextStream(stdout) << "FATAL: sample config unavailable; skipping dependent checks\n";
            return 1;
        }

        Backend::scanAllGroups(state);

        int totalGroupApps = 0, totalGroupDirs = 0;
        bool allFoldersHaveIcon = true;
        for (const Group &g : state.groups) {
            check(g.exists, QStringLiteral("group dir exists: ") + g.name);
            totalGroupApps += g.apps.size();
            totalGroupDirs += g.dirs.size();
            for (const DirEntry &dir : g.dirs) {
                if (dir.icon.isNull()) allFoldersHaveIcon = false;
            }
        }
        check(allFoldersHaveIcon && totalGroupDirs == 6, QStringLiteral("folder entries use shell folder icons"));
        check(totalGroupApps == 26, QStringLiteral("sample group entries = 26"));
        check(totalGroupDirs == 6, QStringLiteral("sample subdirectories = 6"));
        check(Backend::uniqueAppCount(state) == 26, QStringLiteral("sample shortcut files = 26"));
        check(countResolvedLinks(state) >= 16, QStringLiteral(".lnk targets resolved >= 16"));
        const int icons = countIcons(state);
        QTextStream(stdout) << "INFO: extracted 256px icons for " << icons << " unique apps\n";
        check(icons >= 16, QStringLiteral("256px shell icons extracted >= 16"));

        const AppEntry *wechat = findByName(state, QStringLiteral("微信"));
        check(wechat != nullptr, QStringLiteral("found 微信"));
        check(wechat && wechat->icon.width() >= 96, QStringLiteral("微信 icon cached"));
        const AppEntry *photoshop = findByName(state, QStringLiteral("Adobe Photoshop 2022"));
        check(photoshop != nullptr, QStringLiteral("found Photoshop"));
        check(photoshop && !photoshop->target.isEmpty(), QStringLiteral("Photoshop .lnk target resolved"));
        check(photoshop && photoshop->iconOpaque, QStringLiteral("Photoshop icon marked opaque"));

        // 2. Save / load round-trip
        state.configPath = QDir(tempDir).filePath(QStringLiteral("roundtrip.json"));
        state.viewMode = ViewMode::Grid;
        state.pinned = true;
        state.singleClickLaunch = true;
        state.autoCheckUpdate = false;
        state.groups[0].viewMode = ViewMode::Grid;
        state.groups[1].viewMode = ViewMode::List;
        const QString newId = Backend::createGroup(state, QStringLiteral("日常工具"), QDir(tempDir).filePath(QStringLiteral("daily")));
        check(!newId.isEmpty(), QStringLiteral("createGroup returns id"));
        check(Backend::saveConfig(state, &error), QStringLiteral("saveConfig succeeds"));
        {
            QFile f(state.configPath);
            check(f.open(QIODevice::ReadOnly), QStringLiteral("saved config readable"));
            const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            check(!root.contains(QStringLiteral("favorites")), QStringLiteral("saved config has no favorites key"));
            check(!root.contains(QStringLiteral("recent")), QStringLiteral("saved config has no recent key"));
        }

        AppState reloaded;
        reloaded.configPath = state.configPath;
        check(Backend::loadConfig(reloaded, &error) == Backend::LoadResult::Loaded, QStringLiteral("reloaded config loads"));
        check(reloaded.groups.size() == 6, QStringLiteral("reloaded 6 groups"));
        if (reloaded.groups.size() < 2) {
            QTextStream(stdout) << "FATAL: round-trip groups missing; aborting safely\n";
            return 1;
        }
        check(reloaded.groups.last().name == QStringLiteral("日常工具"), QStringLiteral("new group name persisted"));
        check(reloaded.groups.last().path == QDir::toNativeSeparators(QDir(tempDir).filePath(QStringLiteral("daily"))),
              QStringLiteral("new group path persisted"));
        check(reloaded.viewMode == ViewMode::Grid && reloaded.pinned,
              QStringLiteral("view/pinned persisted"));
        check(reloaded.singleClickLaunch, QStringLiteral("launchMode persisted"));
        check(!reloaded.autoCheckUpdate, QStringLiteral("autoCheckUpdate=false persisted"));
        check(reloaded.groups[0].viewMode == ViewMode::Grid &&
                  reloaded.groups[1].viewMode == ViewMode::List,
              QStringLiteral("per-group view modes persisted independently"));
        check(reloaded.groups.last().viewMode == ViewMode::Grid,
              QStringLiteral("new group inherits default view mode"));

        // 3. Missing config yields Missing
        AppState missing;
        missing.configPath = QDir(tempDir).filePath(QStringLiteral("does-not-exist.json"));
        check(Backend::loadConfig(missing, &error) == Backend::LoadResult::Missing, QStringLiteral("missing config -> Missing"));
    }

    // --- 4. Real virtual directory: .lnk copy + .url + subdir -------------
    {
        const QString dir = QDir(tempDir).filePath(QStringLiteral("mapped"));
        QDir().mkpath(QDir(dir).filePath(QStringLiteral("subfolder")));
        QFile url(QDir(dir).filePath(QStringLiteral("Example Site.url")));
        check(url.open(QIODevice::WriteOnly), QStringLiteral("write test .url"));
        url.write("[InternetShortcut]\r\nURL=https://example.com/\r\n");
        url.close();

        QFile exe(QDir(dir).filePath(QStringLiteral("Demo Tool.exe")));
        check(exe.open(QIODevice::WriteOnly), QStringLiteral("write test .exe placeholder"));
        exe.write("not a real exe");
        exe.close();

        const QString srcLnk = QDir(QStringLiteral(MYDESK_SAMPLE_DIR)).filePath(QStringLiteral("工作常用/Google Chrome.lnk"));
        QFile::copy(srcLnk, QDir(dir).filePath(QStringLiteral("Chrome Copy.lnk")));

        AppState state;
        state.configPath = QDir(tempDir).filePath(QStringLiteral("mapped-config.json"));
        const QString gid = Backend::createGroup(state, QStringLiteral("测试分组"), dir);
        check(!gid.isEmpty(), QStringLiteral("temp group created"));
        Backend::scanAllGroups(state);
        if (state.groups.isEmpty()) {
            check(false, QStringLiteral("temp group missing after createGroup"));
            return 1;
        }
        const Group &g = state.groups.last();
        check(g.exists, QStringLiteral("temp group exists"));
        check(g.apps.size() == 3, QStringLiteral("temp group has 3 shortcut entries"));
        check(g.dirs.size() == 1 && g.dirs.first().name == QStringLiteral("subfolder"),
              QStringLiteral("temp group lists subfolder"));
        for (const AppEntry &a : g.apps) {
            if (a.name == QStringLiteral("Example Site")) {
                check(a.target == QStringLiteral("https://example.com/"), QStringLiteral(".url target parsed"));
                check(a.category == QStringLiteral("网址快捷方式"), QStringLiteral(".url category"));
            } else if (a.name == QStringLiteral("Chrome Copy")) {
                check(a.category == QStringLiteral("快捷方式"), QStringLiteral(".lnk copy category"));
                check(a.target.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive), QStringLiteral(".lnk copy target resolved"));
            } else if (a.name == QStringLiteral("Demo Tool")) {
                check(a.category == QStringLiteral("程序"), QStringLiteral(".exe category"));
            }
        }
    }

    // --- 4b. All visible file types are listed -----------------------------
    {
        const QString dir = QDir(tempDir).filePath(QStringLiteral("all-types"));
        QDir().mkpath(dir);
        const QStringList names = {
            QStringLiteral("Notes.txt"), QStringLiteral("Archive.zip"),
            QStringLiteral("Sheet.xlsx"), QStringLiteral("Script.bat"),
            QStringLiteral("README")
        };
        for (const QString &name : names) {
            QFile f(QDir(dir).filePath(name));
            check(f.open(QIODevice::WriteOnly), QStringLiteral("write test file ") + name);
            f.write("sample");
            f.close();
        }
        // Hidden/system files stay excluded so desktop.ini does not clutter the drawer.
        const QString hiddenPath = QDir(dir).filePath(QStringLiteral("desktop.ini"));
        QFile hidden(hiddenPath);
        check(hidden.open(QIODevice::WriteOnly), QStringLiteral("write hidden test file"));
        hidden.close();
        SetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(hiddenPath).utf16()),
                           FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);

        // SYSTEM-only file (without HIDDEN) must also be excluded explicitly.
        const QString systemOnlyPath = QDir(dir).filePath(QStringLiteral("SystemOnly.cfg"));
        QFile systemOnly(systemOnlyPath);
        check(systemOnly.open(QIODevice::WriteOnly), QStringLiteral("write system-only test file"));
        systemOnly.write("system");
        systemOnly.close();
        const DWORD sysAttrOk = SetFileAttributesW(
            reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(systemOnlyPath).utf16()),
            FILE_ATTRIBUTE_SYSTEM);
        check(sysAttrOk != 0, QStringLiteral("set FILE_ATTRIBUTE_SYSTEM on test file"));
        const DWORD sysAttrs = GetFileAttributesW(
            reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(systemOnlyPath).utf16()));
        check(sysAttrs != INVALID_FILE_ATTRIBUTES &&
                  (sysAttrs & FILE_ATTRIBUTE_SYSTEM) && !(sysAttrs & FILE_ATTRIBUTE_HIDDEN),
              QStringLiteral("test file has SYSTEM attribute only"));

        AppState state;
        state.configPath = QDir(tempDir).filePath(QStringLiteral("all-types-config.json"));
        Backend::createGroup(state, QStringLiteral("全部类型"), dir);
        Backend::scanAllGroups(state);
        check(!state.groups.isEmpty(), QStringLiteral("all-types group exists"));
        check(!state.groups.isEmpty() && state.groups.last().apps.size() == names.size(),
              QStringLiteral("all visible file types are scanned"));
        check(findByName(state, QStringLiteral("Notes.txt")) != nullptr,
              QStringLiteral("generic file keeps full filename with extension"));
        check(findByName(state, QStringLiteral("Notes.txt")) &&
                  findByName(state, QStringLiteral("Notes.txt"))->category == QStringLiteral("TXT 文件"),
              QStringLiteral("generic file category shows extension"));
        check(findByName(state, QStringLiteral("README")) &&
                  findByName(state, QStringLiteral("README"))->category == QStringLiteral("文件"),
              QStringLiteral("extensionless file category"));
        check(findByName(state, QStringLiteral("desktop.ini")) == nullptr,
              QStringLiteral("hidden/system files stay excluded"));
        check(findByName(state, QStringLiteral("SystemOnly.cfg")) == nullptr,
              QStringLiteral("system-only (non-hidden) file is excluded"));

        // Restore attributes so QTemporaryDir cleanup never fails.
        SetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(systemOnlyPath).utf16()),
                           FILE_ATTRIBUTE_NORMAL);
        SetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(hiddenPath).utf16()),
                           FILE_ATTRIBUTE_NORMAL);
    }

    // --- 4c. .url encodings: UTF-16LE/BE BOM, UTF-8 BOM, BOM-less UTF-8 -----
    {
        const QString dir = QDir(tempDir).filePath(QStringLiteral("url-encodings"));
        QDir().mkpath(dir);
        struct UrlCase { QString fileName; QString url; QByteArray bytes; };
        const QString leUrl = QStringLiteral("https://example.com/%E8%B7%AF%E5%BE%84/%E4%B8%AD%E6%96%87?q=%E5%80%BC#%E6%AE%B5");
        const QString rawUnicodeUrl = QString::fromUtf8("https://example.com/\xE8\xB7\xAF\xE5\xBE\x84?x=\xE4\xB8\xAD\xE6\x96\x87");
        const UrlCase cases[] = {
            {QStringLiteral("Utf16Le.url"), leUrl,
             QByteArray("\xFF\xFE", 2) + utf16Bytes(QStringLiteral("[InternetShortcut]\r\nURL=") + leUrl + QStringLiteral("\r\n"), true)},
            {QStringLiteral("Utf16Be.url"), rawUnicodeUrl,
             QByteArray("\xFE\xFF", 2) + utf16Bytes(QStringLiteral("[InternetShortcut]\r\nURL=") + rawUnicodeUrl + QStringLiteral("\r\n"), false)},
            {QStringLiteral("Utf8Bom.url"), rawUnicodeUrl,
             QByteArray("\xEF\xBB\xBF", 3) + (QStringLiteral("[InternetShortcut]\r\nURL=") + rawUnicodeUrl + QStringLiteral("\r\n")).toUtf8()},
            {QStringLiteral("Utf8NoBom.url"), rawUnicodeUrl,
             (QStringLiteral("[InternetShortcut]\r\nURL=") + rawUnicodeUrl + QStringLiteral("\r\n")).toUtf8()},
        };
        for (const UrlCase &c : cases) {
            QFile f(QDir(dir).filePath(c.fileName));
            check(f.open(QIODevice::WriteOnly), QStringLiteral("write encoded .url ") + c.fileName);
            f.write(c.bytes);
            f.close();
        }

        AppState state;
        Backend::createGroup(state, QStringLiteral("网址编码"), dir);
        Backend::scanAllGroups(state);
        for (const UrlCase &c : cases) {
            const QString baseName = QFileInfo(c.fileName).completeBaseName();
            const AppEntry *entry = findByName(state, baseName);
            check(entry != nullptr, QStringLiteral("encoded .url scanned: ") + baseName);
            check(entry && entry->target == c.url,
                  QStringLiteral("encoded .url target exact: ") + baseName);
            check(entry && entry->target.startsWith(QStringLiteral("https://")) && !entry->target.startsWith(QChar(0xFEFF)),
                  QStringLiteral("encoded .url target strips BOM: ") + baseName);
        }
    }

    // --- 4d. loadConfig failure preserves caller state ---------------------
    {
        QString error;
        AppState state = populatedState(QDir(tempDir).filePath(QStringLiteral("corrupt.json")));
        const AppState snapshot = state;

        {
            QFile f(state.configPath);
            check(f.open(QIODevice::WriteOnly), QStringLiteral("write corrupt config"));
            f.write("{ \"groups\": [ broken json");
        }
        check(Backend::loadConfig(state, &error) == Backend::LoadResult::Error,
              QStringLiteral("corrupt JSON returns Error"));
        check(!error.isEmpty() && unchangedState(state, snapshot),
              QStringLiteral("corrupt JSON leaves existing state intact"));

        {
            QFile f(state.configPath);
            check(f.open(QIODevice::WriteOnly | QIODevice::Truncate), QStringLiteral("rewrite config as array"));
            f.write("[]");
        }
        error.clear();
        check(Backend::loadConfig(state, &error) == Backend::LoadResult::Error,
              QStringLiteral("non-object JSON array returns Error"));
        check(!error.isEmpty() && !error.contains(QStringLiteral("no error occurred"), Qt::CaseInsensitive),
              QStringLiteral("non-object JSON error message is meaningful"));
        check(unchangedState(state, snapshot),
              QStringLiteral("non-object JSON leaves existing state intact"));

        // Exclusive file lock forces file open failure -> Error without touching state.
        const QString lockedPath = QDir(tempDir).filePath(QStringLiteral("locked.json"));
        {
            QFile f(lockedPath);
            check(f.open(QIODevice::WriteOnly), QStringLiteral("write locked config"));
            f.write("{\"groups\":[]}");
        }
        HANDLE lockHandle = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(lockedPath).utf16()),
                                        GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        check(lockHandle != INVALID_HANDLE_VALUE, QStringLiteral("open config with exclusive lock"));
        AppState lockedState = populatedState(lockedPath);
        const AppState lockedSnapshot = lockedState;
        check(Backend::loadConfig(lockedState, &error) == Backend::LoadResult::Error,
              QStringLiteral("unopenable config returns Error"));
        check(unchangedState(lockedState, lockedSnapshot),
              QStringLiteral("file open failure leaves existing state intact"));
        if (lockHandle != INVALID_HANDLE_VALUE) CloseHandle(lockHandle);

        // Missing file still resets state to defaults and returns Missing.
        AppState missingState = populatedState(QDir(tempDir).filePath(QStringLiteral("missing-reset.json")));
        const QString missingConfigPath = missingState.configPath;
        check(Backend::loadConfig(missingState, &error) == Backend::LoadResult::Missing,
              QStringLiteral("missing config still returns Missing"));
        check(missingState.groups.isEmpty() && missingState.configPath == missingConfigPath &&
                  !missingState.pinned && missingState.viewMode == ViewMode::List && missingState.fontSize == 12,
              QStringLiteral("missing config resets state to defaults keeping configPath"));
    }

    // --- 4e. Window placement persistence round-trip -------------------------
    {
        QString error;
        const QString cfgPath = QDir(tempDir).filePath(QStringLiteral("placement-config.json"));
        AppState state;
        state.configPath = cfgPath;
        state.placement.valid = true;
        state.placement.dockedTop = true;
        state.placement.dockedCollapsed = true;
        state.placement.screenName = QStringLiteral("DISPLAY-TEST");
        state.placement.centerXRatio = 0.42;
        state.placement.centerYRatio = 0.61;
        state.placement.widthRatio = 0.18;
        state.placement.heightRatio = 0.75;
        check(Backend::saveConfig(state, &error), QStringLiteral("placement config saves"));

        AppState loaded;
        loaded.configPath = cfgPath;
        check(Backend::loadConfig(loaded, &error) == Backend::LoadResult::Loaded,
              QStringLiteral("placement config reloads"));
        check(loaded.placement.valid &&
                  loaded.placement.dockedTop && loaded.placement.dockedCollapsed &&
                  loaded.placement.screenName == QStringLiteral("DISPLAY-TEST") &&
                  qAbs(loaded.placement.centerXRatio - 0.42) < 1e-6 &&
                  qAbs(loaded.placement.centerYRatio - 0.61) < 1e-6 &&
                  qAbs(loaded.placement.widthRatio - 0.18) < 1e-6 &&
                  qAbs(loaded.placement.heightRatio - 0.75) < 1e-6,
              QStringLiteral("window placement relative ratios round-trip exactly"));

        // Legacy pixel-only placement without ratios is ignored; dockedCollapsed needs dockedTop.
        {
            QFile f(cfgPath);
            f.open(QIODevice::WriteOnly | QIODevice::Truncate);
            f.write("{\"window\":{\"x\":10,\"y\":20,\"width\":400,\"height\":600,\"dockedTop\":false,\"dockedCollapsed\":true}}");
        }
        AppState badSize;
        badSize.configPath = cfgPath;
        check(Backend::loadConfig(badSize) == Backend::LoadResult::Loaded && !badSize.placement.valid,
              QStringLiteral("pixel-only placement without ratios is not treated as valid"));
        check(!badSize.placement.dockedCollapsed,
              QStringLiteral("dockedCollapsed stays false when dockedTop is false"));

        loaded.configPath = QDir(tempDir).filePath(QStringLiteral("placement-missing.json"));
        loaded.placement.valid = true;
        check(Backend::loadConfig(loaded) == Backend::LoadResult::Missing && !loaded.placement.valid,
              QStringLiteral("missing config resets remembered window placement"));
    }

    // --- 5. Launch / folder error handling / normalization ----------------
    {
        AppEntry exitEntry;
        exitEntry.filePath = QStringLiteral("cmd.exe");
        exitEntry.arguments = QStringLiteral("/c exit");
        QString error;
        check(Backend::launchEntry(exitEntry, &error), QStringLiteral("ShellExecuteW launches cmd /c exit"));

        // Fallback from missing filePath to entry.target passes arguments and uses target dir as CWD.
        const QString scriptDir = QDir(tempDir).filePath(QStringLiteral("launch-target-dir"));
        QDir().mkpath(scriptDir);
        const QString scriptPath = QDir(scriptDir).filePath(QStringLiteral("fallback-test.cmd"));
        const QString outPath = QDir(tempDir).filePath(QStringLiteral("launch-fallback-out.txt"));
        {
            QFile script(scriptPath);
            check(script.open(QIODevice::WriteOnly), QStringLiteral("write launch fallback script"));
            script.write(("@echo off\r\n> \"" + QDir::toNativeSeparators(outPath) +
                          "\" echo %CD%\r\n>> \"" + QDir::toNativeSeparators(outPath) +
                          "\" echo %1\r\n").toLocal8Bit());
        }
        AppEntry fallbackEntry;
        fallbackEntry.filePath = QDir(tempDir).filePath(QStringLiteral("missing-dir/nonexistent.exe"));
        fallbackEntry.target = scriptPath;
        fallbackEntry.arguments = QStringLiteral("arg-token-42");
        fallbackEntry.workingDir = QDir(tempDir).filePath(QStringLiteral("missing-workdir"));
        QFile::remove(outPath);
        check(Backend::launchEntry(fallbackEntry, &error), QStringLiteral("launchEntry falls back to target"));

        QElapsedTimer timer;
        timer.start();
        QStringList outLines;
        while (timer.elapsed() < 8000) {
            QFile out(outPath);
            if (out.open(QIODevice::ReadOnly)) {
                const QString content = QString::fromLocal8Bit(out.readAll());
                outLines = content.split(QRegularExpression(QStringLiteral("\\r?\\n")), Qt::SkipEmptyParts);
                if (outLines.size() >= 2) break;
            }
            QThread::msleep(50);
        }
        check(outLines.size() >= 2, QStringLiteral("launch fallback script wrote output"));
        if (outLines.size() >= 2) {
            check(QDir::cleanPath(outLines[0]).compare(QDir::cleanPath(scriptDir), Qt::CaseInsensitive) == 0,
                  QStringLiteral("launch fallback uses target directory as working dir"));
            check(outLines[1].trimmed() == QStringLiteral("arg-token-42"),
                  QStringLiteral("launch fallback passes entry.arguments"));
        }

        check(!Backend::openFolder(QDir(tempDir).filePath(QStringLiteral("nope")), &error),
              QStringLiteral("openFolder rejects missing directory"));
        check(!error.isEmpty(), QStringLiteral("openFolder returns error text"));

        check(Backend::normalizedId(QStringLiteral("D:\\Apps\\Demo.lnk")) == QStringLiteral("d:/apps/demo.lnk"),
              QStringLiteral("normalizedId uses forward slashes and lowercase"));
        check(Backend::normalizedId(QStringLiteral("D:\\Apps\\Demo.lnk")) ==
                  Backend::normalizedId(QStringLiteral("d:/apps/demo.lnk")),
              QStringLiteral("normalizedId treats case variants as equal"));
    }

    // --- 5b. Remove group: drops config entry only, keeps mapped directory ---
    {
        QString error;
        const QString mapped = QDir(tempDir).filePath(QStringLiteral("remove-me-dir"));
        QDir().mkpath(QDir(mapped).filePath(QStringLiteral("keep-me")));
        AppState state;
        state.configPath = QDir(tempDir).filePath(QStringLiteral("remove-config.json"));
        const QString removeId = Backend::createGroup(state, QStringLiteral("待删除"), mapped);
        Backend::createGroup(state, QStringLiteral("保留分组"), QDir(tempDir).filePath(QStringLiteral("keep-dir")));
        check(state.groups.size() == 2, QStringLiteral("removeGroup setup has 2 groups"));
        check(Backend::removeGroup(state, removeId), QStringLiteral("removeGroup returns true for existing id"));
        check(state.groups.size() == 1 && state.groups.first().name == QStringLiteral("保留分组"),
              QStringLiteral("removeGroup removes only the target group"));
        check(!Backend::removeGroup(state, removeId), QStringLiteral("removeGroup returns false for unknown id"));
        check(QDir(mapped).exists() && QDir(QDir(mapped).filePath(QStringLiteral("keep-me"))).exists(),
              QStringLiteral("removeGroup keeps mapped directory and its files"));
        check(Backend::saveConfig(state, &error), QStringLiteral("save after removeGroup succeeds"));
        AppState reloaded;
        reloaded.configPath = state.configPath;
        check(Backend::loadConfig(reloaded, &error) == Backend::LoadResult::Loaded, QStringLiteral("config reloads after removeGroup"));
        check(reloaded.groups.size() == 1 && reloaded.groups.first().name == QStringLiteral("保留分组"),
              QStringLiteral("removed group stays deleted after reload"));
    }

    // --- 5c. Launch-at-login registry entry (isolated test value name) -----
    {
        const QString valueName = QStringLiteral("MyDeskTest_")
                                  + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString exePath = QDir(tempDir).filePath(QStringLiteral("Demo App/MyDesk.exe"));
        QString error;
        check(!Backend::isLaunchAtLoginEnabled(valueName), QStringLiteral("startup test value initially absent"));
        check(Backend::setLaunchAtLoginEnabled(true, exePath, valueName, &error),
              QStringLiteral("enable launch at login writes Run value"));
        const QSettings runKey(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                               QSettings::NativeFormat);
        const QString expectedCommand = QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(exePath));
        check(runKey.value(valueName).toString() == expectedCommand,
              QStringLiteral("Run value stores quoted executable path"));
        check(Backend::isLaunchAtLoginEnabled(valueName), QStringLiteral("launch at login reads back enabled"));
        check(Backend::setLaunchAtLoginEnabled(false, QString(), valueName, &error),
              QStringLiteral("disable launch at login removes Run value"));
        check(!Backend::isLaunchAtLoginEnabled(valueName), QStringLiteral("launch at login reads back disabled"));
        check(!Backend::setLaunchAtLoginEnabled(true, exePath, QString(), &error) && !error.isEmpty(),
              QStringLiteral("empty startup value name is rejected"));
    }

    // --- 5d. Version comparison and GitHub release parsing ----------------
    {
        check(QStringLiteral(MYDESK_VERSION) == QStringLiteral("1.0.1"), QStringLiteral("build version is 1.0.1"));
        check(UpdateManager::compareVersions(QStringLiteral("v1.2.0"), QStringLiteral("1.1.9")) > 0,
              QStringLiteral("v1.2.0 is newer than 1.1.9"));
        check(UpdateManager::compareVersions(QStringLiteral("1.0.0"), QStringLiteral("v1.0")) == 0,
              QStringLiteral("1.0.0 equals v1.0"));
        check(UpdateManager::compareVersions(QStringLiteral("1.10.0"), QStringLiteral("1.9.9")) > 0,
              QStringLiteral("numeric version compare 1.10.0 > 1.9.9"));
        check(UpdateManager::compareVersions(QStringLiteral("0.9.9"), QStringLiteral("1.0.0")) < 0,
              QStringLiteral("older version detected"));

        const QByteArray sampleJson = R"JSON({
            "tag_name": "v1.2.3",
            "name": "MyDesk 1.2.3",
            "body": "Release notes",
            "html_url": "https://github.com/LiaoZhiyong/MyDesk/releases/tag/v1.2.3",
            "assets": [
                {"name": "notes.txt", "size": 10, "browser_download_url": "https://example/notes.txt"},
                {"name": "MyDesk-windows-x64.zip", "id": 969625810, "size": 123456,
                 "browser_download_url": "https://example/MyDesk-windows-x64.zip",
                 "digest": "sha256:ABCDEF1234"}
            ]
        })JSON";
        QString error;
        const auto release = UpdateManager::parseReleaseJson(sampleJson, &error);
        check(release.valid && release.version == QStringLiteral("1.2.3"), QStringLiteral("release tag parsed"));
        check(release.assetName == QStringLiteral("MyDesk-windows-x64.zip")
                  && release.assetUrl == QStringLiteral("https://example/MyDesk-windows-x64.zip")
                  && release.assetSize == 123456,
              QStringLiteral("full windows zip asset selected when no exe-only package"));
        check(release.sha256 == QStringLiteral("abcdef1234"), QStringLiteral("sha256 digest normalized"));
        check(release.apiAssetUrl == QStringLiteral("https://api.github.com/repos/LiaoZhiyong/MyDesk/releases/assets/969625810"),
              QStringLiteral("api asset download endpoint constructed from asset id"));

        const QByteArray withExeJson = R"JSON({
            "tag_name": "v1.2.4",
            "assets": [
                {"name": "MyDesk-windows-x64.zip", "id": 11, "size": 9000000, "browser_download_url": "https://example/full.zip"},
                {"name": "MyDesk-exe.zip", "id": 12, "size": 210000, "browser_download_url": "https://example/exe.zip"}
            ]
        })JSON";
        const auto smallRelease = UpdateManager::parseReleaseJson(withExeJson, &error);
        check(smallRelease.valid && smallRelease.assetName == QStringLiteral("MyDesk-exe.zip")
                  && smallRelease.assetSize == 210000
                  && smallRelease.apiAssetUrl.endsWith(QStringLiteral("/assets/12")),
              QStringLiteral("exe-only zip preferred over full package for online upgrade"));

        const auto invalid = UpdateManager::parseReleaseJson(QByteArray("{\"tag_name\":\"latest\"}"), &error);
        check(!invalid.valid && !error.isEmpty(), QStringLiteral("invalid release tag rejected"));
    }

    // --- 6. Icon drawing smoke test ---------------------------------------
    {
        QPixmap pm(64, 64);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        drawIcon(p, IconId::Search, QRectF(4, 4, 24, 24), Qt::black);
        drawIcon(p, IconId::Star, QRectF(34, 4, 24, 24), Qt::black, 1.8, true);
        drawIcon(p, IconId::Trash, QRectF(20, 36, 24, 24), Qt::black, 1.8, false);
        p.end();
        check(!pm.isNull(), QStringLiteral("icon painter smoke test"));
        check(!makeBrandIcon().isNull(), QStringLiteral("brand icon generated"));
    }

    QTextStream(stdout) << "RESULT: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
