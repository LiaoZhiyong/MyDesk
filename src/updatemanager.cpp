#include "updatemanager.h"

#include "version.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>

#include <windows.h>
#include <winhttp.h>

#include <array>
#include <functional>
#include <thread>
#include <vector>

namespace {

constexpr char kLatestReleaseUrl[] = "https://api.github.com/repos/LiaoZhiyong/MyDesk/releases/latest";
constexpr char kPackageAssetName[] = "MyDesk-windows-x64.zip";
constexpr char kExeOnlyAssetName[] = "MyDesk-exe.zip";

struct WinHttpHandle {
    HINTERNET h = nullptr;
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
    WinHttpHandle() = default;
    WinHttpHandle(const WinHttpHandle &) = delete;
    WinHttpHandle &operator=(const WinHttpHandle &) = delete;
};

struct HttpResult {
    bool ok = false;
    bool cancelled = false;
    DWORD statusCode = 0;
    QString error;
    qint64 totalBytes = -1;
};

// Synchronous WinHTTP GET executed on a background thread. Uses native Windows TLS
// and system proxy settings, so the portable package needs no OpenSSL DLLs.
HttpResult httpGet(const QString &urlString, const QByteArray &extraHeaders,
                   std::atomic_bool &cancelled,
                   const std::function<bool(const char *, int, qint64)> &onChunk)
{
    HttpResult result;
    const QUrl url(urlString);
    if (!url.isValid() || url.host().isEmpty()) {
        result.error = QStringLiteral("下载地址无效。");
        return result;
    }

    WinHttpHandle session;
    const std::wstring agent = L"MyDesk/" + QStringLiteral(MYDESK_VERSION).toStdWString();
    session.h = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) {
        result.error = QStringLiteral("无法初始化网络组件（%1）。").arg(GetLastError());
        return result;
    }
    WinHttpSetTimeouts(session.h, 10000, 10000, 20000, 30000);

    WinHttpHandle connection;
    connection.h = WinHttpConnect(session.h, url.host().toStdWString().c_str(),
                                  static_cast<INTERNET_PORT>(url.port(443)), 0);
    if (!connection.h) {
        result.error = QStringLiteral("无法连接更新服务器（%1）。").arg(GetLastError());
        return result;
    }

    QString pathPart = url.path(QUrl::FullyEncoded);
    if (pathPart.isEmpty()) pathPart = QStringLiteral("/");
    if (url.hasQuery()) pathPart += QLatin1Char('?') + url.query(QUrl::FullyEncoded);

    WinHttpHandle request;
    const DWORD flags = (url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0)
                            ? WINHTTP_FLAG_SECURE : 0;
    // Pass nullptr acceptTypes so the explicit Accept header in extraHeaders is used
    // verbatim (otherwise GitHub's asset endpoint returns JSON metadata instead of octet-stream).
    request.h = WinHttpOpenRequest(connection.h, L"GET", pathPart.toStdWString().c_str(),
                                   nullptr, WINHTTP_NO_REFERER, nullptr, flags);
    if (!request.h) {
        result.error = QStringLiteral("无法创建网络请求（%1）。").arg(GetLastError());
        return result;
    }

    const std::wstring headers = QString::fromUtf8(extraHeaders).toStdWString();
    const DWORD headerLen = headers.empty() ? 0 : static_cast<DWORD>(headers.size());
    if (!WinHttpSendRequest(request.h, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                            headerLen, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        result.error = QStringLiteral("发送更新请求失败（%1）。").arg(GetLastError());
        return result;
    }
    if (!WinHttpReceiveResponse(request.h, nullptr)) {
        result.error = QStringLiteral("接收更新服务器响应失败（%1）。").arg(GetLastError());
        return result;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    result.statusCode = statusCode;

    DWORD contentLength = 0;
    DWORD lengthSize = sizeof(contentLength);
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &lengthSize,
                            WINHTTP_NO_HEADER_INDEX)) {
        result.totalBytes = static_cast<qint64>(contentLength);
    }

    if (statusCode != 200) {
        if (statusCode == 404)
            result.error = QStringLiteral("GitHub 上尚未找到可用的正式版本（HTTP 404）。");
        else if (statusCode == 403)
            result.error = QStringLiteral("GitHub 接口请求频率受限，请稍后重试（HTTP 403）。");
        else
            result.error = QStringLiteral("更新服务器返回 HTTP %1。").arg(statusCode);
        return result;
    }

