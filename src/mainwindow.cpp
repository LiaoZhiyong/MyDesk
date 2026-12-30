#include "mainwindow.h"

#include "addgroupoverlay.h"
#include "applistview.h"
#include "chrome.h"
#include "confirmoverlay.h"
#include "icondraw.h"
#include "settingsoverlay.h"
#include "theme.h"
#include "updatemanager.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMoveEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSet>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QThread>
#include <QToolButton>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>
#include <QWindow>

#include <atomic>
#include <memory>

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>

namespace {
constexpr int kMinWindowWidth = 380;
constexpr int kWindowWidth = kMinWindowWidth;
constexpr int kMinWindowHeight = 480;
constexpr int kResizeBorder = 5;
constexpr int kSnapDistance = 16;
constexpr int kDockTriggerHeight = 2;
constexpr int kDragThreshold = 3;

int hitTestResize(HWND hwnd, LPARAM lParam, qreal dpr)
{
    if (!hwnd || IsZoomed(hwnd) || IsIconic(hwnd)) return HTCLIENT;
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) return HTCLIENT;

    const int x = GET_X_LPARAM(lParam);
    const int y = GET_Y_LPARAM(lParam);
    if (x < wr.left || x >= wr.right || y < wr.top || y >= wr.bottom) return HTNOWHERE;

    const int border = qMax(1, qRound(kResizeBorder * dpr));
    const bool onLeft = x < wr.left + border;
    const bool onRight = x >= wr.right - border;
    const bool onTop = y < wr.top + border;
    const bool onBottom = y >= wr.bottom - border;

    if (onTop && onLeft) return HTTOPLEFT;
    if (onTop && onRight) return HTTOPRIGHT;
    if (onBottom && onLeft) return HTBOTTOMLEFT;
    if (onBottom && onRight) return HTBOTTOMRIGHT;
    if (onLeft) return HTLEFT;
    if (onRight) return HTRIGHT;
    if (onTop) return HTTOP;
    if (onBottom) return HTBOTTOM;
    return HTCLIENT;
}

bool backupUnreadableConfig(const QString &sourcePath, QString *backupPath, QString *error)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    QString candidate = sourcePath + QStringLiteral(".corrupt-") + stamp + QStringLiteral(".bak");
    for (int i = 1; QFileInfo::exists(candidate); ++i)
        candidate = sourcePath + QStringLiteral(".corrupt-") + stamp + QStringLiteral("-") +
                    QString::number(i) + QStringLiteral(".bak");
    if (!QFile::copy(sourcePath, candidate)) {
        if (error) *error = QStringLiteral("无法备份原配置文件：%1").arg(sourcePath);
        return false;
    }
    if (backupPath) *backupPath = candidate;
    return true;
}

QString settingsRunKeyPath()
{
    return QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
}

// Keep the hourglass mask briefly after ShellExecute accepts the launch command so the user
// gets clear feedback and rapid repeat clicks stay blocked while the shell processes the call.
constexpr int kLaunchMaskHoldMs = 600;

bool hasExistingDirectoryUrl(const QMimeData *mime)
{
    if (!mime || !mime->hasUrls()) return false;
    for (const QUrl &url : mime->urls()) {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir()) return true;
    }
    return false;
}

QString uniqueGroupNameForDir(const QString &path, const QSet<QString> &existingLowerNames)
{
    const QString clean = QDir::cleanPath(QDir(path).absolutePath());
    QString base = QFileInfo(clean).fileName().trimmed();
    if (base.isEmpty()) base = QDir(clean).dirName().trimmed();
    if (base.isEmpty()) base = QStringLiteral("分组");
    base = base.left(16).trimmed();
    if (!existingLowerNames.contains(base.toLower())) return base;

    for (int i = 2; ; ++i) {
        const QString suffix = QStringLiteral(" ") + QString::number(i);
        const QString prefix = base.left(qMax(1, 16 - suffix.size())).trimmed();
        const QString candidate = prefix + suffix;
        if (!existingLowerNames.contains(candidate.toLower())) return candidate;
    }
}
}

struct MainWindow::ScanContext {
    std::atomic_bool cancelled{false};
};

MainWindow::MainWindow(const QString &configPath, bool enableTray, QWidget *parent,
                       bool rememberWindowPlacement, bool asyncInitialScan)
    : QWidget(parent)
    , m_enableTray(enableTray)
    , m_rememberWindowPlacement(rememberWindowPlacement)
    , m_asyncInitialScan(asyncInitialScan)
    , m_scanContext(std::make_shared<ScanContext>())
{
    setWindowTitle(QStringLiteral("MyDesk · 桌面抽屉"));
    setWindowIcon(makeBrandIcon());
    setWindowFlags(Qt::Window);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setMinimumSize(kMinWindowWidth, kMinWindowHeight);

    m_state.configPath = configPath.trimmed().isEmpty()
                             ? Backend::defaultConfigPath()
                             : QDir::cleanPath(QFileInfo(configPath.trimmed()).absoluteFilePath());

    setupUi();
    // Create the native HWND before any initial directory scan so a second launch can find it.
    prepareNativeWindow();

    QString loadError;
    const Backend::LoadResult loadResult = Backend::loadConfig(m_state, &loadError);
    if (loadResult == Backend::LoadResult::Error) {
        QString backupPath;
        QString backupError;
        const bool backedUp = backupUnreadableConfig(m_state.configPath, &backupPath, &backupError);
        m_configWriteProtected = !backedUp;
        setConfigWarning(
            backedUp ? QStringLiteral("配置损坏：原文件已备份，后续修改可正常保存")
                     : QStringLiteral("配置损坏且无法备份：已保护原文件不被覆盖"),
            loadError + QLatin1Char('\n') +
                (backedUp ? QStringLiteral("原配置备份：%1").arg(backupPath) : backupError));
    }
    // Screenshot mode keeps a synchronous first scan for deterministic captures;
    // normal startup defers scanning to background workers so the window appears first.
    if (!m_asyncInitialScan) Backend::scanAllGroups(m_state);

    QScreen *screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1440, 900);
    m_desiredWidth = kWindowWidth;
    m_desiredHeight = qBound(kMinWindowHeight, avail.height() - 48, 820);
    m_targetPos = QPoint(avail.x() + (avail.width() - m_desiredWidth) / 2,
                         avail.y() + (avail.height() - m_desiredHeight) / 2);
    resize(m_desiredWidth, m_desiredHeight);
    restoreWindowPlacement();

    m_windowStateSaveTimer = new QTimer(this);
    m_windowStateSaveTimer->setSingleShot(true);
    m_windowStateSaveTimer->setInterval(600);
    connect(m_windowStateSaveTimer, &QTimer::timeout, this, [this]() {
        if (m_rememberWindowPlacement && m_placementReady && !m_quitting && isVisible())
            flushWindowState();
    });


    applyAppearance();
    applyAlwaysOnTop(m_state.pinned);

    setupWatchers();
    m_placementReady = true;

    if (m_asyncInitialScan) {
        QStringList initialIds;
        for (const Group &group : m_state.groups) {
            if (!group.path.trimmed().isEmpty()) initialIds.append(group.id);
        }
        for (const QString &id : initialIds) m_initialScanIds.insert(id);
        for (const QString &id : initialIds) startGroupScan(id, true);
    }

    refreshAll();
    // Show the window first; create the tray icon on the next event-loop turn.
    if (m_enableTray) QTimer::singleShot(0, this, [this]() { if (!m_tray) setupTray(); });
}

MainWindow::~MainWindow()
{
    if (m_scanContext) m_scanContext->cancelled.store(true);
    for (QThread *thread : m_scanThreads) {
        if (!thread) continue;
        if (thread->isRunning()) thread->wait(3000);
    }
    for (QThread *thread : m_scanThreads) {
        if (!thread) continue;
        if (!thread->isRunning()) {
            delete thread;
        } else {
            // Never delete a running QThread. The worker checks m_scanContext and posts
            // no result after cancellation; let process teardown reclaim a stuck worker.
            disconnect(thread, nullptr, this, nullptr);
            connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        }
    }
    m_scanThreads.clear();
    if (m_tray) m_tray->hide();
}

