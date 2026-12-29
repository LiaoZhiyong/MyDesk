#include "mainwindow.h"

#include "addgroupoverlay.h"
#include "applistview.h"
#include "chrome.h"
#include "confirmoverlay.h"
#include "icondraw.h"
#include "settingsoverlay.h"
#include "theme.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCursor>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QSet>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QThread>
#include <QToolButton>
#include <QTimer>
#include <QVariantAnimation>

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>

namespace {
constexpr int kMinWindowWidth = 380;
constexpr int kWindowWidth = kMinWindowWidth;
constexpr int kMinWindowHeight = 480;
constexpr int kResizeBorder = 5;
constexpr int kSnapDistance = 16;
constexpr int kDockTriggerHeight = 4;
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
}

MainWindow::MainWindow(const QString &configPath, bool enableTray, QWidget *parent)
    : QWidget(parent)
    , m_enableTray(enableTray)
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

    Backend::loadConfig(m_state);
    Backend::scanAllGroups(m_state);

    QScreen *screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1440, 900);
    m_desiredWidth = kWindowWidth;
    m_desiredHeight = qBound(kMinWindowHeight, avail.height() - 48, 820);
    m_targetPos = QPoint(avail.x() + (avail.width() - m_desiredWidth) / 2,
                         avail.y() + (avail.height() - m_desiredHeight) / 2);
    resize(m_desiredWidth, m_desiredHeight);

    prepareNativeWindow();
    applyAppearance();

    refreshAll();
    setupTray();
    setupWatchers();
}

MainWindow::~MainWindow()
{
    for (QThread *thread : m_scanThreads) {
        if (!thread) continue;
        if (thread->isRunning()) thread->wait();
        delete thread;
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

    setObjectName(QStringLiteral("mainWindow"));
    m_listView->setObjectName(QStringLiteral("appListView"));
    m_searchBox->edit()->installEventFilter(this);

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
    if (!m_enableTray || !QSystemTrayIcon::isSystemTrayAvailable()) return;

    m_tray = new QSystemTrayIcon(makeBrandIcon(), this);
    m_tray->setToolTip(QStringLiteral("MyDesk · 桌面抽屉"));
    m_trayMenu = new QMenu(this);
    QAction *showAction = m_trayMenu->addAction(QStringLiteral("显示 MyDesk"));
    m_trayMenu->addSeparator();
    QAction *openConfigAction = m_trayMenu->addAction(QStringLiteral("打开配置目录"));
    m_trayMenu->addSeparator();
    QAction *quitAction = m_trayMenu->addAction(QStringLiteral("退出 MyDesk"));
    connect(showAction, &QAction::triggered, this, &MainWindow::showWindowFromTray);
    connect(openConfigAction, &QAction::triggered, this, [this]() {
        Backend::openConfigDirectory(m_state);
    });
    connect(quitAction, &QAction::triggered, this, [this]() {
        m_quitting = true;
        if (m_tray) m_tray->hide();
        qApp->quit();
    });
    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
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
            if (m_watchTimer) m_watchTimer->start();
        });
    }

    const QStringList old = m_watcher->directories();
    if (!old.isEmpty()) m_watcher->removePaths(old);
    for (const Group &group : m_state.groups) {
        if (group.path.isEmpty() || !QDir(group.path).exists()) continue;
        if (!m_watcher->directories().contains(group.path)) m_watcher->addPath(group.path);
    }
}

void MainWindow::onWatcherTriggered()
{
    Backend::scanAllGroups(m_state);
    refreshAll();
    setupWatchers();
}

bool MainWindow::anyOverlayOpen() const
{
    return (m_overlay && m_overlay->isOpen())
        || (m_confirm && m_confirm->isOpen())
        || (m_settingsOverlay && m_settingsOverlay->isOpen());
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

void MainWindow::saveState()
{
    Backend::saveConfig(m_state);
}

void MainWindow::refreshAll()
{
    m_titleBar->setPinned(m_state.pinned);
    m_listView->configure(m_query);
    updateChrome();
}

void MainWindow::updateChrome()
{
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

void MainWindow::startGroupScan(const QString &groupId)
{
    Group snapshot;
    bool found = false;
    for (const Group &group : m_state.groups) {
        if (group.id == groupId) {
            snapshot = group;
            found = true;
            break;
        }
    }
    if (!found) return;
    snapshot.exists = false;
    snapshot.scanning = true;
    snapshot.apps.clear();
    snapshot.dirs.clear();
    for (Group &group : m_state.groups) {
        if (group.id != groupId) continue;
        group.exists = false;
        group.scanning = true;
        group.apps.clear();
        group.dirs.clear();
        break;
    }

    QPointer<MainWindow> self(this);
    QThread *thread = QThread::create([self, groupId, snapshot]() mutable {
        Backend::scanGroup(snapshot);
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, groupId, snapshot]() {
            if (self) self->applyGroupScan(groupId, snapshot);
        }, Qt::QueuedConnection);
    });
    m_scanThreads.append(thread);
    connect(thread, &QThread::finished, this, [this, thread]() {
        m_scanThreads.removeAll(thread);
        thread->deleteLater();
    });
    thread->start();
}

