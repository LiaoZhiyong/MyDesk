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
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFontMetrics>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTextStream>
#include <QToolButton>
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

        // first row center: header 32 + body pad 3 + 23
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 58));
        QTest::qWait(30);
        check(appCount == 1 && lastAppId.endsWith(QStringLiteral("Google Chrome.lnk")), QStringLiteral("view: dblclick first row emits appActivated"));

        // folder row is index 6 inside the first group
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(120, 32 + 3 + 6 * 46 + 23));
        QTest::qWait(30);
        check(folderCount == 1 && lastFolderName == QStringLiteral("会议与汇报"), QStringLiteral("view: dblclick folder row emits folderActivated"));

        // group header toggle
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(80, 16));
        QTest::qWait(30);
        check(toggleCount == 1 && lastToggleGroup == QStringLiteral("g-work"), QStringLiteral("view: click group header emits toggle"));

        // header buttons left-to-right: view toggle (center x=344), open folder (370), delete (396)
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(370, 16));
        QTest::qWait(30);
        check(openCount == 1 && lastToggleGroup == QStringLiteral("g-work"), QStringLiteral("view: click header folder icon emits open group"));

        // delete icon is rightmost; must not toggle the group
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(396, 16));
        QTest::qWait(30);
        check(deleteCount == 1 && lastDeleteGroup == QStringLiteral("g-work") && toggleCount == 1,
              QStringLiteral("view: click header delete icon emits delete without toggle"));

        // grid mode hit testing
        for (Group &g : state.groups) g.viewMode = ViewMode::Grid;
        view.configure(QString());
        QCoreApplication::processEvents();
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(55, 32 + 8 + 41));
        QTest::qWait(30);
        check(appCount == 2, QStringLiteral("view: grid dblclick launches app"));
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(256, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(folderCount == 2, QStringLiteral("view: grid dblclick opens folder"));

        // flow grid: wider window adds a 5th column (500 -> 5 x 94, col centers 54..438)
        view.resize(500, 600);
        QTest::qWait(60);
        QCoreApplication::processEvents();
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(438, 32 + 8 + 41));
        QTest::qWait(30);
        check(appCount == 3, QStringLiteral("flow grid: 500px width moves item 4 into first row, column 5"));
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(150, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(folderCount == 3 && lastFolderName == QStringLiteral("会议与汇报"),
              QStringLiteral("flow grid: 500px width reflows folder to row 2, column 2"));

        // flow grid: narrow window stays 4 columns using the full width (380 -> 4 x 90, col centers 52/144/236/328)
        view.resize(380, 600);
        QTest::qWait(60);
        QCoreApplication::processEvents();
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(52, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(appCount == 4, QStringLiteral("flow grid: 380px width reflows item 4 to row 2, column 1"));
        QTest::mouseDClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(236, 32 + 8 + 104 + 50));
        QTest::qWait(30);
        check(folderCount == 4 && lastFolderName == QStringLiteral("会议与汇报"),
              QStringLiteral("flow grid: 380px width reflows folder to row 2, column 3"));

        view.resize(420, 600);
        QTest::qWait(60);
        QCoreApplication::processEvents();

        // group header view-toggle button emits groupViewToggleRequested without collapsing
        viewToggleGroupId.clear();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, QPoint(view.width() - 76, 16));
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
        check(view->visibleRowCount() == 32, QStringLiteral("window: list shows 32 rows"));

        // search and Escape
        search->setFocus(Qt::OtherFocusReason);
        search->setText(QStringLiteral("设计"));
        QTest::qWait(40);
        check(view->visibleRowCount() == 6, QStringLiteral("window: search 设计 shows 6 rows"));
        QTest::keyClick(search, Qt::Key_Escape);
        QTest::qWait(40);
        check(search->text().isEmpty() && view->visibleRowCount() == 32, QStringLiteral("window: Escape clears search"));

        // per-group view toggle on the first group header saves only that group's mode
        const QPoint viewBtnPos(view->width() - 76, 16);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, viewBtnPos);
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
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, viewBtnPos);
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

        QString chosenFamily;
        {
            MainWindow w(configPath, false);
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
            const qreal closeX = titleBar->width() - 36.0;
            const qreal settingsCenterX = (closeX - 29.0 - 36.0) + 14.0;
            QTest::mouseClick(titleBar, Qt::LeftButton, Qt::NoModifier,
                              QPoint(qRound(settingsCenterX), 20));
            QTest::qWait(60);
            check(overlay->isOpen(), QStringLiteral("settings: clicking title bar settings button opens overlay"));

            check(overlay->fontCombo()->currentData().toString().isEmpty()
                      && overlay->fontSizeSpin()->value() == 12,
                  QStringLiteral("settings: default values are default font and 12px"));
            check(overlay->launchAtLoginCheck()
                      && overlay->launchAtLoginCheck()->isChecked() == Backend::isLaunchAtLoginEnabled(),
                  QStringLiteral("settings: launch-at-login checkbox reflects Windows Run key"));
            check(overlay->fontCombo()->y() == overlay->fontSizeSpin()->y()
                      && overlay->fontSizeSpin()->width() == 84,
                  QStringLiteral("settings: font family and compact font size share one row"));

            if (overlay->fontCombo()->count() > 1) {
                overlay->fontCombo()->setCurrentIndex(1);
                chosenFamily = overlay->fontCombo()->currentData().toString();
            }
            overlay->fontSizeSpin()->setValue(15);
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
                  && saved.fontFamily == chosenFamily,
              QStringLiteral("settings: fontFamily and fontSize persisted to config"));

        {
            MainWindow w2(configPath, false);
            w2.setCardSize(420, 820);
            w2.show();
            QTest::qWait(120);
            w2.devSetDockPollingEnabled(false);
            check(Theme::fontBaseSize() == 15 && qAbs(w2.windowOpacity() - 1.0) < 0.001,
                  QStringLiteral("settings: font size restored from config on startup, window opaque"));

            w2.devOpenSettings();
            QTest::qWait(40);
            auto *overlay = w2.findChild<SettingsOverlay *>(QStringLiteral("settingsOverlay"));
            auto *resetBtn = overlay->findChild<QPushButton *>(QStringLiteral("settingsReset"));
            QTest::mouseClick(resetBtn, Qt::LeftButton);
            QTest::qWait(60);
            check(overlay->fontSizeSpin()->value() == 12
                      && Theme::fontBaseSize() == 12 && Theme::fontFamily().isEmpty(),
                  QStringLiteral("settings: reset restores default font and 12px"));
            overlay->closeOverlay();
            w2.hide();
            QTest::qWait(50);
        }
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
        check(view->visibleRowCount() == 32, QStringLiteral("delete: list starts with 32 rows"));

        // click delete icon (rightmost header button) on first group header opens confirm overlay
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, QPoint(396, 16));
        QTest::qWait(80);
        check(confirm->isOpen(), QStringLiteral("delete: header delete icon opens confirm overlay"));

        auto *cancel = confirm->findChild<QPushButton *>(QStringLiteral("confirmCancel"));
        check(cancel != nullptr, QStringLiteral("delete: cancel button exists"));
        QTest::mouseClick(cancel, Qt::LeftButton);
        QTest::qWait(50);
        check(!confirm->isOpen() && view->visibleRowCount() == 32, QStringLiteral("delete: cancel keeps group"));

        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, QPoint(396, 16));
        QTest::qWait(80);
        check(confirm->isOpen(), QStringLiteral("delete: confirm overlay reopens"));
        auto *del = confirm->findChild<QPushButton *>(QStringLiteral("confirmDelete"));
        check(del != nullptr, QStringLiteral("delete: confirm button exists"));
        QTest::mouseClick(del, Qt::LeftButton);
        QTest::qWait(150);
        check(!confirm->isOpen(), QStringLiteral("delete: overlay closed after confirm"));
        check(view->visibleRowCount() == 25, QStringLiteral("delete: group rows removed from view"));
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

        // Drag to the top edge: snaps to the top and collapses, leaving only a trigger strip.
        w.devWindowDragStart(leftPos + grabOffset);
        w.devWindowDragMove(QPoint(leftPos.x() + grabOffset.x(), avail.top() + 2));
        w.devWindowDragEnd();
        QTest::qWait(320);
        check(w.devWindowDocked(), QStringLiteral("dock: release at top edge docks top"));
        check(w.devWindowDockCollapsed(), QStringLiteral("dock: top-docked window starts collapsed"));
        const QPoint hiddenPos = w.devWindowTopLeft();
        check(hiddenPos.x() == avail.left() && hiddenPos.y() + w.height() == avail.top() + 4,
              QStringLiteral("dock: collapsed window leaves 4px trigger strip at top edge"));

        // Hovering the trigger strip before the pointer has left it must not re-reveal.
        const QPoint triggerPoint(avail.left() + w.width() / 2, avail.top() + 3);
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
        check(w.devWindowTopLeft().y() + w.height() == avail.top() + 4,
              QStringLiteral("dock: re-collapsed window returns to trigger strip"));

        // After collapsing, the pointer must leave the strip again before hover can reveal.
        w.devDockPoll(QPoint(avail.left() - 40, avail.top() + w.height() / 2));
        QTest::qWait(30);
        w.devDockPoll(triggerPoint);
        QTest::qWait(320);
        check(!w.devWindowDockCollapsed() && w.devWindowTopLeft().y() == avail.top(),
              QStringLiteral("dock: hover trigger reveals again after re-arming"));

        w.hide();
    }

    QTextStream(stdout) << "UI RESULT: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail == 0 ? 0 : 1;
}