void MainWindow::setupUi()
{
    m_titleBar = new TitleBar(this);
    m_searchBox = new SearchBox(this);
    m_listView = new AppListView(&m_state, this);
    m_bottomBar = new BottomBar(this);
    m_overlay = new AddGroupOverlay(this);
    m_confirm = new ConfirmOverlay(this);
    m_settingsOverlay = new SettingsOverlay(this);
    m_updateManager = new UpdateManager(QCoreApplication::applicationVersion(), this);

    setObjectName(QStringLiteral("mainWindow"));
    m_listView->setObjectName(QStringLiteral("appListView"));
    m_searchBox->edit()->installEventFilter(this);

    // Accept dropped folders anywhere in the window, including over child widgets
    // (such as the search line edit) that would otherwise swallow URI drops.
    setAcceptDrops(true);
    for (QWidget *child : findChildren<QWidget *>()) child->installEventFilter(this);

    connect(m_titleBar, &TitleBar::pinClicked, this, &MainWindow::onPinClicked);
    connect(m_titleBar, &TitleBar::settingsClicked, this, &MainWindow::onSettingsClicked);
    connect(m_titleBar, &TitleBar::closeClicked, this, &MainWindow::onCloseClicked);
    setupDockBehavior();
    connect(m_searchBox->edit(), &QLineEdit::textChanged, this, &MainWindow::onSearchChanged);
    connect(m_listView, &AppListView::appActivated, this, &MainWindow::onAppActivated);
    connect(m_listView, &AppListView::groupViewToggleRequested, this, &MainWindow::onGroupViewToggleRequested);
    connect(m_listView, &AppListView::groupsReordered, this, &MainWindow::onGroupsReordered);
    connect(m_listView, &AppListView::folderActivated, this, &MainWindow::onFolderActivated);
    connect(m_listView, &AppListView::groupToggleRequested, this, &MainWindow::onGroupToggleRequested);
    connect(m_listView, &AppListView::groupOpenRequested, this, &MainWindow::onGroupOpenRequested);
    connect(m_listView, &AppListView::groupDeleteRequested, this, &MainWindow::onGroupDeleteRequested);
    connect(m_listView, &AppListView::emptyActionRequested, this, &MainWindow::onEmptyAction);
    connect(m_overlay, &AddGroupOverlay::submitted, this, &MainWindow::onGroupSubmitted);
    connect(m_confirm, &ConfirmOverlay::confirmed, this, &MainWindow::onGroupDeleteConfirmed);
    connect(m_bottomBar->addGroupButton(), &QToolButton::clicked, this, &MainWindow::onAddGroupClicked);
    connect(m_settingsOverlay, &SettingsOverlay::settingsChanged, this, &MainWindow::onSettingsChanged);
    connect(m_settingsOverlay, &SettingsOverlay::launchAtLoginRequested, this, &MainWindow::onLaunchAtLoginRequested);
    connect(m_settingsOverlay, &SettingsOverlay::launchModeRequested, this, &MainWindow::onLaunchModeRequested);
    connect(m_settingsOverlay, &SettingsOverlay::autoUpdateCheckRequested, this, [this](bool enabled) {
        m_state.autoCheckUpdate = enabled;
        saveState();
    });
    connect(m_settingsOverlay, &SettingsOverlay::checkUpdateRequested, this, [this]() {
        m_trayUpdateCheckPending = false;
        m_updateManager->checkForUpdates(true);
    });
    connect(m_settingsOverlay, &SettingsOverlay::upgradeRequested, this, [this]() {
        m_updateManager->startUpgrade(m_state.configPath);
    });
    connect(m_updateManager, &UpdateManager::stateChanged, this, &MainWindow::syncUpdateUi);
    connect(m_updateManager, &UpdateManager::checkCompleted, this,
            [this](bool updateAvailable, bool manual, const QString &message) {
                if (updateAvailable && !manual) {
                    const QString version = m_updateManager->release().version;
                    if (version != m_notifiedUpdateVersion) {
                        m_notifiedUpdateVersion = version;
                        const QString notice = QStringLiteral("发现新版本 v%1，可在设置中升级").arg(version);
                        showTransientStatus(notice);
                        if (m_tray)
                            m_tray->showMessage(QStringLiteral("MyDesk 新版本"), notice,
                                                QSystemTrayIcon::Information, 5000);
                    }
                } else if (manual && m_trayUpdateCheckPending) {
                    m_trayUpdateCheckPending = false;
                    if (m_tray)
                        m_tray->showMessage(QStringLiteral("MyDesk 更新检查"), message,
                                            QSystemTrayIcon::Information, 5000);
                    if (updateAvailable) {
                        showWindowFromTray();
                        onSettingsClicked();
                    }
                }
            });
    connect(m_updateManager, &UpdateManager::upgradeFailed, this, [this](const QString &message) {
        const QString pageUrl = m_updateManager->release().pageUrl;
        if (!pageUrl.isEmpty()) {
            QMessageBox box(QMessageBox::Warning, QStringLiteral("在线升级失败"), message, QMessageBox::NoButton, this);
            QPushButton *openPageBtn = box.addButton(QStringLiteral("打开下载页"), QMessageBox::AcceptRole);
            box.addButton(QStringLiteral("关闭"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() == openPageBtn)
                QDesktopServices::openUrl(QUrl(pageUrl));
        } else {
            QMessageBox::warning(this, QStringLiteral("在线升级失败"), message);
        }
    });
    connect(m_updateManager, &UpdateManager::upgradeReadyToQuit, this, [this]() {
        if (m_windowStateSaveTimer) m_windowStateSaveTimer->stop();
        flushWindowState();
        m_quitting = true;
        if (m_scanContext) m_scanContext->cancelled.store(true);
        if (m_tray) m_tray->hide();
        qApp->quit();
    });
    connect(m_overlay, &AddGroupOverlay::closed, this, &MainWindow::onOverlayClosed);
    connect(m_confirm, &ConfirmOverlay::closed, this, &MainWindow::onOverlayClosed);
    connect(m_settingsOverlay, &SettingsOverlay::closed, this, &MainWindow::onOverlayClosed);

    m_escapeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    m_escapeShortcut->setContext(Qt::WindowShortcut);
    connect(m_escapeShortcut, &QShortcut::activated, this, [this]() {
        if (m_confirm->isOpen()) {
            m_confirm->closeOverlay();
            return;
        }
        if (m_overlay->isOpen()) {
            m_overlay->closeOverlay();
            return;
        }
        if (m_settingsOverlay->isOpen()) {
            m_settingsOverlay->closeOverlay();
            return;
        }
        if (!m_query.isEmpty() || !m_searchBox->edit()->text().isEmpty()) {
            clearSearchSilently();
            refreshAll();
            m_listView->setFocus(Qt::OtherFocusReason);
        }
    });
}

void MainWindow::setupTray()
{
    if (m_tray) return;
    if (!m_enableTray || !QSystemTrayIcon::isSystemTrayAvailable()) {
        if (m_enableTray && !m_quitting && m_trayRetryCount < 12) {
            ++m_trayRetryCount;
            QTimer::singleShot(5000, this, [this]() {
                if (!m_tray && !m_quitting) setupTray();
            });
        }
        return;
    }
    m_trayRetryCount = 0;

    m_tray = new QSystemTrayIcon(makeBrandIcon(), this);
    m_tray->setToolTip(QStringLiteral("MyDesk · 桌面抽屉"));
    m_trayMenu = new QMenu(this);
    QAction *showAction = m_trayMenu->addAction(QStringLiteral("显示 MyDesk"));
    m_trayUpdateAction = m_trayMenu->addAction(QStringLiteral("检查更新"));
    connect(m_trayUpdateAction, &QAction::triggered, this, [this]() {
        if (m_updateManager->canUpgrade()) {
            m_updateManager->startUpgrade(m_state.configPath);
        } else {
            m_trayUpdateCheckPending = true;
            m_updateManager->checkForUpdates(true);
        }
    });
    m_trayMenu->addSeparator();
    QAction *openConfigAction = m_trayMenu->addAction(QStringLiteral("打开配置目录"));
    m_trayMenu->addSeparator();
    QAction *quitAction = m_trayMenu->addAction(QStringLiteral("退出 MyDesk"));
    connect(showAction, &QAction::triggered, this, &MainWindow::showWindowFromTray);
    connect(openConfigAction, &QAction::triggered, this, [this]() {
        QString error;
        if (!Backend::openConfigDirectory(m_state, &error)) {
            showWindowFromTray();
            showTransientStatus(error);
        }
    });
    connect(quitAction, &QAction::triggered, this, [this]() {
        flushWindowState();
        m_quitting = true;
        if (m_scanContext) m_scanContext->cancelled.store(true);
        if (m_tray) m_tray->hide();
        qApp->quit();
    });
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            if (isVisible() && !isMinimized()) hide();
            else showWindowFromTray();
        }
    });
    m_tray->show();
}

