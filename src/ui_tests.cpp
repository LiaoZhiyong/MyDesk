#include "addgroupoverlay.h"
#include "applistview.h"
#include "appstate.h"
#include "chrome.h"
#include "confirmoverlay.h"
#include "mainwindow.h"
#include "settingsoverlay.h"
#include "theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFontMetrics>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTextStream>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QWindow>
#include <QtTest/QtTest>

#include <windows.h>
#include <windowsx.h>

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

QString sampleConfigPath()
{
    return QDir(QStringLiteral(MYDESK_SAMPLE_DIR)).filePath(QStringLiteral("config.json"));
}

bool waitForRowCount(AppListView *view, int expected, int timeoutMs = 6000)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (view->visibleRowCount() == expected) return true;
        QTest::qWait(30);
    }
    return view->visibleRowCount() == expected;
}

void doubleClickWidget(QWidget *widget, const QPoint &pos)
{
    // QTest::mouseDClick(QWidget*) emits only a bare MouseButtonDblClick without the
    // initial press/release pair that Windows sends for a real double click.
    QTest::mousePress(widget, Qt::LeftButton, Qt::NoModifier, pos);
    QTest::mouseRelease(widget, Qt::LeftButton, Qt::NoModifier, pos);
    const QPointF globalPos(widget->mapToGlobal(pos));
    QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(pos), globalPos,
                    Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    dbl.setTimestamp(static_cast<ulong>(++QTest::lastMouseTimestamp));
    QApplication::sendEvent(widget, &dbl);
    QMouseEvent rel(QEvent::MouseButtonRelease, QPointF(pos), globalPos,
                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    rel.setTimestamp(static_cast<ulong>(++QTest::lastMouseTimestamp));
    QApplication::sendEvent(widget, &rel);
}

void sendWidgetMouseMove(QWidget *view, const QPoint &pos)
{
    QMouseEvent move(QEvent::MouseMove, QPointF(pos), QPointF(view->mapToGlobal(pos)),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &move);
}

void clickHeaderButton(QWidget *view, const QPoint &pos)
{
    // Send synthetic moves directly: QTest::mouseMove moves the physical cursor and
    // its asynchronous OS events can race window activation under CTest.
    sendWidgetMouseMove(view, QPoint(20, 16));
    sendWidgetMouseMove(view, pos);
    QTest::qWait(10);
    QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, pos);
}

} // namespace

