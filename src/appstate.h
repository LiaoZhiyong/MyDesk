#pragma once

#include <QImage>
#include <QString>
#include <QVector>

enum class ViewMode { List = 0, Grid = 1 };

struct AppEntry {
    QString id;          // normalized absolute shortcut/exe path, forward slashes
    QString name;        // shortcut display name
    QString category;    // 快捷方式 / 网址快捷方式 / 程序 / <扩展名> 文件
    QString filePath;    // native path used for launching
    QString target;      // resolved target (informational)
    QString arguments;
    QString workingDir;
    QString iconSource;
    int iconIndex = 0;
    QImage icon;         // extracted / cached 256px shell icon
    bool iconOpaque = false; // square artwork that can fill the whole footprint
};

struct DirEntry {
    QString name;
    QString path;        // native absolute path
    QImage icon;         // extracted 256px shell folder icon
    bool iconOpaque = false;
};

struct Group {
    QString id;
    QString name;
    QString path;        // native mapped directory
    QString color;
    bool expanded = true;
    ViewMode viewMode = ViewMode::List;
    bool exists = false;
    bool scanning = false;
    QVector<AppEntry> apps;
    QVector<DirEntry> dirs;
};

struct WindowPlacement {
    bool valid = false;
    double centerXRatio = 0.5;      // window center X within availableGeometry (0..1, Qt logical DIPs)
    double centerYRatio = 0.5;      // window center Y within availableGeometry (0..1)
    double widthRatio = 0.0;        // width / availableGeometry.width()
    double heightRatio = 0.0;       // height / availableGeometry.height()
    bool dockedTop = false;          // top-edge auto-hide docking state
    bool dockedCollapsed = false;    // collapsed to the 2px trigger strip vs revealed
    QString screenName;
};

struct AppState {
    QVector<Group> groups;
    ViewMode viewMode = ViewMode::List;  // default view mode for new groups / search results
    bool pinned = false;
    bool singleClickLaunch = false;        // false = double-click to launch, true = single-click
    QString fontFamily;                  // empty = default Segoe UI / Microsoft YaHei UI chain
    int fontSize = 12;                   // base pixel size (10-20); 12 matches the built-in layout
    bool autoCheckUpdate = true;         // check GitHub Releases automatically after startup
    QString configPath;
    WindowPlacement placement;
};

namespace Backend {

enum class LoadResult { Loaded, Missing, Error };

QString defaultConfigPath();
LoadResult loadConfig(AppState &state, QString *error = nullptr);
bool saveConfig(const AppState &state, QString *error = nullptr);

void assignGroupColors(AppState &state);
void normalizeGroupPath(Group &group);
void scanGroup(Group &group);
void scanAllGroups(AppState &state);

int uniqueAppCount(const AppState &state);
const AppEntry *findApp(const AppState &state, const QString &id);
AppEntry *findAppMutable(AppState &state, const QString &id);
QString normalizedId(const QString &path);

QString createGroup(AppState &state, const QString &name, const QString &path);
bool removeGroup(AppState &state, const QString &groupId);
QString createGroupId();

bool launchEntry(const AppEntry &entry, QString *error = nullptr);
bool openFolder(const QString &path, QString *error = nullptr);
bool openConfigDirectory(const AppState &state, QString *error = nullptr);

bool isLaunchAtLoginEnabled(const QString &valueName = QStringLiteral("MyDesk"));
bool setLaunchAtLoginEnabled(bool enabled,
                             const QString &executablePath = QString(),
                             const QString &valueName = QStringLiteral("MyDesk"),
                             QString *error = nullptr);

} // namespace Backend