    std::array<char, 64 * 1024> buffer;
    qint64 received = 0;
    while (true) {
        if (cancelled.load()) {
            result.cancelled = true;
            result.error = QStringLiteral("操作已取消。");
            return result;
        }
        DWORD bytesRead = 0;
        if (!WinHttpReadData(request.h, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead)) {
            result.error = QStringLiteral("下载中断（%1）。").arg(GetLastError());
            return result;
        }
        if (bytesRead == 0) break;
        received += bytesRead;
        if (onChunk && !onChunk(buffer.data(), static_cast<int>(bytesRead), received)) {
            result.cancelled = cancelled.load();
            result.error = cancelled.load() ? QStringLiteral("操作已取消。")
                                           : QStringLiteral("写入下载文件失败。");
            return result;
        }
    }

    result.ok = true;
    result.totalBytes = received;
    return result;
}

QString verifySha256(const QString &filePath, const QString &expectedHex)
{
    if (expectedHex.isEmpty()) return QString();
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return QStringLiteral("无法读取下载文件以校验完整性。");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return QStringLiteral("计算安装包哈希失败。");
    const QString actual = QString::fromLatin1(hash.result().toHex()).toLower();
    if (actual != expectedHex.toLower()) {
        return QStringLiteral("安装包 SHA256 校验不一致，已取消升级（文件可能损坏）。");
    }
    return QString();
}

QString updaterScriptContent()
{
    return QStringLiteral(R"PS(param(
    [int]$TargetPid,
    [string]$ZipPath,
    [string]$TargetDir,
    [string]$ExePath,
    [string]$ConfigPath
)
$ErrorActionPreference = 'Stop'
$logPath = Join-Path $env:TEMP 'MyDesk-update.log'
function Write-UpdateLog([string]$msg) {
    "$(Get-Date -Format o) $msg" | Out-File -LiteralPath $logPath -Append -Encoding utf8
}
$stage = $null
try {
    Write-UpdateLog "Waiting for MyDesk PID $TargetPid to exit"
    for ($i = 0; $i -lt 120; $i++) {
        if (-not (Get-Process -Id $TargetPid -ErrorAction SilentlyContinue)) { break }
        Start-Sleep -Milliseconds 500
    }
    if (Get-Process -Id $TargetPid -ErrorAction SilentlyContinue) {
        throw "MyDesk process $TargetPid did not exit in time"
    }
    $stage = Join-Path $env:TEMP ('MyDesk-stage-' + [Guid]::NewGuid().ToString('N'))
    Expand-Archive -LiteralPath $ZipPath -DestinationPath $stage -Force
    $src = $stage
    if (-not (Test-Path -LiteralPath (Join-Path $src 'MyDesk.exe'))) {
        $exe = Get-ChildItem -LiteralPath $stage -Filter 'MyDesk.exe' -Recurse | Select-Object -First 1
        if ($null -eq $exe) { throw 'Package does not contain MyDesk.exe' }
        $src = $exe.DirectoryName
    }
    $copied = $false
    for ($attempt = 0; $attempt -lt 10 -and -not $copied; $attempt++) {
        try {
            Copy-Item -Path (Join-Path $src '*') -Destination $TargetDir -Recurse -Force -ErrorAction Stop
            $copied = $true
        } catch {
            Start-Sleep -Seconds 1
        }
    }
    if (-not $copied) { throw 'Failed to copy new files into installation directory' }
    Remove-Item -LiteralPath $ZipPath -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    $stage = $null
    Write-UpdateLog "Update applied successfully"
} catch {
    Write-UpdateLog ("Update failed: " + $_.Exception.Message)
} finally {
    if ($stage) { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
    try {
        if ($ConfigPath) {
            $argLine = '--config "{0}"' -f $ConfigPath
            Start-Process -FilePath $ExePath -ArgumentList $argLine -WorkingDirectory $TargetDir
        } else {
            Start-Process -FilePath $ExePath -WorkingDirectory $TargetDir
        }
    } catch {
        Write-UpdateLog ("Restart failed: " + $_.Exception.Message)
    }
    Remove-Item -LiteralPath $MyInvocation.MyCommand.Path -Force -ErrorAction SilentlyContinue
}
)PS");
}

} // namespace

UpdateManager::UpdateManager(const QString &currentVersion, QObject *parent)
    : QObject(parent)
    , m_currentVersion(currentVersion.trimmed().isEmpty() ? QStringLiteral(MYDESK_VERSION) : currentVersion)
{
    m_statusText = QStringLiteral("当前版本 v%1").arg(m_currentVersion);
}

