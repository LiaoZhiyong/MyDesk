#pragma once

#include "appstate.h"
#include "icondraw.h"

#include <QHash>
#include <QSet>
#include <QWidget>
#include <memory>

class QFileSystemWatcher;
class QToolButton;
class QTimer;
class QShortcut;
class QSystemTrayIcon;
class QMenu;
class QScreen;
class QThread;
class QVariantAnimation;
class AddGroupOverlay;
class ConfirmOverlay;
class SettingsOverlay;
class AppListView;
class BottomBar;
class SearchBox;
class TitleBar;
class UpdateManager;
class QAction;
class QDragEnterEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QDropEvent;

class MainWindow : public QWidget {
public:
    explicit MainWindow(const QString &configPath, bool enableTray = true, QWidget *parent = nullptr,
                        bool rememberWindowPlacement = true, bool asyncInitialScan = true);
    ~MainWindow() override;

    void flushWindowState();
    void startAutoUpdateChecks();
    bool initialScansComplete() const { return m_initialScanIds.isEmpty(); }

    // Small hooks used by the offscreen screenshot mode and backend tests.
    void setCardSize(int width, int height);
    void devSetViewMode(ViewMode mode);
    void devSetSearch(const QString &query);
    void devSelectAppByName(const QString &name);
    void devOpenAddGroup();
    void devOpenSettings();
    void devWindowDragStart(const QPoint &globalCursor);
    void devWindowDragMove(const QPoint &globalCursor);
    void setLaunchAtLoginValueName(const QString &valueName);
    void devWindowDragEnd();
    void devDockPoll(const QPoint &globalCursor);
    void devSetDockPollingEnabled(bool enabled);
    QPoint devWindowTopLeft() const;
    bool devWindowDocked() const;
    bool devWindowDockCollapsed() const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setupUi();
    void setupTray();
    void setupWatchers();
    void prepareNativeWindow();
    void applyNativeTargetRect();
    void saveState();
    void applyAppearance();
    void restoreWindowPlacement();
    void captureWindowPlacement();
    void scheduleWindowStateSave();
    void refreshAll();
    void updateChrome();
    void clearSearchSilently();
    void startGroupScan(const QString &groupId, bool clearExisting = true);
    void applyGroupScan(const QString &groupId, const Group &scanned, qint64 generation);
    bool anyOverlayOpen() const;
    void setConfigWarning(const QString &shortText, const QString &detail = QString());
    void showTransientStatus(const QString &message);
    QString launchAtLoginCommand() const;
    bool readLaunchAtLoginEnabled() const;
    bool writeLaunchAtLoginEnabled(bool enabled, QString *error);

    void onGroupViewToggleRequested(const QString &groupId);
    void onGroupsReordered(const QStringList &orderedGroupIds);
    void onPinClicked();
    void onCloseClicked();
    void onAddGroupClicked();
    void onSettingsClicked();
    void onSettingsChanged(const QString &fontFamily, int fontSize);
    void onLaunchModeRequested(bool singleClick);
    void onLaunchAtLoginRequested(bool enabled);
    void syncUpdateUi();
    void onGroupSubmitted(const QString &name, const QString &path);
    void handleDragEnter(QDragEnterEvent *event);
    void handleDragMove(QDragMoveEvent *event);
    void handleDrop(QDropEvent *event);
    void onGroupToggleRequested(const QString &groupId);
    void onGroupOpenRequested(const QString &groupId);
    void onGroupDeleteRequested(const QString &groupId);
    void onGroupDeleteConfirmed();
    void onAppActivated(const QString &appId);
    void onFolderActivated(const QString &path, const QString &name);
    void onEmptyAction(const QString &action);
    void onSearchChanged(const QString &text);
    void onWatcherTriggered();
    void onOverlayOpened();
    void onOverlayClosed();
    void showWindowFromTray();
    void hideToTray();
    void applyAlwaysOnTop(bool pinned);

    void setupDockBehavior();
    void beginWindowDrag(const QPoint &globalCursor);
    void moveWindowDrag(const QPoint &globalCursor);
    void endWindowDrag();
    void pollDock(const QPoint &globalCursor);
    QPoint currentWindowTopLeft() const;
    void setWindowTopLeft(const QPoint &topLeft);
    QPoint clampToWorkArea(const QPoint &desired, const QRect &avail) const;
    void startDockCollapse();
    void collapseDockedWindow();
    void revealDockedWindow();
    void animateDockTo(int targetY, bool reveal);
    void resetDockState();
    void startDockTimer();
    int dockHiddenY() const;

    enum class DockState { None, Top };
    struct ScanContext;
    AppState m_state;
    QString m_query;
    QString m_configWarning;
    QString m_configWarningDetail;
    bool m_configWriteProtected = false;
    QString m_statusNotice;
    int m_noticeSerial = 0;
    QString m_launchAtLoginValueName = QStringLiteral("MyDesk");
    bool m_enableTray = true;
    bool m_rememberWindowPlacement = true;
    bool m_asyncInitialScan = true;
    QSet<QString> m_initialScanIds;
    bool m_placementReady = false;
    bool m_quitting = false;
    bool m_trayHintShown = false;
    int m_desiredWidth = 380;
    int m_desiredHeight = 820;
    QPoint m_targetPos;
    bool m_nativeGeometryApplied = false;
    QString m_lastDir;
    QString m_pendingDeleteGroupId;

    TitleBar *m_titleBar = nullptr;
    SearchBox *m_searchBox = nullptr;
    AppListView *m_listView = nullptr;
    BottomBar *m_bottomBar = nullptr;
    AddGroupOverlay *m_overlay = nullptr;
    ConfirmOverlay *m_confirm = nullptr;
    SettingsOverlay *m_settingsOverlay = nullptr;
    UpdateManager *m_updateManager = nullptr;
    QAction *m_trayUpdateAction = nullptr;
    QTimer *m_autoUpdateTimer = nullptr;
    QString m_notifiedUpdateVersion;
    bool m_trayUpdateCheckPending = false;
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_watchTimer = nullptr;
    QShortcut *m_escapeShortcut = nullptr;
    QVector<QThread *> m_scanThreads;
    QHash<QString, qint64> m_scanGeneration;
    QSet<QString> m_rescanRequested;
    QTimer *m_watchHealthTimer = nullptr;
    QTimer *m_windowStateSaveTimer = nullptr;
    QSet<QString> m_pendingLaunches; // launch command dispatched; mask clears after short hold
    qint64 m_nextScanGeneration = 0;
    std::shared_ptr<ScanContext> m_scanContext;
    int m_trayRetryCount = 0;

    DockState m_dockState = DockState::None;
    bool m_dockCollapsed = false;
    bool m_dockAnimating = false;
    bool m_dockArmed = false;
    bool m_dockAutoPoll = true;
    QRect m_dockAvail;
    int m_dockX = 0;
    QTimer *m_dockTimer = nullptr;
    QVariantAnimation *m_dockAnim = nullptr;

    bool m_draggingWindow = false;
    bool m_dragMoved = false;
    QPoint m_dragStartCursor;
    QPoint m_dragGrabOffset;
    QPoint m_dragLastPos;
    int m_dragDesiredTop = 0;
    int m_dragScreenTop = 0;
    QRect m_dragAvail;
};