void MainWindow::setupWatchers()
{
    if (!m_watcher) {
        m_watcher = new QFileSystemWatcher(this);
        m_watchTimer = new QTimer(this);
        m_watchTimer->setSingleShot(true);
        m_watchTimer->setInterval(350);
        connect(m_watchTimer, &QTimer::timeout, this, &MainWindow::onWatcherTriggered);
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
            // Throttle instead of restarting on every event: a continuously changing
            // directory must still refresh periodically.
            if (m_watchTimer && !m_watchTimer->isActive()) m_watchTimer->start();
        });
    }

    if (!m_watchHealthTimer) {
        m_watchHealthTimer = new QTimer(this);
        m_watchHealthTimer->setInterval(2000);
        connect(m_watchHealthTimer, &QTimer::timeout, this, [this]() {
            // Local-drive fallback only: catching a rare missed OS notification without
            // polling offline UNC network shares on the GUI thread.
            for (const Group &group : m_state.groups) {
                const QString native = QDir::toNativeSeparators(group.path);
                if (group.path.isEmpty() || native.startsWith(QStringLiteral("\\\\"))) continue;
                if (!group.scanning && group.exists != QDir(group.path).exists()) {
                    onWatcherTriggered();
                    return;
                }
            }
        });
        m_watchHealthTimer->start();
    }

    QStringList desired;
    for (const Group &group : m_state.groups) {
        if (group.path.trimmed().isEmpty()) continue;
        // For a temporarily missing directory (USB/network share/deleted folder), watch
        // its nearest existing parent so recreation triggers a refresh and re-watch.
        QString candidate = QDir::cleanPath(QDir(group.path).absolutePath());
        while (!candidate.isEmpty() && !QDir(candidate).exists()) {
            const QString parent = QFileInfo(candidate).absolutePath();
            if (parent == candidate) break;
            candidate = parent;
        }
        if (candidate.isEmpty() || !QDir(candidate).exists()) continue;
        const QString nativePath = QDir::toNativeSeparators(candidate);
        if (!desired.contains(nativePath, Qt::CaseInsensitive)) desired.append(nativePath);
    }

    const QStringList current = m_watcher->directories();
    QStringList toRemove;
    for (const QString &path : current) {
        bool keep = false;
        for (const QString &d : desired) {
            if (d.compare(path, Qt::CaseInsensitive) == 0) { keep = true; break; }
        }
        if (!keep) toRemove.append(path);
    }
    QStringList toAdd;
    for (const QString &path : desired) {
        bool present = false;
        for (const QString &c : current) {
            if (c.compare(path, Qt::CaseInsensitive) == 0) { present = true; break; }
        }
        if (!present) toAdd.append(path);
    }
    if (!toRemove.isEmpty()) m_watcher->removePaths(toRemove);
    if (!toAdd.isEmpty()) m_watcher->addPaths(toAdd);
}

void MainWindow::onWatcherTriggered()
{
    setupWatchers();
    QStringList ids;
    for (const Group &group : m_state.groups) {
        if (!group.path.trimmed().isEmpty()) ids.append(group.id);
    }
    for (const QString &id : ids) startGroupScan(id, false);
    refreshAll();
}

bool MainWindow::anyOverlayOpen() const
{
    return (m_overlay && m_overlay->isOpen())
        || (m_confirm && m_confirm->isOpen())
        || (m_settingsOverlay && m_settingsOverlay->isOpen());
}

void MainWindow::onOverlayOpened()
{
    if (m_listView) m_listView->clearDoubleClickState();
    if (m_titleBar) m_titleBar->setEnabled(false);
    if (m_searchBox) m_searchBox->setEnabled(false);
    if (m_listView) m_listView->setEnabled(false);
    if (m_bottomBar) m_bottomBar->setEnabled(false);
}

void MainWindow::onOverlayClosed()
{
    if (anyOverlayOpen()) return;
    if (m_titleBar) m_titleBar->setEnabled(true);
    if (m_searchBox) m_searchBox->setEnabled(true);
    if (m_listView) m_listView->setEnabled(true);
    if (m_bottomBar) m_bottomBar->setEnabled(true);
    if (m_listView) m_listView->clearDoubleClickState();

    // If anything changed the search edit while an overlay was open, reconcile the query.
    const QString text = m_searchBox ? m_searchBox->edit()->text() : QString();
    if (text.trimmed() != m_query) {
        m_query = text.trimmed();
        if (m_searchBox) m_searchBox->updateStateForText(!text.isEmpty());
    }
    refreshAll();
    if (m_listView && isVisible() && !m_quitting)
        m_listView->setFocus(Qt::OtherFocusReason);
}

void MainWindow::applyAppearance()
{
    Theme::setFontPreferences(m_state.fontFamily, m_state.fontSize);
    m_titleBar->update();
    m_searchBox->refreshFonts();
    m_bottomBar->refreshFonts();
    m_overlay->refreshFonts();
    m_confirm->refreshFonts();
    m_settingsOverlay->refreshFonts();
    m_listView->configure(m_query);
}

void MainWindow::restoreWindowPlacement()
{
    if (!m_rememberWindowPlacement || !m_state.placement.valid) return;
    const WindowPlacement &p = m_state.placement;

    QScreen *target = nullptr;
    if (!p.screenName.isEmpty()) {
        for (QScreen *candidate : QGuiApplication::screens()) {
            if (candidate->name() == p.screenName) { target = candidate; break; }
        }
    }
    if (!target) target = QGuiApplication::primaryScreen();

    const QRect avail = target ? target->availableGeometry() : QRect(0, 0, 1440, 900);
    const QRect full = target ? target->geometry() : avail;
    const int maxW = qMax(kMinWindowWidth, full.width());
    const int maxH = qMax(kMinWindowHeight, qMax(avail.height(), full.height()));
    // Ratios are relative to Qt logical availableGeometry (already DPI-scaled), so they adapt
    // cleanly to both resolution changes and different display scaling factors.
    m_desiredWidth = qBound(kMinWindowWidth, qRound(p.widthRatio * avail.width()), maxW);
    m_desiredHeight = qBound(kMinWindowHeight, qRound(p.heightRatio * avail.height()), maxH);
    resize(m_desiredWidth, m_desiredHeight);

    const int centerX = avail.left() + qRound(p.centerXRatio * avail.width());
    const int restoredX = centerX - m_desiredWidth / 2;
    const int restoredY = avail.top() + qRound(p.centerYRatio * avail.height()) - m_desiredHeight / 2;

    if (p.dockedTop) {
        m_dockState = DockState::Top;
        m_dockAvail = avail;
        m_dockX = qBound(avail.left(), restoredX, qMax(avail.left(), avail.right() + 1 - m_desiredWidth));
        m_dockCollapsed = p.dockedCollapsed;
        m_dockArmed = false;
        m_dockAnimating = false;
        if (m_titleBar) m_titleBar->setDockCollapsed(m_dockCollapsed);
        const int y = m_dockCollapsed ? dockHiddenY() : avail.top();
        m_targetPos = QPoint(m_dockX, y);
        return;
    }

    m_dockState = DockState::None;
    m_dockCollapsed = false;
    if (m_titleBar) m_titleBar->setDockCollapsed(false);
    m_targetPos = clampToWorkArea(QPoint(restoredX, restoredY), avail);
}

void MainWindow::captureWindowPlacement()
{
    WindowPlacement p;
    int w = qMax(kMinWindowWidth, width());
    int h = qMax(kMinWindowHeight, height());
    p.dockedTop = (m_dockState == DockState::Top);
    p.dockedCollapsed = p.dockedTop && m_dockCollapsed;

    QPoint topLeft = currentWindowTopLeft();
    if (p.dockedTop && m_dockAvail.isValid())
        topLeft = QPoint(m_dockX, m_dockAvail.top());

    if (isMaximized()) {
        const QRect normal = normalGeometry();
        if (normal.width() >= kMinWindowWidth && normal.height() >= kMinWindowHeight) {
            w = normal.width();
            h = normal.height();
            topLeft = normal.topLeft();
        }
    }

    QScreen *sc = nullptr;
    if (p.dockedTop && m_dockAvail.isValid()) sc = QGuiApplication::screenAt(m_dockAvail.center());
    if (!sc) sc = QGuiApplication::screenAt(topLeft);
    if (!sc) sc = screen();
    if (sc) p.screenName = sc->name();

    const QRect avail = sc ? sc->availableGeometry() : QRect();
    p.valid = (avail.width() > 0 && avail.height() > 0);
    if (p.valid) {
        const int anchorX = p.dockedTop ? m_dockX : topLeft.x();
        const double centerX = anchorX + w / 2.0;
        const double centerY = topLeft.y() + h / 2.0;
        p.centerXRatio = qBound(-0.25, (centerX - avail.left()) / avail.width(), 1.25);
        p.centerYRatio = qBound(-0.25, (centerY - avail.top()) / avail.height(), 1.25);
        p.widthRatio = qBound(0.05, double(w) / avail.width(), 2.0);
        p.heightRatio = qBound(0.05, double(h) / avail.height(), 2.0);
    }

    m_state.placement = p;
}