void MainWindow::applyGroupScan(const QString &groupId, const Group &scanned)
{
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
    if (!updated) return;
    refreshAll();
    if (m_listView) m_listView->scrollToGroup(groupId);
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
    SetWindowPos(reinterpret_cast<HWND>(winId()),
                 topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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
    if (event->type() == QEvent::WindowStateChange && isMinimized())
        resetDockState();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_quitting && m_tray && m_tray->isVisible()) {
        event->ignore();
        hideToTray();
        return;
    }
    event->accept();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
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
}

void MainWindow::onSettingsClicked()
{
    if (anyOverlayOpen()) return;
    m_settingsOverlay->open(m_state.fontFamily, m_state.fontSize,
                            Backend::isLaunchAtLoginEnabled());
}

void MainWindow::onSettingsChanged(const QString &fontFamily, int fontSize)
{
    m_state.fontFamily = fontFamily.trimmed();
    m_state.fontSize = qBound(10, fontSize, 20);
    applyAppearance();
    saveState();
}

void MainWindow::onLaunchAtLoginRequested(bool enabled)
{
    QString error;
    if (Backend::setLaunchAtLoginEnabled(enabled, QString(), QStringLiteral("MyDesk"), &error)) {
        m_settingsOverlay->launchAtLoginCheck()->setToolTip(QString());
        return;
    }

    m_settingsOverlay->setLaunchAtLoginChecked(Backend::isLaunchAtLoginEnabled());
    m_settingsOverlay->launchAtLoginCheck()->setToolTip(error);
    QMessageBox::warning(this, QStringLiteral("开机启动设置失败"), error);
}

void MainWindow::onGroupSubmitted(const QString &name, const QString &path)
{
    m_lastDir = QFileInfo(path).absolutePath();
    const QString groupId = Backend::createGroup(m_state, name, path);
    saveState();

    clearSearchSilently();
    startGroupScan(groupId);
    refreshAll();
    m_listView->scrollToGroup(groupId);
    setupWatchers();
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

    Backend::scanAllGroups(m_state);
    saveState();
    refreshAll();
    setupWatchers();
}

void MainWindow::onAppActivated(const QString &appId)
{
    AppEntry *app = Backend::findAppMutable(m_state, appId);
    if (!app) return;
    Backend::launchEntry(*app);
}

void MainWindow::onFolderActivated(const QString &path, const QString &name)
{
    Q_UNUSED(name);
    Backend::openFolder(path);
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
    const qreal dpr = devicePixelRatioF();
    SetWindowPos(reinterpret_cast<HWND>(winId()), nullptr,
                 qRound(m_targetPos.x() * dpr), qRound(m_targetPos.y() * dpr),
                 qRound(m_desiredWidth * dpr), qRound(m_desiredHeight * dpr),
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_nativeGeometryApplied) {
        m_nativeGeometryApplied = true;
        applyNativeTargetRect();
        // Qt may recalculate the frame on the first show; re-assert the exact target rect once.
        QTimer::singleShot(0, this, [this]() { applyNativeTargetRect(); });
    }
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

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int cw = width();
    const int ch = height();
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
    RECT wr{};
    if (GetWindowRect(reinterpret_cast<HWND>(winId()), &wr)) {
        const qreal dpr = devicePixelRatioF();
        return QPoint(qRound(wr.left / dpr), qRound(wr.top / dpr));
    }
    return frameGeometry().topLeft();
}

void MainWindow::setWindowTopLeft(const QPoint &topLeft)
{
    const qreal dpr = devicePixelRatioF();
    SetWindowPos(reinterpret_cast<HWND>(winId()), nullptr,
                 qRound(topLeft.x() * dpr), qRound(topLeft.y() * dpr), 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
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

    if (m_dragDesiredTop <= avail.top() + kSnapDistance) {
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
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return;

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
