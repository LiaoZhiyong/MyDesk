#include "appstate.h"
#include "icondraw.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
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
        check(Backend::loadConfig(state, &error) == Backend::LoadResult::Loaded, QStringLiteral("sample config loads"));
        check(state.groups.size() == 5, QStringLiteral("sample has 5 groups"));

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
        check(reloaded.groups.last().name == QStringLiteral("日常工具"), QStringLiteral("new group name persisted"));
        check(reloaded.groups.last().path == QDir::toNativeSeparators(QDir(tempDir).filePath(QStringLiteral("daily"))),
              QStringLiteral("new group path persisted"));
        check(reloaded.viewMode == ViewMode::Grid && reloaded.pinned,
              QStringLiteral("view/pinned persisted"));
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

        AppState state;
        state.configPath = QDir(tempDir).filePath(QStringLiteral("all-types-config.json"));
        Backend::createGroup(state, QStringLiteral("全部类型"), dir);
        Backend::scanAllGroups(state);
        const Group &g = state.groups.last();
        check(g.apps.size() == names.size(), QStringLiteral("all visible file types are scanned"));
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
    }

    // --- 5. Launch / folder error handling / normalization ----------------
    {
        AppEntry exitEntry;
        exitEntry.filePath = QStringLiteral("cmd.exe");
        exitEntry.arguments = QStringLiteral("/c exit");
        QString error;
        check(Backend::launchEntry(exitEntry, &error), QStringLiteral("ShellExecuteW launches cmd /c exit"));

        check(!Backend::openFolder(QDir(tempDir).filePath(QStringLiteral("nope")), &error),
              QStringLiteral("openFolder rejects missing directory"));
        check(!error.isEmpty(), QStringLiteral("openFolder returns error text"));

        check(Backend::normalizedId(QStringLiteral("D:\\Apps\\Demo.lnk")) == QStringLiteral("D:/Apps/Demo.lnk"),
              QStringLiteral("normalizedId uses forward slashes"));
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
