#include "mainwindow.h"
#include "theme.h"
#include "updatemanager.h"
#include "version.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QTimer>

#include <cstdio>

static void writeStdoutLine(const QString &line)
{
    const QByteArray utf8 = (line + QLatin1Char('\n')).toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stdout);
    std::fflush(stdout);
}

#include <windows.h>

namespace {

// Briefly prioritize process startup and Qt/initial group loading, then return to normal
// so a resident tray launcher never competes with user work at high priority.
class StartupPriorityGuard {
public:
    StartupPriorityGuard()
    {
        m_process = GetCurrentProcess();
        m_thread = GetCurrentThread();
        m_originalClass = GetPriorityClass(m_process);
        const BOOL okP = SetPriorityClass(m_process, HIGH_PRIORITY_CLASS);
        if (okP) m_processBoosted = true;
        if (SetThreadPriority(m_thread, THREAD_PRIORITY_ABOVE_NORMAL)) m_threadBoosted = true;
    }
    ~StartupPriorityGuard() { release(); }

    void release()
    {
        if (m_released) return;
        m_released = true;
        if (m_processBoosted)
            SetPriorityClass(m_process, m_originalClass ? m_originalClass : NORMAL_PRIORITY_CLASS);
        if (m_threadBoosted) SetThreadPriority(m_thread, THREAD_PRIORITY_NORMAL);
    }

private:
    HANDLE m_process = nullptr;
    HANDLE m_thread = nullptr;
    DWORD m_originalClass = NORMAL_PRIORITY_CLASS;
    bool m_processBoosted = false;
    bool m_threadBoosted = false;
    bool m_released = false;
};

} // namespace