UpdateManager::~UpdateManager()
{
    cancel();
}

void UpdateManager::cancel()
{
    if (m_cancelToken) m_cancelToken->store(true);
}

int UpdateManager::compareVersions(const QString &a, const QString &b)
{
    auto partsOf = [](QString v) {
        v = v.trimmed();
        if (v.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) v = v.mid(1);
        QVector<qint64> parts;
        for (const QString &seg : v.split(QLatin1Char('.'))) {
            qint64 digits = 0;
            bool hasDigit = false;
            for (const QChar c : seg) {
                if (!c.isDigit()) break;
                hasDigit = true;
                digits = digits * 10 + c.digitValue();
            }
            parts.append(hasDigit ? digits : 0);
        }
        while (parts.size() < 4) parts.append(0);
        return parts;
    };
    const QVector<qint64> pa = partsOf(a);
    const QVector<qint64> pb = partsOf(b);
    const int n = qMax(pa.size(), pb.size());
    for (int i = 0; i < n; ++i) {
        const qint64 va = i < pa.size() ? pa[i] : 0;
        const qint64 vb = i < pb.size() ? pb[i] : 0;
        if (va < vb) return -1;
        if (va > vb) return 1;
    }
    return 0;
}

UpdateManager::ReleaseInfo UpdateManager::parseReleaseJson(const QByteArray &json, QString *error)
{
    ReleaseInfo info;
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("解析版本信息失败：%1").arg(parseError.errorString());
        return info;
    }

    const QJsonObject root = doc.object();
    info.tagName = root.value(QStringLiteral("tag_name")).toString().trimmed();
    QString ver = info.tagName;
    if (ver.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) ver = ver.mid(1);
    ver = ver.trimmed();
    static const QRegularExpression versionRe(QStringLiteral("^\\d+(\\.\\d+){0,3}"));
    if (ver.isEmpty() || !versionRe.match(ver).hasMatch()) {
        if (error) *error = QStringLiteral("Release 标签格式无效：%1").arg(info.tagName);
        return info;
    }

    info.version = ver;
    info.title = root.value(QStringLiteral("name")).toString();
    info.notes = root.value(QStringLiteral("body")).toString();
    info.pageUrl = root.value(QStringLiteral("html_url")).toString();

    // Prefer the tiny exe-only zip for online upgrades (Qt DLLs rarely change, so only
    // MyDesk.exe is replaced on disk). Fall back to the full portable zip for releases
    // that do not publish the small package.
    const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
    int fallbackIndex = -1;
    int fullIndex = -1;
    int exeOnlyIndex = -1;
    for (int i = 0; i < assets.size(); ++i) {
        const QString name = assets.at(i).toObject().value(QStringLiteral("name")).toString();
        if (name.compare(QLatin1String(kExeOnlyAssetName), Qt::CaseInsensitive) == 0) {
            exeOnlyIndex = i;
            break;
        }
        if (name.compare(QLatin1String(kPackageAssetName), Qt::CaseInsensitive) == 0)
            fullIndex = i;
        if (fallbackIndex < 0 && name.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
            fallbackIndex = i;
    }
    const int assetIndex = exeOnlyIndex >= 0 ? exeOnlyIndex : (fullIndex >= 0 ? fullIndex : fallbackIndex);
    if (assetIndex >= 0) {
        const QJsonObject asset = assets.at(assetIndex).toObject();
        info.assetName = asset.value(QStringLiteral("name")).toString();
        info.assetUrl = asset.value(QStringLiteral("browser_download_url")).toString();
        const qint64 assetId = asset.value(QStringLiteral("id")).toVariant().toLongLong();
        if (assetId > 0) {
            info.apiAssetUrl = QStringLiteral("https://api.github.com/repos/LiaoZhiyong/MyDesk/releases/assets/%1")
                                   .arg(assetId);
        }
        info.assetSize = static_cast<qint64>(asset.value(QStringLiteral("size")).toDouble());
        QString digest = asset.value(QStringLiteral("digest")).toString().trimmed();
        if (digest.startsWith(QStringLiteral("sha256:"), Qt::CaseInsensitive))
            info.sha256 = digest.mid(7).trimmed().toLower();
    }

    info.valid = true;
    return info;
}

void UpdateManager::setState(State state, const QString &statusText, int progressPercent)
{
    m_state = state;
    m_statusText = statusText;
    if (progressPercent >= 0) m_progressPercent = progressPercent;
    emit stateChanged();
}