void MainWindow::flushWindowState()
{
    if (!m_rememberWindowPlacement) return;
    captureWindowPlacement();
    saveState();
}

void MainWindow::scheduleWindowStateSave()
{
    if (m_rememberWindowPlacement && m_placementReady && !m_quitting && isVisible() &&
        m_windowStateSaveTimer) {
        m_windowStateSaveTimer->start();
    }
}

void MainWindow::setConfigWarning(const QString &shortText, const QString &detail)
{
    m_configWarning = shortText;
    m_configWarningDetail = detail.isEmpty() ? shortText : detail;
    if (m_bottomBar) m_bottomBar->setToolTip(m_configWarningDetail);
    updateChrome();
}

void MainWindow::showTransientStatus(const QString &message)
{
    m_statusNotice = message;
    const int serial = ++m_noticeSerial;
    if (m_bottomBar) m_bottomBar->setToolTip(message);
    updateChrome();
    QTimer::singleShot(5000, this, [this, serial, message]() {
        if (serial != m_noticeSerial || m_statusNotice != message) return;
        m_statusNotice.clear();
        m_bottomBar->setToolTip(QString());
        updateChrome();
    });
}

void MainWindow::saveState()
{
    if (m_configWriteProtected) {
        updateChrome();
        return;
    }
    QString error;
    if (!Backend::saveConfig(m_state, &error)) {
        setConfigWarning(QStringLiteral("配置保存失败：本次更改未写入磁盘"), error);
        return;
    }
    m_configWarning.clear();
    m_configWarningDetail.clear();
    if (m_bottomBar) m_bottomBar->setToolTip(QString());
    updateChrome();
}

void MainWindow::refreshAll()
{
    m_titleBar->setPinned(m_state.pinned);
    m_listView->configure(m_query);
    updateChrome();
}

void MainWindow::updateChrome()
{
    if (m_bottomBar) {
        QLabel *label = m_bottomBar->findChild<QLabel *>(QStringLiteral("statusText"));
        if (!m_configWarning.isEmpty()) {
            m_bottomBar->setStatus(m_configWarning);
            if (label) label->setToolTip(m_configWarningDetail);
            return;
        }
        if (!m_statusNotice.isEmpty()) {
            m_bottomBar->setStatus(m_statusNotice);
            if (label) label->setToolTip(m_statusNotice);
            return;
        }
        m_bottomBar->setToolTip(QString());
        if (label) label->setToolTip(QString());
    }

    QSet<QString> seen;
    for (const Group &group : m_state.groups) {
        for (const AppEntry &app : group.apps) seen.insert(app.id);
    }

    const bool searching = !m_query.isEmpty();
    const int shown = m_listView->visibleRowCount();
    m_bottomBar->setStatus(searching ? QStringLiteral("找到 %1 个结果").arg(shown)
                                     : QStringLiteral("%1 个应用 · %2 个分组")
                                           .arg(seen.size())
                                           .arg(m_state.groups.size()));
}

void MainWindow::startGroupScan(const QString &groupId, bool clearExisting)
{
    Group snapshot;
    bool found = false;
    for (const Group &group : m_state.groups) {
        if (group.id == groupId) {
            if (group.scanning) {
                // One worker per group: remember that newer changes happened while it ran,
                // then immediately follow up once the current scan is applied.
                m_rescanRequested.insert(groupId);
                return;
            }
            snapshot = group;
            found = true;
            break;
        }
    }
    if (!found) { m_rescanRequested.remove(groupId); return; }
    m_rescanRequested.remove(groupId);
    const qint64 generation = ++m_nextScanGeneration;
    m_scanGeneration.insert(groupId, generation);
    snapshot.scanning = true;
    for (Group &group : m_state.groups) {
        if (group.id != groupId) continue;
        group.scanning = true;
        if (clearExisting) {
            group.exists = false;
            group.apps.clear();
            group.dirs.clear();
        }
        break;
    }

    QPointer<MainWindow> self(this);
    const std::shared_ptr<ScanContext> context = m_scanContext;
    QThread *thread = QThread::create([context, groupId, snapshot, generation, self]() mutable {
        Backend::scanGroup(snapshot);
        if (context->cancelled.load()) return;
        // Invoke on the application (main) thread so QPointer is only dereferenced on
        // the GUI thread and queued work is dropped once MainWindow is destroyed.
        QMetaObject::invokeMethod(qApp, [context, groupId, snapshot, generation, self]() {
            if (context->cancelled.load() || !self) return;
            self->applyGroupScan(groupId, snapshot, generation);
        }, Qt::QueuedConnection);
    });
    m_scanThreads.append(thread);
    connect(thread, &QThread::finished, this, [this, thread]() {
        m_scanThreads.removeAll(thread);
        thread->deleteLater();
    });
    thread->start();
}

void MainWindow::applyGroupScan(const QString &groupId, const Group &scanned, qint64 generation)
{
    if ((m_scanContext && m_scanContext->cancelled.load()) ||
        m_scanGeneration.value(groupId, -1) != generation)
        return;
    bool updated = false;
    for (Group &group : m_state.groups) {
        if (group.id != groupId) continue;
        group.exists = scanned.exists;
        group.apps = scanned.apps;
        group.dirs = scanned.dirs;
        group.scanning = false;
        updated = true;
        break;
    }
    if (!updated) { m_rescanRequested.remove(groupId); m_initialScanIds.remove(groupId); return; }
    m_initialScanIds.remove(groupId);
    refreshAll();
    setupWatchers();
    if (m_rescanRequested.remove(groupId) && m_listView)
        startGroupScan(groupId, false);
}

void MainWindow::clearSearchSilently()
{
    {
        const QSignalBlocker blocker(m_searchBox->edit());
        m_searchBox->edit()->clear();
    }
    m_query.clear();
    m_searchBox->updateStateForText(false);
}

// ---------------------------------------------------------------------------
// Window chrome actions
// ---------------------------------------------------------------------------

void MainWindow::onGroupViewToggleRequested(const QString &groupId)
{
    if (anyOverlayOpen()) return;
    for (Group &group : m_state.groups) {
        if (group.id == groupId) {
            group.viewMode = (group.viewMode == ViewMode::List) ? ViewMode::Grid : ViewMode::List;
            break;
        }
    }
    saveState();
    refreshAll();
}