int main(int argc, char *argv[])
{
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    if (platform.isEmpty() || platform == "windows")
        qputenv("QT_QPA_PLATFORM", "windows:fontengine=freetype");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    // -----------------------------------------------------------------------
    // 1. AppListView: hit testing, double click, folder, header, grid, search
    // -----------------------------------------------------------------------
    {
        AppState state;
        state.configPath = sampleConfigPath();
        QString error;
        check(Backend::loadConfig(state, &error) == Backend::LoadResult::Loaded, QStringLiteral("view test: sample config loads"));
        Backend::scanAllGroups(state);

        AppListView view(&state);
        view.resize(420, 600);
        view.show();
        QTest::qWait(80);
        view.configure(QString());
        QCoreApplication::processEvents();

        check(view.visibleRowCount() == 32, QStringLiteral("view: list shows 32 visible rows"));

        int appCount = 0;
        QString lastAppId;
        int folderCount = 0;
        QString lastFolderName;
        int toggleCount = 0;
        QString lastToggleGroup;
        int openCount = 0;
        int deleteCount = 0;
        QString lastDeleteGroup;

        QObject::connect(&view, &AppListView::appActivated, [&](const QString &id) { ++appCount; lastAppId = id; });
        QObject::connect(&view, &AppListView::folderActivated, [&](const QString &, const QString &name) { ++folderCount; lastFolderName = name; });
        QObject::connect(&view, &AppListView::groupToggleRequested, [&](const QString &id) { ++toggleCount; lastToggleGroup = id; });
        QObject::connect(&view, &AppListView::groupOpenRequested, [&](const QString &id) { ++openCount; lastToggleGroup = id; });
        QObject::connect(&view, &AppListView::groupDeleteRequested, [&](const QString &id) { ++deleteCount; lastDeleteGroup = id; });
        QString viewToggleGroupId;
        QObject::connect(&view, &AppListView::groupViewToggleRequested, [&](const QString &id) { viewToggleGroupId = id; });

        // first row center with compact 42px rows: header 32 + body pad 3 + 21
        doubleClickWidget(&view, QPoint(120, 56));
        QTest::qWait(30);
        check(appCount == 1 && lastAppId.endsWith(QStringLiteral("Google Chrome.lnk"), Qt::CaseInsensitive), QStringLiteral("view: dblclick first row emits appActivated"));
        view.stopLaunchingApp(lastAppId); // standalone view has no MainWindow launch watcher

        // folder row is index 6 inside the first group
        doubleClickWidget(&view, QPoint(120, 32 + 3 + 6 * 42 + 21));
        QTest::qWait(30);
        check(folderCount == 1 && lastFolderName == QStringLiteral("会议与汇报"), QStringLiteral("view: dblclick folder row emits folderActivated"));

        // group header toggle
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(80, 16));
        QTest::qWait(30);
        check(toggleCount == 1 && lastToggleGroup == QStringLiteral("g-work"), QStringLiteral("view: click group header emits toggle"));

        // header buttons left-to-right: view toggle (center x=344), open folder (370), delete (396)
        clickHeaderButton(&view, QPoint(370, 16));
        QTest::qWait(30);
        check(openCount == 1 && lastToggleGroup == QStringLiteral("g-work"), QStringLiteral("view: click header folder icon emits open group"));

        // delete icon is rightmost; must not toggle the group
        clickHeaderButton(&view, QPoint(396, 16));
        QTest::qWait(30);
        check(deleteCount == 1 && lastDeleteGroup == QStringLiteral("g-work") && toggleCount == 1,
              QStringLiteral("view: click header delete icon emits delete without toggle"));

        // grid mode hit testing
        for (Group &g : state.groups) g.viewMode = ViewMode::Grid;
        view.configure(QString());
        QCoreApplication::processEvents();
        doubleClickWidget(&view, QPoint(55, 32 + 8 + 41));
        QTest::qWait(30);
        check(appCount == 2, QStringLiteral("view: grid dblclick launches app"));
        view.stopLaunchingApp(lastAppId);
        doubleClickWidget(&view, QPoint(256, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(folderCount == 2, QStringLiteral("view: grid dblclick opens folder"));

        // flow grid: wider window adds a 5th column (500 -> 5 x 94, col centers 54..438)
        view.resize(500, 600);
        QTest::qWait(60);
        QCoreApplication::processEvents();
        doubleClickWidget(&view, QPoint(438, 32 + 8 + 41));
        QTest::qWait(30);
        check(appCount == 3, QStringLiteral("flow grid: 500px width moves item 4 into first row, column 5"));
        view.stopLaunchingApp(lastAppId);
        doubleClickWidget(&view, QPoint(150, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(folderCount == 3 && lastFolderName == QStringLiteral("会议与汇报"),
              QStringLiteral("flow grid: 500px width reflows folder to row 2, column 2"));

        // flow grid: narrow window stays 4 columns using the full width (380 -> 4 x 90, col centers 52/144/236/328)
        view.resize(380, 600);
        QTest::qWait(60);
        QCoreApplication::processEvents();
        doubleClickWidget(&view, QPoint(52, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(appCount == 4, QStringLiteral("flow grid: 380px width reflows item 4 to row 2, column 1"));
        view.stopLaunchingApp(lastAppId);
        doubleClickWidget(&view, QPoint(236, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(folderCount == 4 && lastFolderName == QStringLiteral("会议与汇报"),
              QStringLiteral("flow grid: 380px width reflows folder to row 2, column 3"));

        view.resize(420, 600);
        for (Group &g : state.groups) g.viewMode = ViewMode::List;
        view.configure(QString());
        QTest::qWait(60);
        QCoreApplication::processEvents();

        // single-click launch mode: one click activates rows, double click does not re-fire
        state.singleClickLaunch = true;
        const int appsBeforeSingle = appCount;
        const int foldersBeforeSingle = folderCount;
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        QTest::qWait(30);
        check(appCount == appsBeforeSingle + 1, QStringLiteral("view: single click launches app when enabled"));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 32 + 3 + 6 * 42 + 21));
        QTest::qWait(30);
        check(folderCount == foldersBeforeSingle + 1, QStringLiteral("view: single click opens folder when enabled"));
        doubleClickWidget(&view, QPoint(120, 56));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        QTest::qWait(30);
        check(appCount == appsBeforeSingle + 1,
              QStringLiteral("view: launching mask blocks repeat click/double-click activations"));
        state.singleClickLaunch = false;

        // after clearing the mask, activation works again; launching hourglass mask paints and clears
        view.stopLaunchingApp(lastAppId);
        QTest::qWait(120);
        doubleClickWidget(&view, QPoint(120, 56));
        QTest::qWait(30);
        check(view.isAppLaunching(lastAppId), QStringLiteral("launch-mask: activating an app shows its hourglass mask"));
        const QImage maskedShot = view.grab().toImage();
        view.stopLaunchingApp(lastAppId);
        QTest::qWait(30);
        const QImage idleShot = view.grab().toImage();
        const QPoint iconCenter(28, 56);
        check(!view.isAppLaunching(lastAppId) &&
                  (maskedShot.pixelColor(iconCenter) != idleShot.pixelColor(iconCenter)),
              QStringLiteral("launch-mask: hourglass overlay paints on icon and clears when stopped"));

        // group header view-toggle button emits groupViewToggleRequested without collapsing
        viewToggleGroupId.clear();
        clickHeaderButton(&view, QPoint(view.width() - 76, 16));
        QTest::qWait(30);
        check(viewToggleGroupId == QStringLiteral("g-work") && toggleCount == 1,
              QStringLiteral("view: header view toggle button emits per-group request only"));

        // search
        view.configure(QStringLiteral("设计"));
        QCoreApplication::processEvents();
        check(view.visibleRowCount() == 6, QStringLiteral("view: search 设计 -> 6 rows"));
        view.grab(); // paint path must not crash

        // empty state: no groups
        AppState emptyState;
        for (Group &group : state.groups) {
            group.expanded = true;
            group.apps.clear();
            group.dirs.clear();
        }
        emptyState.groups.clear();
        AppListView emptyView(&emptyState);
        emptyView.resize(420, 600);
        emptyView.show();
        QTest::qWait(60);
        emptyView.configure(QString());
        QCoreApplication::processEvents();
        check(emptyView.visibleRowCount() == 0, QStringLiteral("empty view: no rows"));
        emptyView.grab(); // no-groups empty state paint path

        // manual drag-to-reorder group headers (collapsed headers every 32px)
        AppState dragState;
        dragState.configPath = sampleConfigPath();
        Backend::loadConfig(dragState);
        for (Group &g : dragState.groups) g.expanded = false;
        AppListView dragView(&dragState);
        dragView.resize(420, 300);
        dragView.show();
        QTest::qWait(40);
        dragView.configure(QString());
        QCoreApplication::processEvents();

        int reorderCount = 0;
        QStringList lastOrder;
        int dragToggleCount = 0;
        QObject::connect(&dragView, &AppListView::groupsReordered, [&](const QStringList &ids) {
            ++reorderCount;
            lastOrder = ids;
        });
        QObject::connect(&dragView, &AppListView::groupToggleRequested, [&](const QString &) {
            ++dragToggleCount;
        });
        auto sendDragMouse = [&](QEvent::Type type, const QPoint &pos) {
            const QPointF globalPos = dragView.mapToGlobal(pos);
            const Qt::MouseButtons buttons =
                (type == QEvent::MouseButtonPress || type == QEvent::MouseMove)
                    ? Qt::LeftButton : Qt::MouseButtons(Qt::NoButton);
            QMouseEvent ev(type, QPointF(pos), globalPos, Qt::LeftButton, buttons, Qt::NoModifier);
            QApplication::sendEvent(&dragView, &ev);
        };
        sendDragMouse(QEvent::MouseButtonPress, QPoint(80, 16));
        sendDragMouse(QEvent::MouseMove, QPoint(82, 28));
        QCoreApplication::processEvents();
        sendDragMouse(QEvent::MouseMove, QPoint(80, 64));
        dragView.grab(); // drag overlay paint path
        sendDragMouse(QEvent::MouseMove, QPoint(80, 76));
        sendDragMouse(QEvent::MouseButtonRelease, QPoint(80, 76));
        QCoreApplication::processEvents();
        check(reorderCount == 1 &&
                  lastOrder == (QStringList() << QStringLiteral("g-design") << QStringLiteral("g-work") <<
                                 QStringLiteral("g-dev") << QStringLiteral("g-comm") << QStringLiteral("g-media")),
              QStringLiteral("view: dragging first group header reorders groups"));
        check(dragToggleCount == 0, QStringLiteral("view: header drag does not toggle collapse"));

        QTest::mouseClick(&dragView, Qt::LeftButton, Qt::NoModifier, QPoint(80, 16));
        QCoreApplication::processEvents();
        check(dragToggleCount == 1 && reorderCount == 1,
              QStringLiteral("view: plain click without drag still toggles group"));
        dragView.hide();

        view.hide();
        emptyView.hide();
    }

    // -----------------------------------------------------------------------
    // 2. AddGroupOverlay: validation and normalized submit
    // -----------------------------------------------------------------------
    {
        QWidget host;
        host.resize(420, 820);
        AddGroupOverlay overlay(&host);
        overlay.setGeometry(host.rect());
        overlay.setExistingNames(QStringList() << QStringLiteral("工作常用"));
        host.show();
        overlay.open();
        QTest::qWait(60);

        auto *nameEdit = overlay.findChild<QLineEdit *>(QStringLiteral("overlayName"));
        auto *dirEdit = overlay.findChild<QLineEdit *>(QStringLiteral("dirEdit"));
        auto *submit = overlay.findChild<QPushButton *>(QStringLiteral("btnSubmit"));
        auto *pick = overlay.findChild<QPushButton *>(QStringLiteral("dirPick"));
        auto *cancel = overlay.findChild<QPushButton *>(QStringLiteral("btnCancel"));
        auto *err = overlay.findChild<QLabel *>(QStringLiteral("formError"));
        check(nameEdit && dirEdit && submit && pick && cancel && err, QStringLiteral("overlay: widgets exist"));
        check(overlay.isOpen(), QStringLiteral("overlay: open state"));

        // Clicking the dimmed background must keep the dialog open; only Cancel closes it.
        QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, QPoint(6, 6));
        QCoreApplication::processEvents();
        check(overlay.isOpen(), QStringLiteral("overlay: blank-area click keeps dialog open"));

        int submittedCount = 0;
        QString gotName, gotPath;
        QObject::connect(&overlay, &AddGroupOverlay::submitted, [&](const QString &name, const QString &path) {
            ++submittedCount;
            gotName = name;
            gotPath = path;
        });

        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(err->isVisible() && err->text().contains(QStringLiteral("分组名称")), QStringLiteral("overlay: empty name error"));

        nameEdit->setText(QStringLiteral("工作常用"));
        dirEdit->setText(QDir::tempPath());
        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(err->isVisible() && err->text().contains(QStringLiteral("同名")), QStringLiteral("overlay: duplicate name error"));

        nameEdit->setText(QStringLiteral("日常工具"));
        dirEdit->setText(QDir(QDir::tempPath()).filePath(QStringLiteral("mydesk-definitely-missing-dir")));
        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(err->isVisible() && err->text().contains(QStringLiteral("不存在")), QStringLiteral("overlay: missing directory error"));

        QTemporaryDir mapped;
        QTest::mouseClick(cancel, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(!overlay.isOpen(), QStringLiteral("overlay: cancel button closes dialog directly"));
        overlay.open();
        QCoreApplication::processEvents();
        nameEdit->setText(QStringLiteral("日常工具"));
        dirEdit->setText(mapped.path());
        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        QTest::qWait(20);
        check(submittedCount == 1 && gotName == QStringLiteral("日常工具"), QStringLiteral("overlay: valid submit emitted"));
        check(QDir::cleanPath(QDir::fromNativeSeparators(gotPath)) == QDir::cleanPath(mapped.path()),
              QStringLiteral("overlay: submitted directory normalized"));
        check(!overlay.isOpen(), QStringLiteral("overlay: closed after submit"));

        // empty group name defaults to directory name on submit
        overlay.setExistingNames(QStringList() << QStringLiteral("工作常用"));
        overlay.open();
        QCoreApplication::processEvents();
        const QString dirBase = QFileInfo(mapped.path()).fileName().left(16);
        dirEdit->setText(mapped.path());
        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        QTest::qWait(20);
        check(submittedCount == 2 && gotName == dirBase && !overlay.isOpen(),
              QStringLiteral("overlay: empty name defaults to directory name"));

        // explicit name still wins over directory name
        overlay.open();
        QCoreApplication::processEvents();
        nameEdit->setText(QStringLiteral("自定义名称"));
        dirEdit->setText(mapped.path());
        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        QTest::qWait(20);
        check(submittedCount == 3 && gotName == QStringLiteral("自定义名称"),
              QStringLiteral("overlay: explicit name is not overwritten by directory name"));

        // default-derived name still runs duplicate-name validation
        overlay.setExistingNames(QStringList() << dirBase);
        overlay.open();
        QCoreApplication::processEvents();
        dirEdit->setText(mapped.path());
        QTest::mouseClick(submit, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(overlay.isOpen() && err->isVisible() && err->text().contains(QStringLiteral("同名")) &&
                  submittedCount == 3,
              QStringLiteral("overlay: default directory name checks duplicates"));
        overlay.setExistingNames(QStringList() << QStringLiteral("工作常用"));
        host.hide();
    }

    // -----------------------------------------------------------------------
    // 2b. ConfirmOverlay: cancel vs confirm
    // -----------------------------------------------------------------------
    {
        QWidget host;
        host.resize(420, 820);
        ConfirmOverlay overlay(&host);
        overlay.setGeometry(host.rect());
        host.show();

        int confirmed = 0;
        QObject::connect(&overlay, &ConfirmOverlay::confirmed, [&]() { ++confirmed; });

        overlay.open(QStringLiteral("删除分组？"),
                     QStringLiteral("将「工作常用」从工作台移出。映射目录和其中的文件不会被删除。"),
                     QStringLiteral("删除分组"));
        QTest::qWait(60);
        auto *title = overlay.findChild<QLabel *>(QStringLiteral("confirmTitle"));
        auto *message = overlay.findChild<QLabel *>(QStringLiteral("confirmMessage"));
        auto *cancel = overlay.findChild<QPushButton *>(QStringLiteral("confirmCancel"));
        auto *del = overlay.findChild<QPushButton *>(QStringLiteral("confirmDelete"));
        check(title && message && cancel && del, QStringLiteral("confirm: widgets exist"));
        check(overlay.isOpen(), QStringLiteral("confirm: open state"));
        check(title->text() == QStringLiteral("删除分组？") && message->text().contains(QStringLiteral("工作常用")),
              QStringLiteral("confirm: title and message shown"));

        QTest::mouseClick(cancel, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(confirmed == 0 && !overlay.isOpen(), QStringLiteral("confirm: cancel closes without confirming"));

        overlay.open(QStringLiteral("删除分组？"), QStringLiteral("确认删除？"), QStringLiteral("删除分组"));
        QTest::qWait(30);
        QTest::mouseClick(del, Qt::LeftButton);
        QCoreApplication::processEvents();
        check(confirmed == 1 && !overlay.isOpen(), QStringLiteral("confirm: delete emits confirmed and closes"));
        host.hide();
    }

    // -----------------------------------------------------------------------
    // 3. MainWindow integration: search, view toggle, add group
    // -----------------------------------------------------------------------
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        check(QFile::copy(sampleConfigPath(), configPath), QStringLiteral("window: copy sample config"));

        MainWindow w(configPath, false);
        w.setCardSize(420, 820);
        w.show();
        QTest::qWait(150);

        auto *view = w.findChild<AppListView *>(QStringLiteral("appListView"));
        auto *search = w.findChild<QLineEdit *>(QStringLiteral("searchInput"));
        auto *addGroup = w.findChild<QToolButton *>(QStringLiteral("addGroupBtn"));
        auto *overlay = w.findChild<AddGroupOverlay *>(QStringLiteral("addGroupOverlay"));
        check(!w.findChild<QWidget *>(QStringLiteral("viewToggle")) && view && search && addGroup && overlay,
              QStringLiteral("window: children exist without global view toggle"));
        check(waitForRowCount(view, 32), QStringLiteral("window: async initial scan loads 32 rows"));

        // search and Escape
        search->setFocus(Qt::OtherFocusReason);
        search->setText(QStringLiteral("设计"));
        QTest::qWait(40);
        check(waitForRowCount(view, 6), QStringLiteral("window: search 设计 shows 6 rows"));
        QTest::keyClick(search, Qt::Key_Escape);
        QTest::qWait(40);
        check(search->text().isEmpty() && waitForRowCount(view, 32), QStringLiteral("window: Escape clears search"));

        // per-group view toggle on the first group header saves only that group's mode
        const QPoint viewBtnPos(view->width() - 76, 16);
        clickHeaderButton(view, viewBtnPos);
        QTest::qWait(50);
        {
            AppState saved;
            saved.configPath = configPath;
            check(Backend::loadConfig(saved) == Backend::LoadResult::Loaded,
                  QStringLiteral("window: config readable after view toggle"));
            check(saved.groups.size() >= 2 &&
                      saved.groups[0].id == QStringLiteral("g-work") &&
                      saved.groups[0].viewMode == ViewMode::Grid &&
                      saved.groups[1].viewMode == ViewMode::List,
                  QStringLiteral("window: header view toggle saves only first group as grid"));
            check(saved.groups[0].expanded,
                  QStringLiteral("window: header view toggle does not collapse group"));
        }
        clickHeaderButton(view, viewBtnPos);
        QTest::qWait(40);

        // group reorder signal reorders m_state.groups and persists order to config.json
        const QStringList movedOrder = {
            QStringLiteral("g-design"), QStringLiteral("g-work"), QStringLiteral("g-dev"),
            QStringLiteral("g-comm"), QStringLiteral("g-media")
        };
        check(QMetaObject::invokeMethod(view, "groupsReordered", Qt::DirectConnection,
                                        Q_ARG(QStringList, movedOrder)),
              QStringLiteral("window: groupsReordered signal invoked"));
        QTest::qWait(40);
        {
            AppState saved;
            saved.configPath = configPath;
            Backend::loadConfig(saved);
            QStringList ids;
            for (const Group &g : saved.groups) ids.append(g.id);
            check(ids == movedOrder, QStringLiteral("window: reordered group order persisted to config"));
        }

        // Add group through bottom bar icon button -> overlay -> submit
        QTest::mouseClick(addGroup, Qt::LeftButton);
        QTest::qWait(80);
        check(overlay->isOpen(), QStringLiteral("window: add-group button opens overlay"));

        QTemporaryDir mapped;
        auto *nameEdit = overlay->findChild<QLineEdit *>(QStringLiteral("overlayName"));
        auto *dirEdit = overlay->findChild<QLineEdit *>(QStringLiteral("dirEdit"));
        auto *submit = overlay->findChild<QPushButton *>(QStringLiteral("btnSubmit"));
        nameEdit->setText(QStringLiteral("验证分组"));
        dirEdit->setText(mapped.path());
        QTest::mouseClick(submit, Qt::LeftButton);
        QTest::qWait(120);
        check(!overlay->isOpen(), QStringLiteral("window: overlay closed after add"));
        {
            QFile f(configPath);
            check(f.open(QIODevice::ReadOnly), QStringLiteral("window: config readable after add"));
            const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            const QJsonArray groups = root.value(QStringLiteral("groups")).toArray();
            check(groups.size() == 6, QStringLiteral("window: config has 6 groups after add"));
            if (groups.size() == 6) {
                const QJsonObject last = groups.last().toObject();
                check(last.value(QStringLiteral("name")).toString() == QStringLiteral("验证分组"), QStringLiteral("window: new group name saved"));
                check(QDir::cleanPath(QDir::fromNativeSeparators(last.value(QStringLiteral("path")).toString())) == QDir::cleanPath(mapped.path()),
                      QStringLiteral("window: new group path saved"));
            }
            check(!root.contains(QStringLiteral("favorites")) && !root.contains(QStringLiteral("recent")),
                  QStringLiteral("window: favorites/recent removed from saved config"));;
        }
        check(view->visibleRowCount() == 32, QStringLiteral("window: empty new group adds no rows"));

        // A group whose folder contains shortcuts is scanned on a worker thread, then merged into the view.
        QTemporaryDir shortcutDir;
        const QString sourceLink = QDir(QStringLiteral(MYDESK_SAMPLE_DIR)).filePath(QStringLiteral("工作常用/Google Chrome.lnk"));
        check(QFile::copy(sourceLink, QDir(shortcutDir.path()).filePath(QStringLiteral("扫描测试快捷方式.lnk"))),
              QStringLiteral("window: copy shortcut for async scan"));
        QTest::mouseClick(addGroup, Qt::LeftButton);
        QTest::qWait(60);
        nameEdit->setText(QStringLiteral("扫描分组"));
        dirEdit->setText(shortcutDir.path());
        QTest::mouseClick(submit, Qt::LeftButton);
        int waited = 0;
        while (view->visibleRowCount() < 33 && waited < 4000) {
            QTest::qWait(30);
            waited += 30;
        }
        check(view->visibleRowCount() == 33, QStringLiteral("window: async group scan adds shortcut row"));

        w.hide();
    }

    // -----------------------------------------------------------------------
    // 3b. MainWindow: native edge resize hit-testing and built-in minimum size
    // -----------------------------------------------------------------------
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));

        MainWindow w(configPath, false);
        w.setCardSize(420, 820);
        w.show();
        QTest::qWait(150);

        const int minW = 380;
        const int minH = 480;
        check(w.minimumWidth() == minW && w.minimumHeight() == minH,
              QStringLiteral("resize: built-in minimum size is 380x480"));

        w.resize(100, 100);
        QTest::qWait(80);
        check(w.width() == minW && w.height() == minH,
              QStringLiteral("resize: Qt resize clamps to minimum size"));

        w.resize(420, 820);
        QTest::qWait(100);

        HWND hwnd = reinterpret_cast<HWND>(w.winId());
        MINMAXINFO mmi{};
        SendMessageW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&mmi));
        const qreal dpr = w.devicePixelRatioF();
        check(mmi.ptMinTrackSize.x >= qRound(minW * dpr) && mmi.ptMinTrackSize.y >= qRound(minH * dpr),
              QStringLiteral("resize: WM_GETMINMAXINFO enforces minimum track size"));

        RECT wr{};
        check(GetWindowRect(hwnd, &wr) != 0, QStringLiteral("resize: native window rect available"));
        const int border = qMax(1, qRound(5 * dpr));
        const int inset = qMax(1, border / 2);
        const int midX = wr.left + (wr.right - wr.left) / 2;
        const int midY = wr.top + (wr.bottom - wr.top) / 2;
        auto hitTest = [&](int x, int y) -> LRESULT {
            return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(x, y));
        };

        check(hitTest(wr.left + inset, midY) == HTLEFT, QStringLiteral("resize: left edge -> HTLEFT"));
        check(hitTest(wr.right - 1 - inset, midY) == HTRIGHT, QStringLiteral("resize: right edge -> HTRIGHT"));
        check(hitTest(midX, wr.top + inset) == HTTOP, QStringLiteral("resize: top edge -> HTTOP"));
        check(hitTest(midX, wr.bottom - 1 - inset) == HTBOTTOM, QStringLiteral("resize: bottom edge -> HTBOTTOM"));
        check(hitTest(wr.left + inset, wr.top + inset) == HTTOPLEFT, QStringLiteral("resize: top-left corner -> HTTOPLEFT"));
        check(hitTest(wr.right - 1 - inset, wr.top + inset) == HTTOPRIGHT, QStringLiteral("resize: top-right corner -> HTTOPRIGHT"));
        check(hitTest(wr.left + inset, wr.bottom - 1 - inset) == HTBOTTOMLEFT, QStringLiteral("resize: bottom-left corner -> HTBOTTOMLEFT"));
        check(hitTest(wr.right - 1 - inset, wr.bottom - 1 - inset) == HTBOTTOMRIGHT, QStringLiteral("resize: bottom-right corner -> HTBOTTOMRIGHT"));
        check(hitTest(midX, midY) == HTCLIENT, QStringLiteral("resize: interior stays HTCLIENT"));
        check(hitTest(wr.left + border + 2, midY) == HTCLIENT, QStringLiteral("resize: just inside left border stays HTCLIENT"));
        check(hitTest(midX, wr.top + border + 4) == HTCLIENT, QStringLiteral("resize: titlebar away from edge stays draggable via Qt"));

        w.hide();
    }

    // -----------------------------------------------------------------------
    // 3c. Settings: bottom bar button, font / font size and persistence
    // -----------------------------------------------------------------------
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        check(QFile::copy(sampleConfigPath(), configPath), QStringLiteral("settings: copy sample config"));
        const QString testRunValue = QStringLiteral("MyDeskUiTest_Settings_") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        QSettings runSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                              QSettings::NativeFormat);
        runSettings.remove(testRunValue);
        runSettings.sync();

        QString chosenFamily;
        {
            MainWindow w(configPath, false);
            w.setLaunchAtLoginValueName(testRunValue);
            w.setCardSize(420, 820);
            w.show();
            QTest::qWait(120);
            w.devSetDockPollingEnabled(false);

            auto *titleBar = w.findChild<TitleBar *>(QStringLiteral("titleBar"));
            auto *bottomSettingsBtn = w.findChild<QToolButton *>(QStringLiteral("settingsBtn"));
            auto *overlay = w.findChild<SettingsOverlay *>(QStringLiteral("settingsOverlay"));
            check(titleBar && !bottomSettingsBtn && overlay,
                  QStringLiteral("settings: settings button moved off bottom bar into title bar"));
            check(overlay && !overlay->isOpen(), QStringLiteral("settings: overlay starts closed"));

            // TitleBar buttons (0=settings, 1=pin, 2=close) are painted at fixed 28x28 rects.
            check(overlay->fontCombo()->count() == 1,
                  QStringLiteral("settings: system fonts are not enumerated before first open"));
            const qreal closeX = titleBar->width() - 36.0;
            const qreal settingsCenterX = (closeX - 29.0 - 36.0) + 14.0;
            QTest::mouseClick(titleBar, Qt::LeftButton, Qt::NoModifier,
                              QPoint(qRound(settingsCenterX), 20));
            QTest::qWait(60);
            check(overlay->isOpen(), QStringLiteral("settings: clicking title bar settings button opens overlay"));
            check(overlay->fontCombo()->count() > 1,
                  QStringLiteral("settings: opening settings populates installed font candidates"));

            check(overlay->fontCombo()->currentData().toString().isEmpty()
                      && overlay->fontSizeSpin()->value() == 12,
                  QStringLiteral("settings: default values are default font and 12px"));
            check(overlay->launchAtLoginCheck() && !overlay->launchAtLoginCheck()->isChecked(),
                  QStringLiteral("settings: launch-at-login checkbox starts unchecked for isolated Run key"));
            check(overlay->launchModeCombo() && overlay->launchModeCombo()->currentIndex() == 0,
                  QStringLiteral("settings: launch mode defaults to double click"));
            check(overlay->versionLabel() && overlay->versionLabel()->text().contains(QStringLiteral("1.0.3")),
                  QStringLiteral("settings: current version label shows 1.0.3"));
            check(overlay->autoCheckUpdateCheck() && overlay->autoCheckUpdateCheck()->isChecked()
                      && overlay->checkUpdateButton() && overlay->upgradeButton()
                      && !overlay->upgradeButton()->isVisible(),
                  QStringLiteral("settings: update controls default to auto-check and no upgrade yet"));
            overlay->setUpdateStatus(QStringLiteral("发现新版本 v9.9.9"), false, true);
            check(overlay->upgradeButton()->isVisible() && overlay->upgradeButton()->isEnabled(),
                  QStringLiteral("settings: upgrade button appears when update available"));
            overlay->setUpdateStatus(QStringLiteral("当前已是最新版本"), false, false);
            check(overlay->fontCombo()->y() == overlay->fontSizeSpin()->y()
                      && overlay->fontSizeSpin()->width() == 84,
                  QStringLiteral("settings: font family and compact font size share one row"));

            if (overlay->fontCombo()->count() > 1) {
                overlay->fontCombo()->setCurrentIndex(1);
                chosenFamily = overlay->fontCombo()->currentData().toString();
            }
            overlay->fontSizeSpin()->setValue(15);
            overlay->launchModeCombo()->setCurrentIndex(1);
            QTest::qWait(80);

            check(qAbs(w.windowOpacity() - 1.0) < 0.001 && !w.testAttribute(Qt::WA_TranslucentBackground),
                  QStringLiteral("settings: window remains opaque native window"));
            check(Theme::fontBaseSize() == 15 && Theme::font(12).pixelSize() == 15,
                  QStringLiteral("settings: font size applied live"));

            overlay->closeOverlay();
            check(!overlay->isOpen(), QStringLiteral("settings: closeOverlay closes overlay"));
            w.hide();
            QTest::qWait(50);
        }

        AppState saved;
        saved.configPath = configPath;
        check(Backend::loadConfig(saved) == Backend::LoadResult::Loaded
                  && saved.fontSize == 15
                  && saved.fontFamily == chosenFamily
                  && saved.singleClickLaunch,
              QStringLiteral("settings: fontFamily, fontSize and launchMode persisted to config"));

        {
            MainWindow w2(configPath, false);
            w2.setLaunchAtLoginValueName(testRunValue);
            w2.setCardSize(420, 820);
            w2.show();
            QTest::qWait(120);
            w2.devSetDockPollingEnabled(false);
            check(Theme::fontBaseSize() == 15 && qAbs(w2.windowOpacity() - 1.0) < 0.001,
                  QStringLiteral("settings: font size restored from config on startup, window opaque"));

            w2.devOpenSettings();
            QTest::qWait(40);
            auto *overlay = w2.findChild<SettingsOverlay *>(QStringLiteral("settingsOverlay"));
            check(overlay->launchModeCombo()->currentIndex() == 1,
                  QStringLiteral("settings: saved single-click mode restored on reopen"));
            auto *resetBtn = overlay->findChild<QPushButton *>(QStringLiteral("settingsReset"));
            QTest::mouseClick(resetBtn, Qt::LeftButton);
            QTest::qWait(60);
            check(overlay->fontSizeSpin()->value() == 12
                      && Theme::fontBaseSize() == 12 && Theme::fontFamily().isEmpty(),
                  QStringLiteral("settings: reset restores default font and 12px"));
            check(overlay->launchModeCombo()->currentIndex() == 0,
                  QStringLiteral("settings: reset restores double-click launch mode"));
            overlay->closeOverlay();
            w2.hide();
            QTest::qWait(50);
        }
        runSettings.remove(testRunValue);
        runSettings.sync();
        Theme::setFontPreferences(QString(), 12);
    }

    // SettingsOverlay startup toggle signals and reset default (without touching Run key).
    {
        SettingsOverlay probe;
        probe.resize(600, 600);
        bool lastRequested = true;
        int requestCount = 0;
        QObject::connect(&probe, &SettingsOverlay::launchAtLoginRequested, [&](bool enabled) {
            lastRequested = enabled;
            ++requestCount;
        });
        probe.open(QString(), 12, true);
        probe.launchAtLoginCheck()->setChecked(false);
        check(requestCount == 1 && !lastRequested,
              QStringLiteral("settings: unchecking launch-at-login emits request"));

        probe.setLaunchAtLoginChecked(true);
        check(probe.launchAtLoginCheck()->isChecked() && requestCount == 1,
              QStringLiteral("settings: programmatic rollback does not emit request"));
        auto *resetButton = probe.findChild<QPushButton *>(QStringLiteral("settingsReset"));
        QTest::mouseClick(resetButton, Qt::LeftButton);
        check(!probe.launchAtLoginCheck()->isChecked() && requestCount == 2 && !lastRequested,
              QStringLiteral("settings: restore defaults also disables launch at login"));
        probe.closeOverlay();
    }

    // -----------------------------------------------------------------------
    // 4. MainWindow integration: delete group with confirmation
    // -----------------------------------------------------------------------
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        check(QFile::copy(sampleConfigPath(), configPath), QStringLiteral("delete: copy sample config"));

        QString workDir;
        {
            QFile f(configPath);
            if (f.open(QIODevice::ReadOnly)) {
                const QJsonArray groups = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("groups")).toArray();
                for (const QJsonValue &value : groups) {
                    const QJsonObject obj = value.toObject();
                    if (obj.value(QStringLiteral("id")).toString() == QStringLiteral("g-work"))
                        workDir = obj.value(QStringLiteral("path")).toString();
                }
            }
        }
        check(!workDir.isEmpty() && QDir(workDir).exists(), QStringLiteral("delete: work group dir exists before delete"));

        MainWindow w(configPath, false);
        w.setCardSize(420, 820);
        w.show();
        QTest::qWait(150);

        auto *view = w.findChild<AppListView *>(QStringLiteral("appListView"));
        auto *confirm = w.findChild<ConfirmOverlay *>(QStringLiteral("confirmOverlay"));
        check(view && confirm, QStringLiteral("delete: children exist"));
        check(waitForRowCount(view, 32), QStringLiteral("delete: async initial scan loads 32 rows first"));

        // click delete icon (rightmost header button) on first group header opens confirm overlay
        clickHeaderButton(view, QPoint(396, 16));
        QTest::qWait(80);
        check(confirm->isOpen(), QStringLiteral("delete: header delete icon opens confirm overlay"));

        auto *cancel = confirm->findChild<QPushButton *>(QStringLiteral("confirmCancel"));
        check(cancel != nullptr, QStringLiteral("delete: cancel button exists"));
        QTest::mouseClick(cancel, Qt::LeftButton);
        QTest::qWait(50);
        check(!confirm->isOpen() && view->visibleRowCount() == 32, QStringLiteral("delete: cancel keeps group"));

        clickHeaderButton(view, QPoint(396, 16));
        QTest::qWait(80);
        check(confirm->isOpen(), QStringLiteral("delete: confirm overlay reopens"));
        auto *del = confirm->findChild<QPushButton *>(QStringLiteral("confirmDelete"));
        check(del != nullptr, QStringLiteral("delete: confirm button exists"));
        QTest::mouseClick(del, Qt::LeftButton);
        QTest::qWait(150);
        check(!confirm->isOpen(), QStringLiteral("delete: overlay closed after confirm"));
        check(waitForRowCount(view, 25), QStringLiteral("delete: group rows removed from view"));
        check(QDir(workDir).exists(), QStringLiteral("delete: mapped directory untouched"));

        {
            QFile f(configPath);
            check(f.open(QIODevice::ReadOnly), QStringLiteral("delete: config readable after delete"));
            const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            const QJsonArray groups = root.value(QStringLiteral("groups")).toArray();
            check(groups.size() == 4, QStringLiteral("delete: config has 4 groups after delete"));
            bool workStillThere = false;
            for (const QJsonValue &value : groups) {
                if (value.toObject().value(QStringLiteral("id")).toString() == QStringLiteral("g-work"))
                    workStillThere = true;
            }
            check(!workStillThere, QStringLiteral("delete: removed group not persisted"));
        }
        w.hide();
    }

    // -----------------------------------------------------------------------
    // 4b. MainWindow: free dragging, release rebound, edge snapping and top-edge auto-hide
    // -----------------------------------------------------------------------
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        check(QFile::copy(sampleConfigPath(), configPath), QStringLiteral("dock: copy sample config"));

        QScreen *screen = QGuiApplication::primaryScreen();
        const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1440, 900);
        const int cardH = qMin(600, qMax(480, avail.height() - 120));

        MainWindow w(configPath, false);
        w.setCardSize(420, cardH);
        w.show();
        QTest::qWait(150);
        w.devSetDockPollingEnabled(false);

        const QPoint grabOffset(150, 20);
        const QPoint start = w.devWindowTopLeft();
        check(avail.contains(QRect(start, w.size())), QStringLiteral("dock: window starts inside work area"));

        // Drag far past the bottom-right corner: the window may leave the screen while
        // dragging and snaps back flush to the bottom-right edges when released.
        w.devWindowDragStart(start + grabOffset);
        w.devWindowDragMove(avail.bottomRight() + QPoint(10, 10));
        const QRect during(w.devWindowTopLeft(), w.size());
        check(!avail.contains(during), QStringLiteral("dock: dragging allows window outside work area"));
        w.devWindowDragEnd();
        QTest::qWait(30);
        const QPoint farPos = w.devWindowTopLeft();
        check(farPos.x() == avail.left() + qMax(0, avail.width() - w.width()) &&
                  farPos.y() == avail.top() + qMax(0, avail.height() - w.height()),
              QStringLiteral("dock: release at bottom-right snaps flush to screen edge"));
        check(!w.devWindowDocked(), QStringLiteral("dock: side/bottom snap stays floating"));

        // Drag near the left edge with a vertical position away from top/bottom: snaps flush left.
        const int midY = avail.top() + (avail.height() - w.height()) / 2;
        w.devWindowDragStart(farPos + grabOffset);
        w.devWindowDragMove(QPoint(avail.left() + 4 + grabOffset.x(), midY + grabOffset.y()));
        w.devWindowDragEnd();
        QTest::qWait(30);
        QPoint leftPos = w.devWindowTopLeft();
        check(leftPos.x() == avail.left() && !w.devWindowDocked(),
              QStringLiteral("dock: release near left edge snaps flush left"));
        check(leftPos.y() != avail.top(), QStringLiteral("dock: left snap does not trigger top docking"));

        // Merely approaching / touching the top edge while cursor stays inside must NOT dock.
        w.devWindowDragStart(leftPos + grabOffset);
        w.devWindowDragMove(QPoint(leftPos.x() + grabOffset.x(), avail.top() + 2));
        w.devWindowDragEnd();
        QTest::qWait(60);
        check(!w.devWindowDocked() && w.devWindowTopLeft().y() == avail.top(),
              QStringLiteral("dock: dragging inside near top edge snaps flush without auto-hide"));

        // Pressing cursor against the physical top row (the max upward position Windows
        // allows) docks and collapses to the trigger strip.
        const QPoint flushPos = w.devWindowTopLeft();
        w.devWindowDragStart(flushPos + grabOffset);
        w.devWindowDragMove(QPoint(flushPos.x() + grabOffset.x(), avail.top()));
        w.devWindowDragEnd();
        QTest::qWait(320);
        check(w.devWindowDocked(), QStringLiteral("dock: pushing cursor to physical top edge docks top"));
        check(w.devWindowDockCollapsed(), QStringLiteral("dock: top-docked window starts collapsed"));
        const QPoint hiddenPos = w.devWindowTopLeft();
        check(hiddenPos.x() == avail.left() && hiddenPos.y() + w.height() == avail.top() + 2,
              QStringLiteral("dock: collapsed window leaves 2px trigger strip at top edge"));

        // Hovering the trigger strip before the pointer has left it must not re-reveal.
        const QPoint triggerPoint(avail.left() + w.width() / 2, avail.top() + 1);
        w.devDockPoll(triggerPoint);
        QTest::qWait(40);
        check(w.devWindowDockCollapsed(), QStringLiteral("dock: trigger stays collapsed until pointer re-enters"));

        // Leaving the strip arms the trigger; entering it slides the window down.
        const QPoint belowTrim(avail.left() + w.width() / 2, avail.top() + w.height() / 2);
        w.devDockPoll(belowTrim);
        QTest::qWait(30);
        check(w.devWindowDockCollapsed(), QStringLiteral("dock: moving away from hidden window keeps it collapsed"));
        w.devDockPoll(triggerPoint);
        QTest::qWait(320);
        check(!w.devWindowDockCollapsed(), QStringLiteral("dock: hovering trigger slides window down"));
        check(w.devWindowTopLeft().y() == avail.top(), QStringLiteral("dock: revealed window rests at top edge"));

        // Moving the pointer outside the revealed window slides it back up.
        w.devDockPoll(QPoint(avail.left() - 40, avail.top() + w.height() / 2));
        QTest::qWait(260);
        check(w.devWindowDockCollapsed(), QStringLiteral("dock: leaving revealed window collapses it"));
        check(w.devWindowTopLeft().y() + w.height() == avail.top() + 2,
              QStringLiteral("dock: re-collapsed window returns to trigger strip"));

        // After collapsing, the pointer must leave the strip again before hover can reveal.
        w.devDockPoll(QPoint(avail.left() - 40, avail.top() + w.height() / 2));
        QTest::qWait(30);
        w.devDockPoll(triggerPoint);
        QTest::qWait(320);
        check(!w.devWindowDockCollapsed() && w.devWindowTopLeft().y() == avail.top(),
              QStringLiteral("dock: hover trigger reveals again after re-arming"));

        // Custom overlay is non-native-modal: dock polling must not collapse it behind scrim.
        w.devOpenSettings();
        QTest::qWait(40);
        w.devDockPoll(QPoint(avail.left() + w.width() / 2, avail.top() + w.height() + 40));
        check(!w.devWindowDockCollapsed(), QStringLiteral("dock: open overlay keeps revealed window from collapsing"));
        if (auto *settingsOverlay = w.findChild<SettingsOverlay *>(QStringLiteral("settingsOverlay")))
            settingsOverlay->closeOverlay();
        w.hide();
    }

    // -----------------------------------------------------------------------
    // 5. Review regressions: config protection, pin, maximize, gestures, overlays, watchers
    // -----------------------------------------------------------------------
    auto writeConfigJson = [](const QString &path, const QJsonObject &obj) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
               f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) > 0;
    };

    // 5a. Corrupted config is backed up and never silently lost.
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        const QByteArray broken = "{\"groups\":[{\"id\":\"g1\",\"name\":\"KeepMe\"";
        {
            QFile f(configPath);
            check(f.open(QIODevice::WriteOnly), QStringLiteral("config-error: create broken config"));
            f.write(broken);
        }
        MainWindow w(configPath, false);
        w.show();
        QTest::qWait(60);
        auto *statusLabel = w.findChild<QLabel *>(QStringLiteral("statusText"));
        const QStringList backups = QDir(tmp.path()).entryList(
            QStringList() << QStringLiteral("config.json.corrupt-*.bak"), QDir::Files);
        check(statusLabel && statusLabel->text().contains(QStringLiteral("配置损坏")) && backups.size() == 1,
              QStringLiteral("config-error: backup file and status warning are shown"));
        if (backups.size() == 1) {
            QFile bf(QDir(tmp.path()).filePath(backups.first()));
            bf.open(QIODevice::ReadOnly);
            check(bf.readAll() == broken, QStringLiteral("config-error: backup preserves exact original bytes"));
        }
        // An explicit user action can continue; the corrupt state survives in the backup.
        if (auto *tb = w.findChild<TitleBar *>(QStringLiteral("titleBar"))) {
            const int pinCenterX = tb->width() - 8 - 28 - 29 + 14;
            QTest::mouseClick(tb, Qt::LeftButton, Qt::NoModifier, QPoint(pinCenterX, 20));
        }
        QFile saved(configPath);
        saved.open(QIODevice::ReadOnly);
        check(QJsonDocument::fromJson(saved.readAll()).isObject(),
              QStringLiteral("config-error: subsequent save produces valid JSON"));
        w.hide();
    }

    // 5b. Persisted pinned state is applied natively; maximized client stays inside work area.
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        QJsonObject root;
        root.insert(QStringLiteral("pinned"), true);
        root.insert(QStringLiteral("groups"), QJsonArray());
        check(writeConfigJson(configPath, root), QStringLiteral("native-state: write pinned config"));
        MainWindow w(configPath, false);
        w.show();
        QTest::qWait(100);
        HWND hwnd = reinterpret_cast<HWND>(w.winId());
        const LONG_PTR pinnedEx = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
        check((pinnedEx & WS_EX_TOPMOST) != 0,
              QStringLiteral("native-state: pinned=true applies WS_EX_TOPMOST on startup (exStyle=0x%1 visible=%2)")
                  .arg(pinnedEx, 0, 16).arg(w.isVisible()));

        ShowWindow(hwnd, SW_MAXIMIZE);
        QTest::qWait(120);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        RECT client{};
        POINT origin{0, 0};
        GetClientRect(hwnd, &client);
        ClientToScreen(hwnd, &origin);
        check(origin.x >= mi.rcWork.left - 1 && origin.y >= mi.rcWork.top - 1 &&
                  origin.x + (client.right - client.left) <= mi.rcWork.right + 1 &&
                  origin.y + (client.bottom - client.top) <= mi.rcWork.bottom + 1,
              QStringLiteral("maximize: client rect stays inside monitor work area"));
        ShowWindow(hwnd, SW_RESTORE);
        QTest::qWait(40);
        w.hide();
    }

    // 5c. Scrollbar / stale double-click cannot activate rows; overlay card/keyboard semantics.
    {
        AppState state;
        Group g;
        g.id = QStringLiteral("g1");
        g.name = QStringLiteral("G");
        g.path = QDir::tempPath();
        g.exists = true;
        g.expanded = true;
        g.viewMode = ViewMode::List;
        for (int i = 0; i < 30; ++i) {
            AppEntry a;
            a.id = QStringLiteral("app%1").arg(i);
            a.name = a.id;
            a.filePath = QDir::tempPath() + QStringLiteral("/app%1.exe").arg(i);
            g.apps.append(a);
        }
        state.groups.append(g);
        AppListView view(&state);
        view.resize(420, 300);
        view.show();
        QTest::qWait(40);
        int activated = 0;
        QObject::connect(&view, &AppListView::appActivated, [&](const QString &){ ++activated; });

        const int overlapX = view.width() - 7; // inside thumbHitRect and row.rect overlap
        QTest::mouseMove(&view, QPoint(overlapX, 45));
        QTest::qWait(20);
        doubleClickWidget(&view, QPoint(overlapX, 45));
        check(activated == 0, QStringLiteral("dblclick-guard: scrollbar overlap does not launch row"));

        doubleClickWidget(&view, QPoint(120, 56));
        check(activated == 1, QStringLiteral("dblclick-guard: normal row double click still launches"));

        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        const QString firstRowKey = view.selectedKey();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 98)); // 35 + 42 + 21
        check(view.selectedKey() != firstRowKey && !firstRowKey.isEmpty(),
              QStringLiteral("compact-list: default row pitch is 42px (row 2 center at y=98)"));

        view.clearDoubleClickState();
        QMouseEvent orphanDbl(QEvent::MouseButtonDblClick, QPointF(120, 56), view.mapToGlobal(QPoint(120, 56)),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &orphanDbl);
        check(activated == 1, QStringLiteral("dblclick-guard: DblClick without preceding row press is ignored"));

        view.stopLaunchingApp(QStringLiteral("app0"));
        view.clearDoubleClickState();
        QTest::qWait(240);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        QTest::qWait(60);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        check(activated == 2, QStringLiteral("dblclick-interval: two clicks within 200ms launch"));

        view.stopLaunchingApp(QStringLiteral("app0"));
        view.clearDoubleClickState();
        QTest::qWait(260);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        QTest::qWait(300);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        check(activated == 2, QStringLiteral("dblclick-interval: second click after 200ms does not launch"));
        view.hide();

        QWidget host;
        host.resize(420, 700);
        host.show();
        ConfirmOverlay confirm(&host);
        confirm.setGeometry(host.rect());
        confirm.open(QStringLiteral("标题"), QStringLiteral("说明"), QStringLiteral("删除"));
        QTest::qWait(30);
        auto *title = confirm.findChild<QLabel *>(QStringLiteral("confirmTitle"));
        QTest::mouseClick(title, Qt::LeftButton);
        check(confirm.isOpen(), QStringLiteral("confirm-card: clicking title inside card does not close"));
        QTest::mouseClick(&confirm, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        check(!confirm.isOpen(), QStringLiteral("confirm-card: clicking scrim outside card closes"));
        host.hide();

        SettingsOverlay settings;
        settings.show();
        settings.open(QString(), 12, false);
        QTest::qWait(40);
        auto *cb = settings.launchAtLoginCheck();
        cb->setFocus();
        QTest::keyClick(cb, Qt::Key_Return);
        check(settings.isOpen() && cb->isChecked(),
              QStringLiteral("settings-keyboard: Enter on focused launch-at-login checkbox toggles without closing"));
        settings.closeOverlay();
    }

    // 5d. Grid vertical keyboard navigation and invisible header buttons.
    {
        AppState state;
        state.viewMode = ViewMode::Grid;
        Group g;
        g.id = QStringLiteral("g-grid");
        g.name = QStringLiteral("Grid");
        g.path = QDir::tempPath();
        g.exists = true;
        g.expanded = true;
        g.viewMode = ViewMode::Grid;
        for (int i = 0; i < 12; ++i) {
            AppEntry a;
            a.id = QStringLiteral("app%1").arg(i);
            a.name = a.id;
            a.filePath = QDir::tempPath() + QStringLiteral("/grid%1.exe").arg(i);
            g.apps.append(a);
        }
        state.groups.append(g);
        AppListView grid(&state);
        grid.resize(380, 500);
        grid.show();
        grid.selectAppById(QStringLiteral("app0"));
        const QString app0Key = grid.selectedKey();
        QTest::keyClick(&grid, Qt::Key_Down);
        const QString afterDown = grid.selectedKey();
        grid.selectAppById(QStringLiteral("app4"));
        const QString app4Key = grid.selectedKey();
        check(afterDown == app4Key, QStringLiteral("grid-keyboard: Down from item 0 moves to item 4 (4 columns)"));
        QTest::keyClick(&grid, Qt::Key_Up);
        check(grid.selectedKey() == app0Key, QStringLiteral("grid-keyboard: Up from item 4 returns to item 0"));
        grid.hide();

        state.viewMode = ViewMode::List;
        state.groups[0].viewMode = ViewMode::List;
        AppListView list(&state);
        list.resize(380, 300);
        list.show();
        QTest::qWait(20);
        int viewToggles = 0;
        int headerToggles = 0;
        QObject::connect(&list, &AppListView::groupViewToggleRequested, [&](const QString &){ ++viewToggles; });
        QObject::connect(&list, &AppListView::groupToggleRequested, [&](const QString &){ ++headerToggles; });
        // x=304 is view-button center for width 380; explicitly ensure un-hovered state.
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&list, &leave);
        QTest::mouseClick(&list, Qt::LeftButton, Qt::NoModifier, QPoint(304, 16));
        check(viewToggles == 0 && headerToggles == 1,
              QStringLiteral("header-hidden: invisible view button is not triggered, header toggles instead"));
        clickHeaderButton(&list, QPoint(304, 16));
        check(viewToggles == 1, QStringLiteral("header-hover: view button works once header is hovered"));
        list.hide();
    }

    // 5d2. Large font size expands list row geometry instead of clipping/overlapping labels.
    {
        Theme::setFontPreferences(QString(), 20);
        AppState state;
        Group g;
        g.id = QStringLiteral("g-font");
        g.name = QStringLiteral("Font");
        g.path = QDir::tempPath();
        g.exists = true;
        g.expanded = true;
        g.viewMode = ViewMode::List;
        for (int i = 0; i < 3; ++i) {
            AppEntry a;
            a.id = QStringLiteral("font-app%1").arg(i);
            a.name = QStringLiteral("应用名称 %1").arg(i);
            a.filePath = QDir::tempPath() + QStringLiteral("/font%1.exe").arg(i);
            g.apps.append(a);
        }
        state.groups.append(g);
        AppListView list(&state);
        list.resize(380, 400);
        list.show();
        QTest::qWait(20);
        list.selectAppById(QStringLiteral("font-app0"));
        list.selectAppById(QStringLiteral("font-app1"));
        const QString secondKeyBefore = list.selectedKey();
        list.selectAppById(QStringLiteral("font-app0"));
        const QFontMetrics fm(Theme::font(12, QFont::Normal));
        const qreal nameH = qMax<qreal>(20.0, fm.height() + 4.0);
        const qreal metaOffset = 4.0 + nameH + 1.0;
        const qreal rowH = metaOffset + qMax<qreal>(17.0, fm.height() + 2.0) + 4.0;
        const int secondCenterY = qRound(35.0 + rowH + rowH / 2.0);
        QTest::mouseClick(&list, Qt::LeftButton, Qt::NoModifier, QPoint(120, secondCenterY));
        check(list.selectedKey() == secondKeyBefore && rowH > 46.0,
              QStringLiteral("large-font: expanded second row is hit-tested at its new geometry"));
        list.grab();
        list.hide();
        Theme::setFontPreferences(QString(), 12);
    }

    // 5d3. Group body uses a soft vertical gradient rather than a flat white fill.
    {
        Theme::setFontPreferences(QString(), 12);
        AppState state;
        Group g;
        g.id = QStringLiteral("g-grad");
        g.name = QStringLiteral("Gradient");
        g.path = QDir::tempPath();
        g.exists = true;
        g.expanded = true;
        g.viewMode = ViewMode::List;
        for (int i = 0; i < 4; ++i) {
            AppEntry a;
            a.id = QStringLiteral("grad-app%1").arg(i);
            a.name = a.id;
            a.filePath = QDir::tempPath() + QStringLiteral("/grad%1.exe").arg(i);
            g.apps.append(a);
        }
        state.groups.append(g);
        AppListView view(&state);
        view.resize(380, 400);
        view.show();
        QTest::qWait(40);
        view.grab();
        const QPixmap pm = view.grab();
        const QImage img = pm.toImage();
        const qreal dpr = pm.devicePixelRatio();
        auto pixelAt = [&](qreal x, qreal y) {
            return QColor(img.pixel(qRound(x * dpr), qRound(y * dpr)));
        };
        // x=2 is outside the 5px-inset row highlight and right scrollbar, inside the body.
        const QColor topColor = pixelAt(2.0, 38.0);
        // Body bottom = header 32 + top pad 3 + 4*42 + bottom pad 4 = 207.
        const QColor bottomColor = pixelAt(2.0, 200.0);
        check(topColor == bottomColor && topColor == Theme::colors().windowBg &&
                  topColor.red() >= 248,
              QStringLiteral("group-body-bg: body uses uniform near-white background without gradient"));
        check(pixelAt(2.0, 16.0) == Theme::colors().groupBg,
              QStringLiteral("group-body-bg: group header keeps its solid header background"));
        view.hide();
    }

    // 5d4. Icons render with a cached silhouette drop shadow beneath them.
    {
        Theme::setFontPreferences(QString(), 12);
        AppState state;
        Group g;
        g.id = QStringLiteral("g-shadow");
        g.name = QStringLiteral("Shadow");
        g.path = QDir::tempPath();
        g.exists = true;
        g.expanded = true;
        g.viewMode = ViewMode::List;
        AppEntry a;
        a.id = QStringLiteral("shadow-app");
        a.name = QStringLiteral("Shadow App");
        a.filePath = QDir::tempPath() + QStringLiteral("/shadow.exe");
        a.icon = QImage(32, 32, QImage::Format_ARGB32);
        a.icon.fill(Qt::red);
        a.iconOpaque = false;
        g.apps.append(a);
        state.groups.append(g);
        AppListView view(&state);
        view.resize(380, 200);
        view.show();
        QTest::qWait(30);
        const QPixmap pm = view.grab();
        const QImage img = pm.toImage();
        const qreal dpr = pm.devicePixelRatio();
        auto redAt = [&](qreal x, qreal y) {
            return QColor(img.pixel(qRound(x * dpr), qRound(y * dpr))).red();
        };
        // Row top=35 -> icon outer top=38, inner 32px content top=40, bottom=72.
        // Below the icon (x=20, y=74) should be darker than clean background (x=6, y=74).
        check(redAt(20, 74) + 5 <= redAt(6, 74),
              QStringLiteral("icon-shadow: pixels below icon are darker than clean surrounding background"));
        view.hide();
    }

    // 5d5. Highlight is a transient click flash, not a persistent selected background.
    {
        Theme::setFontPreferences(QString(), 12);
        AppState state;
        Group g;
        g.id = QStringLiteral("g-flash");
        g.name = QStringLiteral("Flash");
        g.path = QDir::tempPath();
        g.exists = true;
        g.expanded = true;
        g.viewMode = ViewMode::List;
        for (int i = 0; i < 4; ++i) {
            AppEntry a;
            a.id = QStringLiteral("flash-app%1").arg(i);
            a.name = a.id;
            a.filePath = QDir::tempPath() + QStringLiteral("/flash%1.exe").arg(i);
            g.apps.append(a);
        }
        state.groups.append(g);
        AppListView view(&state);
        view.resize(380, 300);
        view.show();
        QTest::qWait(30);

        auto bgDiffAt = [&](qreal ax, qreal ay, qreal bx, qreal by) {
            const QImage img = view.grab().toImage();
            const qreal dpr = view.devicePixelRatioF();
            const QColor a(img.pixel(qRound(ax * dpr), qRound(ay * dpr)));
            const QColor b(img.pixel(qRound(bx * dpr), qRound(by * dpr)));
            return qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue());
        };
        // List row rect starts at x=5; sample x=6 (inside highlight rect) vs x=3 (outside).
        check(bgDiffAt(6, 56, 3, 56) < 4, QStringLiteral("click-flash: idle list has no persistent selected background"));
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        QTest::qWait(20);
        check(bgDiffAt(6, 56, 3, 56) > 20, QStringLiteral("click-flash: pressing a list row lights the highlight"));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 56));
        check(bgDiffAt(6, 56, 3, 56) > 20, QStringLiteral("click-flash: highlight is still fading right after release"));
        const QString internalKey = view.selectedKey();
        QTest::qWait(450);
        check(bgDiffAt(6, 56, 3, 56) < 4 && view.selectedKey() == internalKey && !internalKey.isEmpty(),
              QStringLiteral("click-flash: fades back to body background while keeping internal keyboard key"));

        // Grid cell 0 starts at x=8; sample x=10 (left of icon) vs x=6 (outside cell rect).
        state.groups[0].viewMode = ViewMode::Grid;
        view.reload();
        QTest::qWait(30);
        check(bgDiffAt(10, 60, 6, 60) < 4, QStringLiteral("click-flash: idle grid has no persistent selected background"));
        QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, QPoint(60, 70));
        QTest::qWait(20);
        check(bgDiffAt(10, 60, 6, 60) > 20, QStringLiteral("click-flash: pressing a grid cell lights the highlight"));
        QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(60, 70));
        QTest::qWait(450);
        check(bgDiffAt(10, 60, 6, 60) < 4, QStringLiteral("click-flash: grid highlight fades away after release"));
        view.hide();
    }

    // 5e. MainWindow overlay background lock, focus restoration, search sync and click pass-through.
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("config.json"));
        check(QFile::copy(sampleConfigPath(), configPath), QStringLiteral("overlay-mw: copy sample config"));
        MainWindow w(configPath, false);
        w.setCardSize(420, 820);
        w.show();
        QTest::qWaitForWindowExposed(&w);
        QTest::qWait(80);

        auto *view = w.findChild<AppListView *>(QStringLiteral("appListView"));
        auto *search = w.findChild<QLineEdit *>(QStringLiteral("searchInput"));
        auto *titleBar = w.findChild<TitleBar *>(QStringLiteral("titleBar"));
        auto *ov = w.findChild<AddGroupOverlay *>(QStringLiteral("addGroupOverlay"));
        check(waitForRowCount(view, 32), QStringLiteral("overlay-focus: initial async scan completes before overlay"));
        w.devOpenAddGroup();
        QTest::qWait(30);
        check(!search->isEnabled() && !view->isEnabled() && !titleBar->isEnabled(),
              QStringLiteral("overlay-focus: background controls disabled while overlay open"));
        auto *submit = ov->findChild<QPushButton *>(QStringLiteral("btnSubmit"));
        submit->setFocus();
        QTest::keyClick(submit, Qt::Key_Tab);
        QWidget *fw = QApplication::focusWidget();
        check(fw && (fw == ov || ov->isAncestorOf(fw)),
              QStringLiteral("overlay-focus: Tab from button stays inside overlay"));

        // Programmatic edit bypassing disabled state is reconciled on close.
        search->setText(QStringLiteral("设计"));
        ov->closeOverlay();
        QTest::qWait(40);
        check(search->isEnabled() && view->isEnabled() && view->visibleRowCount() == 6,
              QStringLiteral("overlay-focus: close restores background and applies pending search text"));
        check(QApplication::focusWidget() == view, QStringLiteral("overlay-focus: list regains focus after close"));
        search->setText(QString());
        QTest::qWait(30);

        // Double-click on Cancel must not deliver second click to a row underneath.
        auto *confirm = w.findChild<ConfirmOverlay *>(QStringLiteral("confirmOverlay"));
        confirm->open(QStringLiteral("删除分组？"), QStringLiteral("说明"), QStringLiteral("删除分组"));
        QTest::qWait(30);
        auto *cancel = confirm->findChild<QPushButton *>(QStringLiteral("confirmCancel"));
        const QPoint globalCancel = cancel->mapToGlobal(cancel->rect().center());
        // Avoid launching real apps even if a regression fires activation.
        int leakedActivations = 0;
        QObject::disconnect(view, nullptr, &w, nullptr);
        QObject::connect(view, &AppListView::appActivated, [&](const QString &){ ++leakedActivations; });
        QObject::connect(view, &AppListView::folderActivated, [&](const QString &, const QString &){ ++leakedActivations; });
        QTest::mouseClick(cancel, Qt::LeftButton);
        QTest::qWait(20);
        if (QWidget *under = QApplication::widgetAt(globalCancel)) {
            QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(under->mapFromGlobal(globalCancel)),
                            globalCancel, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(under, &dbl);
        }
        check(leakedActivations == 0, QStringLiteral("overlay-dblclick: second click of Cancel double click does not launch underneath"));
        w.hide();
    }

    // 5f. Launch-at-login stores custom --config and ignores stale executable path (isolated value).
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("portable-config.json"));
        QJsonObject root;
        root.insert(QStringLiteral("groups"), QJsonArray());
        writeConfigJson(configPath, root);
        const QString valueName = QStringLiteral("MyDeskUiTest_Run_") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
        QSettings runSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                              QSettings::NativeFormat);
        runSettings.remove(valueName);
        runSettings.sync();

        MainWindow w(configPath, false);
        w.setLaunchAtLoginValueName(valueName);
        w.show();
        w.devOpenSettings();
        QTest::qWait(40);
        auto *settingsOverlay = w.findChild<SettingsOverlay *>(QStringLiteral("settingsOverlay"));
        auto *cb = settingsOverlay->launchAtLoginCheck();
        cb->click();
        QTest::qWait(40);
        runSettings.sync();
        const QString command = runSettings.value(valueName).toString();
        check(!command.isEmpty() && command.contains(QStringLiteral("--config")) &&
                  command.contains(QDir::toNativeSeparators(QFileInfo(configPath).absoluteFilePath()), Qt::CaseInsensitive),
              QStringLiteral("autostart: custom config path is included in Run command"));
        settingsOverlay->closeOverlay();
        w.devOpenSettings();
        QTest::qWait(30);
        check(cb->isChecked(), QStringLiteral("autostart: reopened settings reads custom launch command as enabled"));
        settingsOverlay->closeOverlay();

        // Pointing at another exe must not be reported as enabled for this instance.
        runSettings.setValue(valueName, QStringLiteral("\"C:\\other\\MyDesk.exe\""));
        runSettings.sync();
        w.devOpenSettings();
        QTest::qWait(30);
        check(!cb->isChecked(), QStringLiteral("autostart: registry entry for a different exe is not shown as enabled"));
        settingsOverlay->closeOverlay();
        runSettings.remove(valueName);
        runSettings.sync();
        w.hide();
    }

    // 5g. Watcher throttle refresh and deleted-directory recovery.
    {
        QTemporaryDir tmp;
        const QString mappedDir = QDir(tmp.path()).filePath(QStringLiteral("mapped"));
        check(QDir().mkpath(mappedDir), QStringLiteral("watch: create mapped dir"));
        {
            QFile f(QDir(mappedDir).filePath(QStringLiteral("initial.txt")));
            f.open(QIODevice::WriteOnly); f.write("a");
        }
        QJsonObject groupObj;
        groupObj.insert(QStringLiteral("id"), QStringLiteral("g-watch"));
        groupObj.insert(QStringLiteral("name"), QStringLiteral("Watch"));
        groupObj.insert(QStringLiteral("path"), mappedDir);
        QJsonObject root;
        QJsonArray groups; groups.append(groupObj);
        root.insert(QStringLiteral("groups"), groups);
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("watch-config.json"));
        writeConfigJson(configPath, root);

        MainWindow w(configPath, false);
        w.show();
        QTest::qWait(80);
        auto *view = w.findChild<AppListView *>(QStringLiteral("appListView"));
        check(waitForRowCount(view, 1), QStringLiteral("watch: initial async scan shows one item"));

        // Keep changing every 120ms (<350ms debounce interval): throttling must still refresh.
        bool refreshedWhileBusy = false;
        for (int i = 0; i < 24; ++i) {
            QFile f(QDir(mappedDir).filePath(QStringLiteral("burst-%1.txt").arg(i)));
            f.open(QIODevice::WriteOnly); f.write("x"); f.close();
            QTest::qWait(120);
            if (view->visibleRowCount() > 1) { refreshedWhileBusy = true; break; }
        }
        check(refreshedWhileBusy, QStringLiteral("watch: continuous directory changes do not starve refresh"));

        const QString movedAway = QDir(tmp.path()).filePath(QStringLiteral("mapped-away"));
        const bool renamed = QDir().rename(mappedDir, movedAway);
        check(renamed, QStringLiteral("watch: mapped directory renamed away"));
        bool becameMissing = false;
        for (int i = 0; i < 80 && !becameMissing; ++i) {
            QTest::qWait(120);
            becameMissing = (view->visibleRowCount() == 0);
        }
        check(becameMissing, QStringLiteral("watch: removed mapping directory shows empty state"));

        QDir().mkpath(mappedDir);
        {
            QFile f(QDir(mappedDir).filePath(QStringLiteral("restored.txt")));
            f.open(QIODevice::WriteOnly); f.write("restored");
        }
        bool recovered = false;
        for (int i = 0; i < 80 && !recovered; ++i) {
            QTest::qWait(120);
            recovered = (view->visibleRowCount() == 1);
        }
        check(recovered, QStringLiteral("watch: recreated mapping directory automatically rescans without restart"));
        w.hide();
    }

    // 5h. Window position, size and top-dock state are remembered and restored.
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("window-config.json"));
        auto writeRoot = [&](const QJsonObject &obj) {
            QFile f(configPath);
            return f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                   f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) > 0;
        };
        auto readRoot = [&]() {
            QFile f(configPath);
            return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        };
        QJsonObject base; base.insert(QStringLiteral("groups"), QJsonArray());
        writeRoot(base);

        QScreen *sc = QGuiApplication::primaryScreen();
        const QRect avail = sc->availableGeometry();
        const int wTarget = qMin(430, qMax(380, avail.width() - 40));
        const int hTarget = qMin(600, qMax(480, avail.height() - 40));
        const QPoint targetPos(avail.left() + qMin(180, qMax(30, avail.width() - wTarget - 40)),
                               avail.top() + qMin(130, qMax(30, avail.height() - hTarget - 40)));

        int savedW = 0, savedH = 0;
        QPoint savedPos;
        {
            MainWindow w(configPath, false);
            w.devSetDockPollingEnabled(false);
            w.show();
            QTest::qWait(80);
            w.setCardSize(wTarget, hTarget);
            w.windowHandle()->setPosition(targetPos);
            // Debounced move persistence should write within ~600ms without closing.
            QTest::qWait(850);
            const QJsonObject win = readRoot().value(QStringLiteral("window")).toObject();
            const double expectedCX = (w.devWindowTopLeft().x() + w.width() / 2.0 - avail.left()) / avail.width();
            const double expectedCY = (w.devWindowTopLeft().y() + w.height() / 2.0 - avail.top()) / avail.height();
            check(!win.contains(QStringLiteral("x")) && !win.contains(QStringLiteral("width")) &&
                      win.contains(QStringLiteral("centerXRatio")) &&
                      qAbs(win.value(QStringLiteral("centerXRatio")).toDouble() - expectedCX) < 0.01 &&
                      qAbs(win.value(QStringLiteral("centerYRatio")).toDouble() - expectedCY) < 0.01,
                  QStringLiteral("placement: move position saved by debounce timer as ratios only"));
            const QSize beforeSize = w.size();
            w.resize(beforeSize.width() + 16, beforeSize.height() + 12);
            w.flushWindowState();
            savedW = w.width();
            savedH = w.height();
            savedPos = w.devWindowTopLeft();
            check(savedW == wTarget + 16 && savedH == hTarget + 12,
                  QStringLiteral("placement: resized width and height captured"));
            w.hide();
        }

        {
            MainWindow restored(configPath, false);
            restored.devSetDockPollingEnabled(false);
            restored.show();
            QTest::qWait(120);
            check(!restored.devWindowDocked() &&
                      qAbs(restored.width() - savedW) <= 2 && qAbs(restored.height() - savedH) <= 2 &&
                      qAbs(restored.devWindowTopLeft().x() - savedPos.x()) <= 3 &&
                      qAbs(restored.devWindowTopLeft().y() - savedPos.y()) <= 3,
                  QStringLiteral("placement: restart restores saved position and size"));

            // Close must immediately persist a fresh position without waiting for debounce.
            const QPoint closePos(savedPos.x() + 40, savedPos.y() + 25);
            restored.windowHandle()->setPosition(closePos);
            restored.close();
            qApp->setQuitOnLastWindowClosed(false);
            QTest::qWait(30);
            const QJsonObject win = readRoot().value(QStringLiteral("window")).toObject();
            const double closeCX = (closePos.x() + savedW / 2.0 - avail.left()) / avail.width();
            const double closeCY = (closePos.y() + savedH / 2.0 - avail.top()) / avail.height();
            check(qAbs(win.value(QStringLiteral("centerXRatio")).toDouble() - closeCX) < 0.01 &&
                      qAbs(win.value(QStringLiteral("centerYRatio")).toDouble() - closeCY) < 0.01,
                  QStringLiteral("placement: closing immediately flushes latest center ratios"));
        }

        // Off-screen / unplugged monitor coordinates fall back into a visible work area.
        {
            QJsonObject wobj;
            wobj.insert(QStringLiteral("centerXRatio"), 1.3);
            wobj.insert(QStringLiteral("centerYRatio"), -0.3);
            wobj.insert(QStringLiteral("widthRatio"), 0.2);
            wobj.insert(QStringLiteral("heightRatio"), 0.5);
            wobj.insert(QStringLiteral("dockedTop"), false);
            wobj.insert(QStringLiteral("screenName"), QStringLiteral("missing-monitor-xyz"));
            QJsonObject root = base; root.insert(QStringLiteral("window"), wobj);
            writeRoot(root);
            MainWindow w(configPath, false);
            w.devSetDockPollingEnabled(false);
            w.show(); QTest::qWait(100);
            check(!w.devWindowDocked() && avail.contains(QRect(w.devWindowTopLeft(), w.size())),
                  QStringLiteral("placement: stale off-screen coordinates are clamped into work area"));
            w.hide();
        }

        // Relative work-area ratios restore size and center point (adapts to resolution / DPI changes).
        {
            QJsonObject wobj;
            wobj.insert(QStringLiteral("centerXRatio"), 0.5);
            wobj.insert(QStringLiteral("centerYRatio"), 0.4);
            wobj.insert(QStringLiteral("widthRatio"), 0.25);
            wobj.insert(QStringLiteral("heightRatio"), 0.6);
            QJsonObject root = base; root.insert(QStringLiteral("window"), wobj);
            writeRoot(root);
            MainWindow w(configPath, false);
            w.devSetDockPollingEnabled(false);
            w.show(); QTest::qWait(100);
            const int expectedW = qBound(w.minimumWidth(), qRound(avail.width() * 0.25), qMax(avail.width(), w.minimumWidth()));
            const int expectedH = qBound(w.minimumHeight(), qRound(avail.height() * 0.6), qMax(avail.height(), w.minimumHeight()));
            const QPoint center = w.devWindowTopLeft() + QPoint(w.width() / 2, w.height() / 2);
            const QPoint expectedCenter(avail.left() + qRound(avail.width() * 0.5),
                                        avail.top() + qRound(avail.height() * 0.4));
            check(w.width() == expectedW && w.height() == expectedH &&
                      qAbs(center.x() - expectedCenter.x()) <= 2 && qAbs(center.y() - expectedCenter.y()) <= 2,
                  QStringLiteral("placement: relative width/height ratios and center anchor restore"));
            w.hide();
        }

        // Top dock with collapsed 2px strip and revealed dock states both restore.
        for (int collapsed = 1; collapsed >= 0; --collapsed) {
            QJsonObject wobj;
            wobj.insert(QStringLiteral("centerXRatio"), (90.0 + 195.0) / avail.width());
            wobj.insert(QStringLiteral("centerYRatio"), (300.0 + 280.0) / avail.height());
            wobj.insert(QStringLiteral("widthRatio"), 390.0 / avail.width());
            wobj.insert(QStringLiteral("heightRatio"), 560.0 / avail.height());
            wobj.insert(QStringLiteral("dockedTop"), true);
            wobj.insert(QStringLiteral("dockedCollapsed"), collapsed != 0);
            wobj.insert(QStringLiteral("screenName"), sc->name());
            QJsonObject root = base; root.insert(QStringLiteral("window"), wobj);
            writeRoot(root);
            MainWindow w(configPath, false);
            w.devSetDockPollingEnabled(false);
            w.show(); QTest::qWait(120);
            const QPoint pos = w.devWindowTopLeft();
            const int expectedY = collapsed ? (avail.top() - w.height() + 2) : avail.top();
            const bool topmostNow = (GetWindowLongPtr(reinterpret_cast<HWND>(w.winId()), GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            check(w.devWindowDocked() && w.devWindowDockCollapsed() == (collapsed != 0) &&
                      pos.y() == expectedY && qAbs(pos.x() - (avail.left() + 90)) <= 3 && topmostNow,
                  QString(collapsed ? QStringLiteral("placement: collapsed top dock and 2px strip restore")
                                    : QStringLiteral("placement: revealed top dock state restores")) +
                      QStringLiteral(" [docked=%1 collapsed=%2 posY=%3 expectedY=%4 height=%5 topmost=%6]")
                          .arg(w.devWindowDocked()).arg(w.devWindowDockCollapsed()).arg(pos.y()).arg(expectedY).arg(w.height()).arg(topmostNow));
            w.hide();
        }

        // Screenshot / remember=false mode never writes window placement into config.
        writeRoot(base);
        {
            MainWindow w(configPath, false, nullptr, false);
            w.show();
            w.setCardSize(420, 600);
            w.flushWindowState();
            check(!readRoot().contains(QStringLiteral("window")),
                  QStringLiteral("placement: remember=false mode leaves config free of window state"));
            w.hide();
        }
    }

    // 5i. Initial startup scan runs asynchronously and signals when background work is done.
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("async-init.json"));
        QFile::copy(sampleConfigPath(), configPath);
        MainWindow w(configPath, false);
        w.devSetDockPollingEnabled(false);
        check(!w.initialScansComplete(), QStringLiteral("startup-async: constructor returns before directory scan completes"));
        w.show();
        bool completed = false;
        for (int i = 0; i < 100 && !completed; ++i) {
            QTest::qWait(40);
            completed = w.initialScansComplete();
        }
        auto *view = w.findChild<AppListView *>(QStringLiteral("appListView"));
        check(completed && waitForRowCount(view, 32),
              QStringLiteral("startup-async: background initial scans finish and populate view"));
        w.hide();
    }

    // 5j. Dragging folders onto the window quickly creates mapped groups.
    {
        QTemporaryDir tmp;
        const QString configPath = QDir(tmp.path()).filePath(QStringLiteral("drop-config.json"));
        const QString dir1 = QDir(tmp.path()).filePath(QStringLiteral("Tools"));
        const QString dir2 = QDir(tmp.path()).filePath(QStringLiteral("other/Tools"));
        const QString plainFile = QDir(tmp.path()).filePath(QStringLiteral("plain.txt"));
        QDir().mkpath(dir1);
        QDir().mkpath(dir2);
        { QFile f(plainFile); f.open(QIODevice::WriteOnly); f.write("x"); f.close(); }

        MainWindow w(configPath, false, nullptr, false, false);
        w.devSetDockPollingEnabled(false);
        w.show();
        QTest::qWait(60);

        auto readGroups = [&]() -> QJsonArray {
            QFile f(configPath);
            if (!f.open(QIODevice::ReadOnly)) return QJsonArray();
            return QJsonDocument::fromJson(f.readAll()).object()
                .value(QStringLiteral("groups")).toArray();
        };
        auto dropOnto = [](QWidget *target, const QMimeData *mime, bool *enterAccepted, bool *moveAccepted) {
            QDragEnterEvent enter(QPoint(40, 120), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &enter);
            if (enterAccepted) *enterAccepted = enter.isAccepted();
            QDragMoveEvent move(QPoint(40, 120), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &move);
            if (moveAccepted) *moveAccepted = move.isAccepted();
            QDropEvent drop(QPointF(40, 120), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &drop);
            return drop.isAccepted();
        };

        check(w.acceptDrops(), QStringLiteral("drag-group: main window accepts drops"));

        QMimeData fileMime;
        QList<QUrl> fileUrls; fileUrls << QUrl::fromLocalFile(plainFile);
        fileMime.setUrls(fileUrls);
        QDragEnterEvent fileEnter(QPoint(40, 120), Qt::CopyAction, &fileMime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &fileEnter);
        check(!fileEnter.isAccepted(), QStringLiteral("drag-group: file-only drag is not accepted"));

        QMimeData missingMime;
        QList<QUrl> missingUrls; missingUrls << QUrl::fromLocalFile(QDir(tmp.path()).filePath(QStringLiteral("missing-dir")));
        missingMime.setUrls(missingUrls);
        QDragEnterEvent missingEnter(QPoint(40, 120), Qt::CopyAction, &missingMime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &missingEnter);
        check(!missingEnter.isAccepted(), QStringLiteral("drag-group: nonexistent directory drag is not accepted"));

        QList<QUrl> firstUrls; firstUrls << QUrl::fromLocalFile(dir1);
        QMimeData firstMime; firstMime.setUrls(firstUrls);
        auto *searchEdit = w.findChild<QLineEdit *>(QStringLiteral("searchInput"));
        bool firstEnter = false, firstMove = false;
        const bool firstDropAccepted = dropOnto(searchEdit, &firstMime, &firstEnter, &firstMove);
        QJsonArray groups = readGroups();
        check(firstEnter && firstMove && firstDropAccepted && searchEdit->text().isEmpty(),
              QStringLiteral("drag-group: drop over child search input handled without editing text"));
        check(groups.size() == 1
                  && groups.first().toObject().value(QStringLiteral("name")).toString() == QStringLiteral("Tools")
                  && Backend::normalizedId(groups.first().toObject().value(QStringLiteral("path")).toString())
                         == Backend::normalizedId(dir1),
              QStringLiteral("drag-group: single folder drop persists group named after folder"));

        QList<QUrl> batchUrls;
        batchUrls << QUrl::fromLocalFile(dir2) << QUrl::fromLocalFile(dir1 + QStringLiteral("/"))
                  << QUrl::fromLocalFile(plainFile);
        QMimeData batchMime; batchMime.setUrls(batchUrls);
        auto *view = w.findChild<AppListView *>(QStringLiteral("appListView"));
        bool batchEnter = false, batchMove = false;
        const bool batchDropAccepted = dropOnto(view, &batchMime, &batchEnter, &batchMove);
        groups = readGroups();
        auto *statusLabel = w.findChild<QLabel *>(QStringLiteral("statusText"));
        check(batchEnter && batchMove && batchDropAccepted && groups.size() == 2
                  && groups.at(1).toObject().value(QStringLiteral("name")).toString() == QStringLiteral("Tools 2")
                  && Backend::normalizedId(groups.at(1).toObject().value(QStringLiteral("path")).toString())
                         == Backend::normalizedId(dir2),
              QStringLiteral("drag-group: batch drop uniquifies colliding folder name and skips already-mapped folder"));
        check(statusLabel && statusLabel->text().contains(QStringLiteral("跳过 1 个已有映射")),
              QStringLiteral("drag-group: status bar reports skipped existing mapping"));

        const QString dir3 = QDir(tmp.path()).filePath(QStringLiteral("OverlayBlockedDir"));
        QDir().mkpath(dir3);
        QList<QUrl> thirdUrls; thirdUrls << QUrl::fromLocalFile(dir3);
        QMimeData thirdMime; thirdMime.setUrls(thirdUrls);
        w.devOpenAddGroup();
        QApplication::processEvents();
        bool blockedEnter = true, blockedMove = true;
        dropOnto(&w, &thirdMime, &blockedEnter, &blockedMove);
        check(!blockedEnter && readGroups().size() == 2,
              QStringLiteral("drag-group: drops ignored while an overlay dialog is open"));
        auto *addOverlay = w.findChild<AddGroupOverlay *>();
        auto *cancelBtn = addOverlay ? addOverlay->findChild<QPushButton *>(QStringLiteral("btnCancel")) : nullptr;
        if (cancelBtn) QTest::mouseClick(cancelBtn, Qt::LeftButton);
        QApplication::processEvents();
        w.hide();
    }

    QTextStream(stdout) << "UI RESULT: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