void UpdateManager::checkForUpdates(bool manual)
{
    if (m_state == State::Checking || m_state == State::Downloading || m_state == State::Installing)
        return;

    const quint64 gen = ++m_generation;
    QPointer<UpdateManager> guard(this);
    std::shared_ptr<std::atomic_bool> cancelToken = m_cancelToken;

    setState(State::Checking, QStringLiteral("正在检查更新…"), 0);

    std::thread([guard, cancelToken, gen, manual]() {
        QByteArray body;
        HttpResult res = httpGet(QString::fromLatin1(kLatestReleaseUrl),
                                 QByteArray("Accept: application/vnd.github+json\r\n"),
                                 *cancelToken,
                                 [&](const char *data, int len, qint64 total) {
                                     if (total > 8 * 1024 * 1024) return false;
                                     body.append(data, len);
                                     return true;
                                 });
        ReleaseInfo info;
        QString errorMessage;
        if (res.ok) {
            info = parseReleaseJson(body, &errorMessage);
            if (info.valid && !info.assetUrl.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))
                errorMessage = QStringLiteral("最新版本未提供有效的 Windows 便携包下载地址。");
        } else if (!res.cancelled) {
            errorMessage = res.error;
        }

        QMetaObject::invokeMethod(guard, [guard, info, errorMessage, manual, res, gen]() {
            if (!guard) return;
            if (res.cancelled) return;
            guard->applyCheckResult(info, errorMessage, manual, gen);
        }, Qt::QueuedConnection);
    }).detach();
}

void UpdateManager::applyCheckResult(const ReleaseInfo &info, const QString &errorMessage,
                                     bool manual, quint64 generation)
{
    if (generation != m_generation) return;

    if (!errorMessage.isEmpty()) {
        const QString msg = manual ? errorMessage : QString();
        setState(State::Error, msg.isEmpty() ? QStringLiteral("自动检查更新失败") : msg, 0);
        emit checkCompleted(false, manual, msg);
        return;
    }

    m_release = info;
    if (compareVersions(info.version, m_currentVersion) > 0) {
        const QString msg = QStringLiteral("发现新版本 v%1（当前 v%2）").arg(info.version, m_currentVersion);
        setState(State::UpdateAvailable, msg, 0);
        emit checkCompleted(true, manual, msg);
        return;
    }

    const QString msg = QStringLiteral("当前已是最新版本（v%1）").arg(m_currentVersion);
    setState(State::UpToDate, msg, 0);
    emit checkCompleted(false, manual, msg);
}