void MainWindow::applyAlwaysOnTop(bool pinned)
{
    // A top-docked window stays above normal windows so the hover trigger strip remains
    // visible and the revealed drawer is not hidden behind other windows.
    const bool topmost = pinned || m_dockState == DockState::Top;
    // Keep Qt's WindowStaysOnTopHint in sync via QWindow::setFlag (does not hide a widget).
    // When this flag matches, Qt's requestActivateWindow foreground-lock workaround skips
    // its TOPMOST -> NOTOPMOST toggle and no longer strips our native topmost state.
    if (QWindow *wh = windowHandle()) {
        if (wh->flags().testFlag(Qt::WindowStaysOnTopHint) != topmost) {
            wh->setFlag(Qt::WindowStaysOnTopHint, topmost);
            // QWindow flag application rewrites native style bits; restore our custom frame.
            prepareNativeWindow();
        }
    }
    SetWindowPos(reinterpret_cast<HWND>(winId()),
                 topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void MainWindow::onGroupsReordered(const QStringList &orderedGroupIds)
{
    if (orderedGroupIds.isEmpty()) return;
    QVector<Group> reordered;
    QSet<QString> added;
    for (const QString &id : orderedGroupIds) {
        if (added.contains(id)) continue;
        for (const Group &group : m_state.groups) {
            if (group.id == id) {
                reordered.append(group);
                added.insert(id);
                break;
            }
        }
    }
    for (const Group &group : m_state.groups) {
        if (!added.contains(group.id)) reordered.append(group);
    }
    if (reordered.size() != m_state.groups.size()) return;
    m_state.groups = reordered;
    saveState();
    refreshAll();
}

void MainWindow::onPinClicked()
{
    if (anyOverlayOpen()) return;
    m_state.pinned = !m_state.pinned;
    saveState();
    applyAlwaysOnTop(m_state.pinned);
    m_titleBar->setPinned(m_state.pinned);
}

void MainWindow::hideToTray()
{
    flushWindowState();
    hide();
    if (m_tray && !m_trayHintShown) {
        m_trayHintShown = true;
        m_tray->showMessage(QStringLiteral("MyDesk"),
                            QStringLiteral("MyDesk 已收起到系统托盘，单击托盘图标可以重新打开。"),
                            QSystemTrayIcon::Information, 2600);
    }
}

void MainWindow::onCloseClicked()
{
    if (m_tray && m_tray->isVisible()) {
        hideToTray();
    } else {
        if (m_windowStateSaveTimer) m_windowStateSaveTimer->stop();
        flushWindowState();
        m_quitting = true;
        qApp->quit();
    }
}

void MainWindow::showWindowFromTray()
{
    if (isMinimized()) showNormal();
    show();
    raise();
    activateWindow();
}

void MainWindow::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    resetDockState();
}

void MainWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        if (isMinimized()) resetDockState();
        applyAlwaysOnTop(m_state.pinned);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_quitting && m_tray && m_tray->isVisible()) {
        event->ignore();
        hideToTray();
        return;
    }
    // quitOnLastWindowClosed is disabled whenever tray support is requested. If the
    // tray is unavailable, an accepted close (Alt+F4) must still terminate the app.
    if (m_windowStateSaveTimer) m_windowStateSaveTimer->stop();
    flushWindowState();
    m_quitting = true;
    if (m_scanContext) m_scanContext->cancelled.store(true);
    qApp->setQuitOnLastWindowClosed(true);
    event->accept();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != this) {
        if (event->type() == QEvent::DragEnter) {
            auto *de = static_cast<QDragEnterEvent *>(event);
            if (de->mimeData() && de->mimeData()->hasUrls()) {
                handleDragEnter(de);
                return true;
            }
        } else if (event->type() == QEvent::DragMove) {
            auto *de = static_cast<QDragMoveEvent *>(event);
            if (de->mimeData() && de->mimeData()->hasUrls()) {
                handleDragMove(de);
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto *de = static_cast<QDropEvent *>(event);
            if (de->mimeData() && de->mimeData()->hasUrls()) {
                handleDrop(de);
                return true;
            }
        }
    }
    if (watched == m_searchBox->edit() && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            if (m_confirm->isOpen()) {
                m_confirm->closeOverlay();
                return true;
            }
            if (m_overlay->isOpen()) {
                m_overlay->closeOverlay();
                return true;
            }
            if (m_settingsOverlay->isOpen()) {
                m_settingsOverlay->closeOverlay();
                return true;
            }
            if (!m_searchBox->edit()->text().isEmpty() || !m_query.isEmpty()) {
                clearSearchSilently();
                refreshAll();
                m_listView->setFocus(Qt::OtherFocusReason);
                return true;
            }
        } else if (ke->key() == Qt::Key_Down) {
            m_listView->setFocus(Qt::OtherFocusReason);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------------------
// Group & item actions
// ---------------------------------------------------------------------------

void MainWindow::onAddGroupClicked()
{
    if (anyOverlayOpen()) return;
    QStringList names;
    for (const Group &group : m_state.groups) names << group.name;
    m_overlay->setExistingNames(names);
    m_overlay->setInitialDirectory(!m_lastDir.isEmpty() && QDir(m_lastDir).exists()
                                       ? m_lastDir
                                       : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    m_overlay->open();
    onOverlayOpened();
}

void MainWindow::onSettingsClicked()
{
    if (anyOverlayOpen()) return;
    m_settingsOverlay->open(m_state.fontFamily, m_state.fontSize, readLaunchAtLoginEnabled(),
                            m_state.singleClickLaunch, m_state.autoCheckUpdate);
    syncUpdateUi();
    onOverlayOpened();
}

void MainWindow::onSettingsChanged(const QString &fontFamily, int fontSize)
{
    m_state.fontFamily = fontFamily.trimmed();
    m_state.fontSize = qBound(10, fontSize, 20);
    applyAppearance();
    saveState();
}

void MainWindow::onLaunchModeRequested(bool singleClick)
{
    m_state.singleClickLaunch = singleClick;
    saveState();
}

void MainWindow::syncUpdateUi()
{
    if (!m_updateManager) return;
    const UpdateManager::State state = m_updateManager->state();
    const bool busy = state == UpdateManager::State::Checking
                      || state == UpdateManager::State::Downloading
                      || state == UpdateManager::State::Installing;
    if (m_settingsOverlay) {
        m_settingsOverlay->setUpdateStatus(m_updateManager->statusText(), busy, m_updateManager->canUpgrade());
    }
    if (m_trayUpdateAction) {
        m_trayUpdateAction->setEnabled(!busy);
        m_trayUpdateAction->setText(m_updateManager->canUpgrade()
                                        ? QStringLiteral("升级到 v%1").arg(m_updateManager->release().version)
                                        : (state == UpdateManager::State::Checking
                                               ? QStringLiteral("正在检查更新…")
                                               : QStringLiteral("检查更新")));
    }
}

void MainWindow::startAutoUpdateChecks()
{
    if (m_autoUpdateTimer) return;
    m_autoUpdateTimer = new QTimer(this);
    m_autoUpdateTimer->setInterval(6 * 60 * 60 * 1000);
    connect(m_autoUpdateTimer, &QTimer::timeout, this, [this]() {
        if (!m_quitting && m_state.autoCheckUpdate)
            m_updateManager->checkForUpdates(false);
    });
    m_autoUpdateTimer->start();
    QTimer::singleShot(3500, this, [this]() {
        if (!m_quitting && m_state.autoCheckUpdate)
            m_updateManager->checkForUpdates(false);
    });
}

QString MainWindow::launchAtLoginCommand() const
{
    const QString exe = QDir::toNativeSeparators(
        QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath());
    QString command = QStringLiteral("\"%1\"").arg(exe);

    QString appData = qEnvironmentVariable("APPDATA");
    if (appData.isEmpty()) appData = QDir::homePath();
    const QString profileDefault = QDir::cleanPath(
        QDir(appData).filePath(QStringLiteral("MyDesk/config.json")));
    const QString currentConfig = QDir::cleanPath(QFileInfo(m_state.configPath).absoluteFilePath());
    if (currentConfig.compare(profileDefault, Qt::CaseInsensitive) != 0) {
        command += QStringLiteral(" --config \"%1\"")
                       .arg(QDir::toNativeSeparators(currentConfig));
    }
    return command;
}

bool MainWindow::readLaunchAtLoginEnabled() const
{
    if (m_launchAtLoginValueName.trimmed().isEmpty()) return false;
    QSettings settings(settingsRunKeyPath(), QSettings::NativeFormat);
    const QString value = settings.value(m_launchAtLoginValueName).toString().trimmed();
    if (value.isEmpty()) return false;

    const QString expected = launchAtLoginCommand();
    const int firstQuoteEnd = expected.indexOf(QLatin1Char('"'), 1);
    const QString expectedExe = expected.mid(1, firstQuoteEnd - 1);
    QString actualExe;
    if (value.startsWith(QLatin1Char('"'))) {
        const int end = value.indexOf(QLatin1Char('"'), 1);
        if (end > 1) actualExe = value.mid(1, end - 1);
    } else {
        actualExe = value.section(QLatin1Char(' '), 0, 0);
    }
    if (QDir::cleanPath(QDir::fromNativeSeparators(actualExe)).compare(
            QDir::cleanPath(QDir::fromNativeSeparators(expectedExe)), Qt::CaseInsensitive) != 0)
        return false;

    const QString expectedArgs = expected.mid(firstQuoteEnd + 1).trimmed();
    if (!expectedArgs.isEmpty() && !value.toLower().contains(expectedArgs.toLower()))
        return false;
    return true;
}

bool MainWindow::writeLaunchAtLoginEnabled(bool enabled, QString *error)
{
    if (m_launchAtLoginValueName.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("开机启动项名称无效。");
        return false;
    }
    QSettings settings(settingsRunKeyPath(), QSettings::NativeFormat);
    if (enabled) settings.setValue(m_launchAtLoginValueName, launchAtLoginCommand());
    else settings.remove(m_launchAtLoginValueName);
    settings.sync();
    if (settings.status() != QSettings::NoError || readLaunchAtLoginEnabled() != enabled) {
        if (error) *error = QStringLiteral("无法更新 Windows 启动项，请检查系统权限或安全软件设置。");
        return false;
    }
    return true;
}

void MainWindow::onLaunchAtLoginRequested(bool enabled)
{
    QString error;
    if (writeLaunchAtLoginEnabled(enabled, &error)) {
        m_settingsOverlay->launchAtLoginCheck()->setToolTip(QString());
        return;
    }

    m_settingsOverlay->setLaunchAtLoginChecked(readLaunchAtLoginEnabled());
    m_settingsOverlay->launchAtLoginCheck()->setToolTip(error);
    QMessageBox::warning(this, QStringLiteral("开机启动设置失败"), error);
}

void MainWindow::onGroupSubmitted(const QString &name, const QString &path)
{
    m_lastDir = QDir::cleanPath(path);
    const QString groupId = Backend::createGroup(m_state, name, path);
    saveState();

    clearSearchSilently();
    startGroupScan(groupId);
    refreshAll();
    m_listView->scrollToGroup(groupId);
    setupWatchers();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    handleDragEnter(event);
}

void MainWindow::dragMoveEvent(QDragMoveEvent *event)
{
    handleDragMove(event);
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent *event)
{
    QWidget::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    handleDrop(event);
}

void MainWindow::handleDragEnter(QDragEnterEvent *event)
{
    if (!anyOverlayOpen() && hasExistingDirectoryUrl(event->mimeData())) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        event->ignore();
    }
}

void MainWindow::handleDragMove(QDragMoveEvent *event)
{
    if (!anyOverlayOpen() && hasExistingDirectoryUrl(event->mimeData())) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    } else {
        event->ignore();
    }
}

void MainWindow::handleDrop(QDropEvent *event)
{
    if (anyOverlayOpen() || !event->mimeData() || !event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::CopyAction);
    event->accept();

    QSet<QString> existingNamesLower;
    QSet<QString> mappedPathsLower;
    for (const Group &group : m_state.groups) {
        existingNamesLower.insert(group.name.trimmed().toLower());
        mappedPathsLower.insert(Backend::normalizedId(group.path));
    }

    QStringList createdIds, createdNames;
    int skippedExisting = 0;
    int skippedOther = 0;
    QSet<QString> batchPaths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (!url.isLocalFile()) { ++skippedOther; continue; }
        const QFileInfo info(url.toLocalFile());
        if (!info.exists() || !info.isDir()) { ++skippedOther; continue; }
        const QString key = Backend::normalizedId(info.absoluteFilePath());
        if (batchPaths.contains(key)) continue;
        batchPaths.insert(key);
        if (mappedPathsLower.contains(key)) { ++skippedExisting; continue; }
        const QString name = uniqueGroupNameForDir(info.absoluteFilePath(), existingNamesLower);
        const QString groupId = Backend::createGroup(m_state, name, info.absoluteFilePath());
        existingNamesLower.insert(name.toLower());
        mappedPathsLower.insert(key);
        m_lastDir = QDir::cleanPath(info.absoluteFilePath());
        createdIds.append(groupId);
        createdNames.append(name);
    }

    if (!createdIds.isEmpty()) {
        saveState();
        clearSearchSilently();
        for (const QString &id : createdIds) startGroupScan(id);
        refreshAll();
        m_listView->scrollToGroup(createdIds.first());
        setupWatchers();
    }

    if (createdIds.size() == 1 && skippedExisting == 0 && skippedOther == 0) {
        showTransientStatus(QStringLiteral("已添加分组「%1」").arg(createdNames.first()));
    } else if (!createdIds.isEmpty()) {
        QString msg = QStringLiteral("已添加 %1 个分组").arg(createdIds.size());
        if (skippedExisting > 0) msg += QStringLiteral("，跳过 %1 个已有映射").arg(skippedExisting);
        if (skippedOther > 0) msg += QStringLiteral("，忽略 %1 个非目录项").arg(skippedOther);
        showTransientStatus(msg);
    } else if (skippedExisting > 0 && skippedOther == 0) {
        showTransientStatus(QStringLiteral("目录已有对应分组，未重复添加"));
    } else {
        showTransientStatus(QStringLiteral("请拖入已存在的文件夹"));
    }
}