int main(int argc, char *argv[])
{
    StartupPriorityGuard priorityGuard;
    // Font rendering is chosen by scale in Theme::applyFontRendering(): GDI ClearType
    // with full hinting at integer DPI scales (100%) and DirectWrite at fractional scales (125%).
    // QT_QPA_PLATFORM=windows:fontengine=freetype still overrides for comparison.

    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("MyDesk"));
    QCoreApplication::setOrganizationName(QStringLiteral("MyDesk"));
    QCoreApplication::setApplicationVersion(QStringLiteral(MYDESK_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("MyDesk - 目录映射式桌面应用启动器"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption configOpt(QStringLiteral("config"), QStringLiteral("配置文件路径"), QStringLiteral("path"));
    QCommandLineOption screenshotOpt(QStringLiteral("screenshot"), QStringLiteral("保存窗口截图后退出（用于界面验证）"), QStringLiteral("file"));
    QCommandLineOption viewOpt(QStringLiteral("view"), QStringLiteral("视图：list|grid"), QStringLiteral("view"), QStringLiteral("list"));
    QCommandLineOption searchOpt(QStringLiteral("search"), QStringLiteral("预填搜索词"), QStringLiteral("text"));
    QCommandLineOption modalOpt(QStringLiteral("modal"), QStringLiteral("打开添加分组弹窗"));
    QCommandLineOption settingsOpt(QStringLiteral("settings"), QStringLiteral("打开设置弹窗"));
    QCommandLineOption selectOpt(QStringLiteral("select"), QStringLiteral("按名称选中应用"), QStringLiteral("name"));
    QCommandLineOption heightOpt(QStringLiteral("height"), QStringLiteral("覆盖窗口高度（像素，用于截图）"), QStringLiteral("px"));
    QCommandLineOption noTrayOpt(QStringLiteral("no-tray"), QStringLiteral("禁用托盘图标"));
    QCommandLineOption allowMultipleOpt(QStringLiteral("allow-multiple"), QStringLiteral("调试用：跳过单实例检测"));
    QCommandLineOption checkUpdateOpt(QStringLiteral("check-update"), QStringLiteral("检查 GitHub 最新版本并输出结果后退出"));

    parser.addOption(configOpt);
    parser.addOption(screenshotOpt);
    parser.addOption(viewOpt);
    parser.addOption(searchOpt);
    parser.addOption(modalOpt);
    parser.addOption(settingsOpt);
    parser.addOption(selectOpt);
    parser.addOption(heightOpt);
    parser.addOption(noTrayOpt);
    parser.addOption(allowMultipleOpt);
    parser.addOption(checkUpdateOpt);
    parser.process(app);

    if (parser.isSet(checkUpdateOpt)) {
        UpdateManager updater(QStringLiteral(MYDESK_VERSION));
        QObject::connect(&updater, &UpdateManager::checkCompleted, &app,
                         [&](bool updateAvailable, bool, const QString &message) {
                             writeStdoutLine(QStringLiteral("updateAvailable=%1 latest=%2 message=%3")
                                                 .arg(updateAvailable ? 1 : 0)
                                                 .arg(updater.release().version, message));
                             QCoreApplication::exit(updater.state() == UpdateManager::State::Error ? 1 : 0);
                         });
        QTimer::singleShot(45000, &app, [&]() {
            writeStdoutLine(QStringLiteral("update check timed out"));
            QCoreApplication::exit(2);
        });
        updater.checkForUpdates(true);
        return app.exec();
    }

    const bool captureMode = parser.isSet(screenshotOpt);
    const bool enableTray = !parser.isSet(noTrayOpt) && !captureMode;
    const QString configPath = parser.isSet(configOpt) ? parser.value(configOpt) : Backend::defaultConfigPath();

    app.setQuitOnLastWindowClosed(!enableTray);

    // Single instance via a named mutex. A second launch asks the existing instance to
    // surface its window (including tray-hidden / top-docked states) and exits immediately.
    HANDLE instanceMutex = nullptr;
    if (!captureMode && !parser.isSet(allowMultipleOpt)) {
        instanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\MyDeskSingleInstance-v1");
        if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = nullptr;
            // If launched by rapid double-click, allow the first instance a moment to create its HWND.
            for (int i = 0; i < 20 && !existing; ++i) {
                existing = FindWindowW(nullptr, L"MyDesk \u00b7 \u684c\u9762\u62bd\u5c49");
                if (!existing) Sleep(50);
            }
            if (existing) {
                const UINT activateMsg = RegisterWindowMessageW(L"MyDesk_ActivateExistingInstance_v1");
                DWORD_PTR result = 0;
                const LRESULT sent = SendMessageTimeoutW(existing, activateMsg, 0, 0,
                                                         SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &result);
                if (!sent) {
                    ShowWindow(existing, IsIconic(existing) ? SW_RESTORE : SW_SHOW);
                    SetForegroundWindow(existing);
                }
            }
            CloseHandle(instanceMutex);
            return 0;
        }
    }

    // A second instance exits through the single-instance branch and restores priority via RAII.
    MainWindow window(configPath, enableTray, nullptr, !captureMode, !captureMode);

    if (captureMode && parser.isSet(heightOpt)) {
        bool ok = false;
        const int customHeight = parser.value(heightOpt).toInt(&ok);
        if (ok) window.setCardSize(window.width(), qBound(560, customHeight, 920));
    }

    window.show();
    if (!captureMode) window.startAutoUpdateChecks();

    if (captureMode) {
        priorityGuard.release();
    } else {
        auto *restoreTimer = new QTimer(&app);
        restoreTimer->setInterval(80);
        QObject::connect(restoreTimer, &QTimer::timeout, &app, [&window, &priorityGuard, restoreTimer]() {
            if (window.initialScansComplete()) {
                priorityGuard.release();
                restoreTimer->stop();
                restoreTimer->deleteLater();
            }
        });
        restoreTimer->start();
        // Hard safety net: never keep elevated priority longer than 8 seconds.
        QTimer::singleShot(8000, &app, [&priorityGuard]() { priorityGuard.release(); });
    }

    if (captureMode) {
        if (parser.isSet(viewOpt)) {
            window.devSetViewMode(parser.value(viewOpt).toLower() == QStringLiteral("grid") ? ViewMode::Grid : ViewMode::List);
        }
        if (parser.isSet(searchOpt)) {
            window.devSetSearch(parser.value(searchOpt));
        }
        if (parser.isSet(selectOpt)) {
            window.devSelectAppByName(parser.value(selectOpt));
        }
        if (parser.isSet(modalOpt)) {
            window.devOpenAddGroup();
        }
        if (parser.isSet(settingsOpt)) {
            window.devOpenSettings();
        }

        const QString output = parser.value(screenshotOpt);
        QTimer::singleShot(450, &app, [&window, output]() {
            QCoreApplication::processEvents();
            const QPixmap shot = window.grab();
            const bool saved = shot.save(output, "PNG");
            if (!saved) std::fprintf(stderr, "Failed to save screenshot: %s\n", output.toUtf8().constData());
            QCoreApplication::exit(saved ? 0 : 1);
        });
    }

    const int result = app.exec();
    if (instanceMutex) CloseHandle(instanceMutex);
    return result;
}