void UpdateManager::startUpgrade(const QString &configPath)
{
    if (!canUpgrade()) return;

    const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    const QString exePath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString exeName = QFileInfo(exePath).fileName();
    if (exeName.compare(QStringLiteral("MyDesk.exe"), Qt::CaseInsensitive) != 0) {
        emit upgradeFailed(QStringLiteral("当前运行程序不是 MyDesk.exe，无法执行在线升级。"));
        return;
    }

    // Probe write permission before downloading so failures are immediate and clear.
    const QString probePath = QDir(appDir).filePath(QStringLiteral(".mydesk-update-write-test"));
    {
        QFile probe(probePath);
        if (!probe.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit upgradeFailed(QStringLiteral("当前目录没有写入权限，无法自动升级。\n请从 GitHub Release 页面手动下载新版本解压覆盖：\n%1")
                                   .arg(m_release.pageUrl));
            return;
        }
    }
    QFile::remove(probePath);

    const ReleaseInfo target = m_release;
    const quint64 gen = ++m_generation;
    QPointer<UpdateManager> guard(this);
    std::shared_ptr<std::atomic_bool> cancelToken = m_cancelToken;
    const QString tempDir = QDir::toNativeSeparators(QDir::tempPath());
    const QString zipPath = QDir(tempDir).filePath(QStringLiteral("MyDesk-update-%1.zip").arg(target.version));
    const QString scriptPath = QDir(tempDir).filePath(
        QStringLiteral("MyDesk-updater-%1.ps1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    const QString normalizedConfig = configPath.isEmpty()
                                         ? QString()
                                         : QDir::toNativeSeparators(QFileInfo(configPath).absoluteFilePath());

    setState(State::Downloading, QStringLiteral("正在下载 v%1（0%）…").arg(target.version), 0);

    std::thread([guard, cancelToken, gen, target, zipPath, scriptPath, normalizedConfig]() {
        QFile zipFile(zipPath);
        zipFile.remove();
        if (!zipFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMetaObject::invokeMethod(guard, [guard, gen]() {
                if (guard) guard->applyUpgradeFailure(QStringLiteral("无法创建临时下载文件，请检查临时目录权限。"), gen);
            }, Qt::QueuedConnection);
            return;
        }

        int lastPercent = -1;
        const QString downloadUrl = target.apiAssetUrl.isEmpty() ? target.assetUrl : target.apiAssetUrl;
        HttpResult res = httpGet(downloadUrl, QByteArray("Accept: application/octet-stream\r\n"),
                                 *cancelToken,
                                 [&](const char *data, int len, qint64 received) {
                                     if (zipFile.write(data, len) != len) return false;
                                     const qint64 total = target.assetSize > 0 ? target.assetSize : 0;
                                     if (total > 0) {
                                         const int pct = static_cast<int>(qMin<qint64>(99, received * 100 / total));
                                         if (pct != lastPercent && guard) {
                                             lastPercent = pct;
                                             QMetaObject::invokeMethod(guard, [guard, pct, gen]() {
                                                 if (guard) guard->applyUpgradeProgress(pct, gen);
                                             }, Qt::QueuedConnection);
                                         }
                                     }
                                     return true;
                                 });
        zipFile.close();

        QString error;
        if (!res.ok) {
            QFile::remove(zipPath);
            error = res.cancelled ? QString() : res.error;
        } else if (target.assetSize > 0 && QFileInfo(zipPath).size() != target.assetSize) {
            QFile::remove(zipPath);
            error = QStringLiteral("安装包大小与 Release 记录不一致，已取消升级。");
        } else {
            error = verifySha256(zipPath, target.sha256);
            if (!error.isEmpty()) QFile::remove(zipPath);
        }

        if (error.isEmpty()) {
            QFile script(scriptPath);
            if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                error = QStringLiteral("无法写入升级脚本。");
            } else {
                const QByteArray scriptBytes = updaterScriptContent().toUtf8();
                if (script.write(scriptBytes) != scriptBytes.size()) error = QStringLiteral("写入升级脚本不完整。");
                script.close();
            }
        }

        QMetaObject::invokeMethod(guard, [guard, error, scriptPath, zipPath, normalizedConfig, gen]() {
            if (!guard) return;
            if (error.isEmpty()) guard->applyUpgradeReady(scriptPath, zipPath, normalizedConfig, gen);
            else guard->applyUpgradeFailure(error, gen);
        }, Qt::QueuedConnection);
    }).detach();
}

void UpdateManager::applyUpgradeProgress(int percent, quint64 generation)
{
    if (generation != m_generation || m_state != State::Downloading) return;
    setState(State::Downloading, QStringLiteral("正在下载新版本… %1%").arg(percent), percent);
}

void UpdateManager::applyUpgradeFailure(const QString &message, quint64 generation)
{
    if (generation != m_generation) return;
    if (message.isEmpty()) {
        setState(State::UpdateAvailable, QStringLiteral("发现新版本 v%1").arg(m_release.version), 0);
        return;
    }
    setState(State::Error, message, 0);
    emit upgradeFailed(message);
}

void UpdateManager::applyUpgradeReady(const QString &scriptPath, const QString &zipPath,
                                      const QString &configPath, quint64 generation)
{
    if (generation != m_generation) return;
    setState(State::Installing, QStringLiteral("下载完成，正在重启并安装…"), 100);

    const QStringList args = {
        QStringLiteral("-NoProfile"),
        QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
        QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
        QStringLiteral("-File"), QDir::toNativeSeparators(scriptPath),
        QStringLiteral("-TargetPid"), QString::number(QCoreApplication::applicationPid()),
        QStringLiteral("-ZipPath"), QDir::toNativeSeparators(zipPath),
        QStringLiteral("-TargetDir"), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()),
        QStringLiteral("-ExePath"), QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
        QStringLiteral("-ConfigPath"), configPath
    };

    if (!QProcess::startDetached(QStringLiteral("powershell.exe"), args, QDir::tempPath())) {
        QFile::remove(scriptPath);
        setState(State::UpdateAvailable, QStringLiteral("无法启动升级程序，可前往 Release 页面手动下载"), 0);
        emit upgradeFailed(QStringLiteral("无法启动系统升级脚本，请从 GitHub Release 页面手动下载新版本：\n%1")
                               .arg(m_release.pageUrl));
        return;
    }

    emit upgradeReadyToQuit();
}