void MainWindow::onGroupToggleRequested(const QString &groupId)
{
    for (Group &group : m_state.groups) {
        if (group.id == groupId) {
            group.expanded = !group.expanded;
            break;
        }
    }
    saveState();
    refreshAll();
}

void MainWindow::onGroupOpenRequested(const QString &groupId)
{
    for (const Group &group : m_state.groups) {
        if (group.id != groupId) continue;
        if (!group.exists) return;
        onFolderActivated(group.path, group.name);
        return;
    }
}

void MainWindow::onGroupDeleteRequested(const QString &groupId)
{
    if (anyOverlayOpen()) return;
    for (const Group &group : m_state.groups) {
        if (group.id != groupId) continue;
        m_pendingDeleteGroupId = groupId;
        m_confirm->open(QStringLiteral("删除分组？"),
                        QStringLiteral("将「%1」从工作台移出。映射目录和其中的文件不会被删除。").arg(group.name),
                        QStringLiteral("删除分组"));
        onOverlayOpened();
        return;
    }
}

void MainWindow::onGroupDeleteConfirmed()
{
    const QString groupId = m_pendingDeleteGroupId;
    m_pendingDeleteGroupId.clear();
    QString removedName;
    for (const Group &group : m_state.groups) {
        if (group.id == groupId) {
            removedName = group.name;
            break;
        }
    }
    if (removedName.isEmpty() || !Backend::removeGroup(m_state, groupId)) return;

    // Remaining groups already hold their latest items; do not rescan everything on GUI thread.
    m_scanGeneration.remove(groupId);
    m_rescanRequested.remove(groupId);
    m_initialScanIds.remove(groupId);
    saveState();
    refreshAll();
    setupWatchers();
}

void MainWindow::onAppActivated(const QString &appId)
{
    if (anyOverlayOpen()) {
        m_listView->stopLaunchingApp(appId);
        return;
    }
    AppEntry *app = Backend::findAppMutable(m_state, appId);
    if (!app) {
        m_listView->stopLaunchingApp(appId);
        return;
    }
    // Second line of defence against duplicate launches while a previous start is pending.
    if (m_pendingLaunches.contains(appId)) return;
    m_pendingLaunches.insert(appId);
    QString error;
    if (!Backend::launchEntry(*app, &error)) {
        m_pendingLaunches.remove(appId);
        m_listView->stopLaunchingApp(appId);
        showTransientStatus(error);
        return;
    }
    // Command accepted: release the mask after a short fixed delay without waiting for the app window.
    QTimer::singleShot(kLaunchMaskHoldMs, this, [this, appId]() {
        m_pendingLaunches.remove(appId);
        m_listView->stopLaunchingApp(appId);
    });
}

void MainWindow::onFolderActivated(const QString &path, const QString &name)
{
    Q_UNUSED(name);
    if (anyOverlayOpen()) return;
    QString error;
    if (!Backend::openFolder(path, &error)) showTransientStatus(error);
}

void MainWindow::onEmptyAction(const QString &action)
{
    if (action == QStringLiteral("clear-search")) {
        clearSearchSilently();
        refreshAll();
        m_searchBox->edit()->setFocus(Qt::ShortcutFocusReason);
    } else if (action == QStringLiteral("add-group")) {
        onAddGroupClicked();
    }
}

void MainWindow::onSearchChanged(const QString &text)
{
    if (anyOverlayOpen()) return;
    m_query = text.trimmed();
    m_searchBox->updateStateForText(!text.isEmpty());
    refreshAll();
}

// ---------------------------------------------------------------------------
// Geometry & painting
// ---------------------------------------------------------------------------

void MainWindow::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    const Theme::Colors &c = Theme::colors();
    QPainter p(this);
    p.fillRect(rect(), c.windowBg);
}

void MainWindow::prepareNativeWindow()
{
    HWND hwnd = reinterpret_cast<HWND>(winId());
    LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    style &= ~static_cast<LONG_PTR>(WS_POPUP);
    // WS_THICKFRAME is what makes DWM draw the native shadow for this window.
    style |= WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    SetWindowLongPtr(hwnd, GWL_STYLE, style);

    // Tool window: no taskbar button, only the system tray icon represents the app.
    LONG_PTR ex = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    ex &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    ex |= WS_EX_TOOLWINDOW;
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, ex);

    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    // A 1px DWM frame extension is what actually makes DWM paint its native shadow
    // for a client-area-filled window; without it the shadow is absent.
    MARGINS margins{1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
}

void MainWindow::applyNativeTargetRect()
{
    // QWindow geometry is in Qt logical global coordinates and Qt maps it to native
    // pixels using the target screen's scale factor (handles mixed-DPI monitors).
    resize(m_desiredWidth, m_desiredHeight);
    if (windowHandle()) windowHandle()->setPosition(m_targetPos);
    else move(m_targetPos);
    // Qt geometry syncs during early show may touch native window state; re-assert z-order.
    applyAlwaysOnTop(m_state.pinned);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    applyAlwaysOnTop(m_state.pinned);
    if (!m_nativeGeometryApplied) {
        m_nativeGeometryApplied = true;
        applyNativeTargetRect();
        // Qt may recalculate the frame on the first show; re-assert the exact target rect once.
        QTimer::singleShot(0, this, [this]() { applyNativeTargetRect(); });
    }
    if (m_dockState == DockState::Top && !m_dockAnimating) startDockTimer();
}

bool MainWindow::nativeEvent(const QByteArray &eventType, void *message, long *result)
{
    if (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") {
        MSG *msg = static_cast<MSG *>(message);
        // Another launch sent us the single-instance activation request. Handle it inside
        // the running process so dock state is restored and foreground activation is allowed.
        if (msg->message != 0
            && msg->message == RegisterWindowMessageW(L"MyDesk_ActivateExistingInstance_v1")) {
            if (m_dockState == DockState::Top && m_dockCollapsed) revealDockedWindow();
            HWND hwnd = reinterpret_cast<HWND>(msg->hwnd);
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            else ShowWindow(hwnd, SW_SHOW); // Also restore native visibility even if Qt cached visible=true.
            showWindowFromTray();
            HWND fg = GetForegroundWindow();
            const DWORD curTid = GetCurrentThreadId();
            DWORD fgTid = 0;
            if (fg) fgTid = GetWindowThreadProcessId(fg, nullptr);
            if (fgTid && fgTid != curTid) AttachThreadInput(curTid, fgTid, TRUE);
            BringWindowToTop(hwnd);
            SetForegroundWindow(hwnd);
            SetActiveWindow(hwnd);
            if (fgTid && fgTid != curTid) AttachThreadInput(curTid, fgTid, FALSE);
            *result = 0;
            return true;
        }
        if (msg->message == WM_NCCALCSIZE && msg->wParam) {
            // Client area covers the entire window; the native title bar disappears while
            // the WS_THICKFRAME style keeps DWM's native shadow.
            *result = 0;
            return true;
        }
        if (msg->message == WM_NCHITTEST) {
            // A top-docked window cannot be resized by native edges; drag the title bar
            // to undock it first. Otherwise let Windows run its native resize loop on the
            // invisible outer border while the rest of the client area stays Qt-managed.
            if (m_dockState == DockState::Top) {
                *result = HTCLIENT;
                return true;
            }
            *result = hitTestResize(reinterpret_cast<HWND>(winId()), msg->lParam, devicePixelRatioF());
            return true;
        }
        if (msg->message == WM_GETMINMAXINFO) {
            auto *mmi = reinterpret_cast<MINMAXINFO *>(msg->lParam);
            HWND hwnd = reinterpret_cast<HWND>(winId());
            // Keep maximized size aligned to the monitor work area (not full screen incl. taskbar).
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if (monitor && GetMonitorInfoW(monitor, &info)) {
                mmi->ptMaxPosition.x = info.rcWork.left;
                mmi->ptMaxPosition.y = info.rcWork.top;
                mmi->ptMaxSize.x = info.rcWork.right - info.rcWork.left;
                mmi->ptMaxSize.y = info.rcWork.bottom - info.rcWork.top;
                mmi->ptMaxTrackSize = mmi->ptMaxSize;
            }
            const qreal dpr = devicePixelRatioF();
            const int minTrackW = qRound(kMinWindowWidth * dpr);
            const int minTrackH = qRound(kMinWindowHeight * dpr);
            if (mmi->ptMinTrackSize.x < minTrackW) mmi->ptMinTrackSize.x = minTrackW;
            if (mmi->ptMinTrackSize.y < minTrackH) mmi->ptMinTrackSize.y = minTrackH;
            *result = 0;
            return true;
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}

void MainWindow::setCardSize(int width, int height)
{
    m_desiredWidth = qMax(kMinWindowWidth, width);
    m_desiredHeight = qMax(kMinWindowHeight, height);
    QScreen *screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1440, 900);
    m_targetPos = QPoint(avail.x() + (avail.width() - m_desiredWidth) / 2,
                         avail.y() + (avail.height() - m_desiredHeight) / 2);
    if (isVisible()) {
        applyNativeTargetRect();
    } else {
        resize(m_desiredWidth, m_desiredHeight);
    }
}

void MainWindow::moveEvent(QMoveEvent *event)
{
    QWidget::moveEvent(event);
    scheduleWindowStateSave();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int cw = width();
    const int ch = height();
    m_desiredWidth = cw;
    m_desiredHeight = ch;
    if (m_titleBar) m_titleBar->setGeometry(0, 0, cw, 40);
    // Match the list selection highlight's 5px inset on all four sides of the search box.
    if (m_searchBox) m_searchBox->setGeometry(5, 45, cw - 10, 34);
    const int listTop = 84; // titlebar 40 + gap 5 + search 34 + gap 5
    const int bottomH = 42;
    if (m_listView) m_listView->setGeometry(0, listTop, cw, qMax(0, ch - listTop - bottomH));
    if (m_bottomBar) m_bottomBar->setGeometry(0, ch - bottomH, cw, bottomH);
    if (m_overlay) {
        m_overlay->setGeometry(0, 0, cw, ch);
        if (m_overlay->isOpen()) m_overlay->relayout();
    }
    if (m_confirm) {
        m_confirm->setGeometry(0, 0, cw, ch);
        if (m_confirm->isOpen()) m_confirm->relayout();
    }
    if (m_settingsOverlay) {
        m_settingsOverlay->setGeometry(0, 0, cw, ch);
        if (m_settingsOverlay->isOpen()) m_settingsOverlay->relayout();
    }
    if (m_dockState == DockState::Top && m_dockAvail.isValid() && !m_dockAnimating) {
        const int maxX = qMax(m_dockAvail.left(), m_dockAvail.right() + 1 - cw);
        m_dockX = qBound(m_dockAvail.left(), m_dockX, maxX);
        const int y = m_dockCollapsed ? dockHiddenY() : m_dockAvail.top();
        setWindowTopLeft(QPoint(m_dockX, y));
    }
    scheduleWindowStateSave();
}

// ---------------------------------------------------------------------------
// Window dragging, edge snapping and top-edge auto-hide
// ---------------------------------------------------------------------------

void MainWindow::setupDockBehavior()
{
    connect(m_titleBar, &TitleBar::dragStarted, this, [this]() { beginWindowDrag(QCursor::pos()); });
    connect(m_titleBar, &TitleBar::dragMoved, this, [this]() { moveWindowDrag(QCursor::pos()); });
    connect(m_titleBar, &TitleBar::dragEnded, this, &MainWindow::endWindowDrag);

    m_dockTimer = new QTimer(this);
    m_dockTimer->setInterval(60);
    connect(m_dockTimer, &QTimer::timeout, this, [this]() { pollDock(QCursor::pos()); });

    m_dockAnim = new QVariantAnimation(this);
    connect(m_dockAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        if (m_dockState != DockState::Top) return;
        setWindowTopLeft(QPoint(m_dockX, value.toInt()));
    });
    connect(m_dockAnim, &QVariantAnimation::finished, this, [this]() {
        m_dockAnimating = false;
        if (m_dockState != DockState::Top) return;
        const int y = m_dockCollapsed ? dockHiddenY() : m_dockAvail.top();
        setWindowTopLeft(QPoint(m_dockX, y));
        startDockTimer();
    });
}

void MainWindow::startDockTimer()
{
    if (m_dockAutoPoll && m_dockTimer) m_dockTimer->start();
}

QPoint MainWindow::currentWindowTopLeft() const
{
    if (windowHandle()) return windowHandle()->position();
    return frameGeometry().topLeft();
}

void MainWindow::setWindowTopLeft(const QPoint &topLeft)
{
    if (windowHandle()) windowHandle()->setPosition(topLeft);
    else move(topLeft);
}

QPoint MainWindow::clampToWorkArea(const QPoint &desired, const QRect &avail) const
{
    const int maxX = qMax(avail.left(), avail.right() + 1 - width());
    const int maxY = qMax(avail.top(), avail.bottom() + 1 - height());
    return QPoint(qBound(avail.left(), desired.x(), maxX),
                  qBound(avail.top(), desired.y(), maxY));
}

void MainWindow::beginWindowDrag(const QPoint &globalCursor)
{
    if (m_draggingWindow) return;
    m_draggingWindow = true;
    m_dragMoved = false;
    m_dragStartCursor = globalCursor;
    if (m_dockTimer) m_dockTimer->stop();

    if (m_dockState == DockState::Top) {
        const bool wasAnimating = m_dockAnimating;
        if (m_dockAnim) m_dockAnim->stop();
        m_dockAnimating = false;
        if (m_dockCollapsed || wasAnimating) {
            // Pressing the collapsed trigger strip brings the window back to the top edge.
            m_dockCollapsed = false;
            if (m_titleBar) m_titleBar->setDockCollapsed(false);
            setWindowTopLeft(QPoint(m_dockX, m_dockAvail.top()));
        }
    }

    const QPoint topLeft = currentWindowTopLeft();
    m_dragGrabOffset = globalCursor - topLeft;
}

void MainWindow::moveWindowDrag(const QPoint &globalCursor)
{
    if (!m_draggingWindow) return;
    if (!m_dragMoved) {
        const QPoint delta = globalCursor - m_dragStartCursor;
        if (qAbs(delta.x()) + qAbs(delta.y()) < kDragThreshold) return;
        m_dragMoved = true;
        if (m_dockState == DockState::Top) {
            m_dockState = DockState::None;
            m_dockCollapsed = false;
            m_dockArmed = false;
            if (m_titleBar) m_titleBar->setDockCollapsed(false);
            applyAlwaysOnTop(m_state.pinned);
        }
    }

    QScreen *screen = QGuiApplication::screenAt(globalCursor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);

    const QPoint desired = globalCursor - m_dragGrabOffset;
    setWindowTopLeft(desired);

    m_dragLastPos = desired;
    m_dragDesiredTop = desired.y();
    m_dragScreenTop = screen ? screen->geometry().top() : avail.top();
    m_dragAvail = avail;
}

void MainWindow::endWindowDrag()
{
    if (!m_draggingWindow) return;
    m_draggingWindow = false;

    if (!m_dragMoved) {
        if (m_dockState == DockState::Top) startDockTimer();
        return;
    }

    QRect avail = m_dragAvail;
    if (!avail.isValid()) {
        QScreen *screen = QGuiApplication::screenAt(m_dragLastPos);
        if (!screen) screen = QGuiApplication::primaryScreen();
        avail = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
    }

    QPoint pos = m_dragLastPos;
    const int maxX = qMax(avail.left(), avail.right() + 1 - width());
    if (pos.x() <= avail.left() + kSnapDistance) pos.setX(avail.left());
    else if (pos.x() >= maxX - kSnapDistance) pos.setX(maxX);

    // Windows clamps the cursor to physical screen bounds, so pushing upward stops the
    // cursor at the monitor's top row (screenTop). Trigger top dock auto-hide only when the
    // cursor is pressed against that very top row and the window top is pushed out of view;
    // hovering near the edge inside the screen never docks.
    const int cursorY = m_dragDesiredTop + m_dragGrabOffset.y();
    if (cursorY <= m_dragScreenTop && m_dragDesiredTop < m_dragScreenTop) {
        m_dockState = DockState::Top;
        m_dockAvail = avail;
        m_dockX = qBound(avail.left(), pos.x(), maxX);
        m_dockCollapsed = false;
        m_dockArmed = false;
        m_dockAnimating = false;
        if (m_titleBar) m_titleBar->setDockCollapsed(false);
        applyAlwaysOnTop(m_state.pinned);
        setWindowTopLeft(QPoint(m_dockX, avail.top()));
        startDockCollapse();
        return;
    }

    const int maxY = qMax(avail.top(), avail.bottom() + 1 - height());
    if (pos.y() >= maxY - kSnapDistance) pos.setY(maxY);
    pos = clampToWorkArea(pos, avail);
    setWindowTopLeft(pos);
}

int MainWindow::dockHiddenY() const
{
    return m_dockAvail.top() - height() + kDockTriggerHeight;
}

void MainWindow::animateDockTo(int targetY, bool reveal)
{
    if (!m_dockAnim) return;
    if (m_dockTimer) m_dockTimer->stop();
    m_dockAnim->stop();

    const int startY = currentWindowTopLeft().y();
    if (startY == targetY) {
        m_dockAnimating = false;
        setWindowTopLeft(QPoint(m_dockX, targetY));
        startDockTimer();
        return;
    }

    m_dockAnimating = true;
    m_dockAnim->setDuration(reveal ? 180 : 150);
    m_dockAnim->setEasingCurve(reveal ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
    m_dockAnim->setStartValue(startY);
    m_dockAnim->setEndValue(targetY);
    m_dockAnim->start();
}

void MainWindow::startDockCollapse()
{
    m_dockCollapsed = true;
    m_dockArmed = false;
    if (m_titleBar) m_titleBar->setDockCollapsed(true);
    animateDockTo(dockHiddenY(), false);
}

void MainWindow::collapseDockedWindow()
{
    if (m_dockState != DockState::Top || m_dockCollapsed) return;
    startDockCollapse();
}

void MainWindow::revealDockedWindow()
{
    if (m_dockState != DockState::Top || !m_dockCollapsed) return;
    m_dockCollapsed = false;
    m_dockArmed = false;
    if (m_titleBar) m_titleBar->setDockCollapsed(false);
    animateDockTo(m_dockAvail.top(), true);
}

void MainWindow::pollDock(const QPoint &globalCursor)
{
    if (m_dockState != DockState::Top || m_dockAnimating || m_draggingWindow) return;
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget() || anyOverlayOpen()) return;

    if (m_dockCollapsed) {
        const QRect trigger(m_dockX, m_dockAvail.top(), width(), kDockTriggerHeight);
        if (!trigger.contains(globalCursor)) {
            m_dockArmed = true;
            return;
        }
        if (m_dockArmed) revealDockedWindow();
    } else if (!m_dockCollapsed) {
        const QRect winRect(m_dockX, m_dockAvail.top(), width(), height());
        if (!winRect.contains(globalCursor)) collapseDockedWindow();
    }
}

void MainWindow::resetDockState()
{
    if (m_dockTimer) m_dockTimer->stop();
    if (m_dockAnim) m_dockAnim->stop();
    m_dockAnimating = false;
    if (m_dockState != DockState::Top) return;
    const bool wasCollapsed = m_dockCollapsed;
    m_dockState = DockState::None;
    m_dockCollapsed = false;
    m_dockArmed = false;
    if (m_titleBar) m_titleBar->setDockCollapsed(false);
    if (wasCollapsed && m_dockAvail.isValid())
        setWindowTopLeft(QPoint(m_dockX, m_dockAvail.top()));
    applyAlwaysOnTop(m_state.pinned);
}

// ---------------------------------------------------------------------------
// Capture helpers
// ---------------------------------------------------------------------------

void MainWindow::devSetViewMode(ViewMode mode)
{
    m_state.viewMode = mode;
    for (Group &group : m_state.groups) group.viewMode = mode;
    refreshAll();
}

void MainWindow::devSetSearch(const QString &query)
{
    m_searchBox->edit()->setText(query);
}

void MainWindow::devSelectAppByName(const QString &name)
{
    for (const Group &group : m_state.groups) {
        for (const AppEntry &app : group.apps) {
            if (app.name == name) {
                m_listView->selectAppById(app.id);
                return;
            }
        }
    }
}

void MainWindow::devOpenAddGroup()
{
    onAddGroupClicked();
}

void MainWindow::devOpenSettings()
{
    onSettingsClicked();
}

void MainWindow::devWindowDragStart(const QPoint &globalCursor)
{
    beginWindowDrag(globalCursor);
}

void MainWindow::devWindowDragMove(const QPoint &globalCursor)
{
    moveWindowDrag(globalCursor);
}

void MainWindow::setLaunchAtLoginValueName(const QString &valueName)
{
    m_launchAtLoginValueName = valueName.trimmed();
}

void MainWindow::devWindowDragEnd()
{
    endWindowDrag();
}

void MainWindow::devDockPoll(const QPoint &globalCursor)
{
    pollDock(globalCursor);
}

void MainWindow::devSetDockPollingEnabled(bool enabled)
{
    m_dockAutoPoll = enabled;
    if (!m_dockTimer) return;
    if (enabled) {
        if (m_dockState == DockState::Top && !m_dockAnimating) m_dockTimer->start();
    } else {
        m_dockTimer->stop();
    }
}

QPoint MainWindow::devWindowTopLeft() const
{
    return currentWindowTopLeft();
}

bool MainWindow::devWindowDocked() const
{
    return m_dockState == DockState::Top;
}

bool MainWindow::devWindowDockCollapsed() const
{
    return m_dockState == DockState::Top && m_dockCollapsed;
}
