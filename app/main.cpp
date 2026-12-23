// Qt owns the application entry point. This must precede every header that
// can include SDL, including shortcut and session headers.
#define SDL_MAIN_HANDLED

#include "applogging.h"
#include "appmodes.h"
#include "appbootstrap.h"
#include "backend/inputtestprofile.h"
int runCanvasSelfTest(int argc, char** argv);

#include "backend/diagnostics.h"
#include "backend/hostmanager.h"
#include "backend/browserhost.h"
#include "backend/multisessions.h"
#include "backend/globalshortcut.h"
#include "backend/peermanager.h"
#include "backend/tailscalemanager.h"
#include "backend/sessionworker.h"
#include "backend/singleinstance.h"
#include "backend/sleepmonitor.h"
#include "backend/computermanager.h"
#include "backend/identitymanager.h"
#include "backend/opensslproviders.h"
#include "clipboard/agent.h"
#include "cli/commandlineparser.h"
#include "cli/connectcommand.h"
#include "cli/hostcontrol.h"
#include "cli/hostdaemon.h"
#include "cli/hostsetup.h"
#include "cli/listapps.h"
#include "cli/pair.h"
#include "cli/quitstream.h"
#include "cli/startstream.h"
#include "gui/sessioncanvas.h"
#include "settings/streamingpreferences.h"
#include "streaming/canvasbridge.h"
#include "streaming/session.h"
#include "streaming/shortcutstate.h"
#include "path.h"
#include "version.h"
#ifdef Q_OS_MACOS
#include "backend/mactitlebar.h"
#endif
#ifdef Q_OS_LINUX
#include <QVulkanInstance>
#endif
#if defined(Q_OS_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#define IS_UNSPECIFIED_HANDLE(x) ((x) == INVALID_HANDLE_VALUE || (x) == NULL)
#endif
#include <QApplication>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryFile>
#include <QThreadPool>
#include <QTimer>
#include <QWindow>
#include <SDL.h>
#include <cstdio>

int main(int argc, char *argv[])
{
    DeskPortOpenSsl::pinProviders();
#ifdef Q_OS_LINUX
    // Qt 6.4's Wayland plugin defaults to the unversioned development library.
    // Installed systems and portable packages provide the runtime SONAME.
    if (!qEnvironmentVariableIsSet("QT_VULKAN_LIB"))
        qputenv("QT_VULKAN_LIB", "libvulkan.so.1");
#endif
    if (argc == 2 && QByteArray(argv[1]) == "--canvas-self-test") return runCanvasSelfTest(argc, argv);
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) == "--clipboard-helper") return runClipboardHelper(argc, argv);
    }
    bool isolatedSessionTest = false;
    for (int i = 1; i < argc; ++i) isolatedSessionTest |= QByteArray(argv[i]) == "--host-session-test";
    if (isolatedSessionTest) {
        QFile marker(QDir::currentPath()+"/SESSION_TEST_ONLY");
        if (!marker.open(QIODevice::ReadOnly) || marker.readAll() != "DeskPort isolated session test\n" ||
            !QFile::exists("portable.dat")) {
            fprintf(stderr, "Use scripts/run-isolated-session-host.sh with a disposable test directory.\n");
            return 2;
        }
    }
    SDL_SetMainReady();

    // Set the app version for the QCommandLineParser's showVersion() command
    QCoreApplication::setApplicationVersion(VERSION_STR);

    // Set these here to allow us to use the default QSettings constructor.
    // These also ensure that our cache directory is named correctly. As such,
    // it is critical that these be called before Path::initialize().
    QCoreApplication::setOrganizationName("DeskPort");
    QCoreApplication::setOrganizationDomain("deskport.keithxc.github.io");
    QCoreApplication::setApplicationName(isolatedSessionTest ? "DeskPortSessionTest" : "DeskPort");

    const auto inputTestProfile = InputTestProfile::root();
    if (!inputTestProfile.isEmpty()) {
        if (!InputTestProfile::valid() || !QDir::setCurrent(inputTestProfile)) {
            qCritical() << "Input test profile requires an absolute directory and .deskport-input-test marker";
            return 2;
        }
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, inputTestProfile + "/config");
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, inputTestProfile + "/config");
    }

    QStringList commandArguments;
    for (int i = 0; i < argc; ++i) commandArguments.append(QString::fromLocal8Bit(argv[i]));
    if (!inputTestProfile.isEmpty() &&
        (commandArguments.value(1) == "host" || DeskPortCli::isSetupCommand(commandArguments))) {
        qCritical() << "Input test profiles are client-only";
        return 2;
    }
    if (const auto exitCode = DeskPortApp::runEarlyCliIfRequested(argc, argv, commandArguments)) {
        return *exitCode;
    }

    if (!inputTestProfile.isEmpty()) Path::initialize(true);
    else if (QFile(QDir::currentPath() + "/portable.dat").exists()) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, QDir::currentPath());

        // Initialize paths for portable mode
        Path::initialize(true);
    }
    else {
        // Initialize paths for standard installation
        Path::initialize(false);
    }

    if (commandArguments.value(1) == "host") return DeskPortCli::runHostDaemon(argc, argv);

    // Override the default QML cache directory with the one we chose
    if (qEnvironmentVariableIsEmpty("QML_DISK_CACHE_PATH")) {
        qputenv("QML_DISK_CACHE_PATH", Path::getQmlCacheDir().toUtf8());
    }

#ifdef Q_OS_WIN32
    // Grab the original std handles before we potentially redirect them later
    HANDLE oldConOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE oldConErr = GetStdHandle(STD_ERROR_HANDLE);
#endif

    DeskPortApp::initializeLogging();

    // We keep this at function scope to ensure it stays around while we're running,
    // because the Qt QPA will need to read it. Since the temporary file is only
    // created when open() is called, this doesn't do any harm for other platforms.
    QTemporaryFile eglfsConfigFile("eglfs_override_XXXXXX.conf");
    bool renderLoopOverridden = true;
    if (!DeskPortApp::configureRuntimeEnvironment(eglfsConfigFile, renderLoopOverridden)) {
        return -1;
    }

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    // --version and --help are answered by the command line parser, which only
    // runs once QApplication exists. Qt aborts when it cannot load a platform
    // plugin, so those queries died over SSH. Answer them offscreen instead.
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY") &&
            !qEnvironmentVariableIsSet("DISPLAY")) {
        for (int i = 1; i < argc; i++) {
            const QByteArray argument(argv[i]);
            if (argument == "--version" || argument == "-v" || argument == "--help" || argument == "-h") {
                qputenv("QT_QPA_PLATFORM", "offscreen");
                break;
            }
        }
    }
#endif

    QApplication app(argc, argv);
    Diagnostics::instance().startMaintenance();
    if (isolatedSessionTest) return DeskPortApp::runIsolatedSessionTest(app);
    if (app.arguments().contains("--host-self-test")) return DeskPortApp::runHostSelfTest(app);

#ifndef STEAM_LINK
    // Force use of the KMSDRM backend for SDL when using Qt platform plugins
    // that directly draw to the display without a windowing system.
    if (QGuiApplication::platformName() == "eglfs" || QGuiApplication::platformName() == "linuxfb") {
        qputenv("SDL_VIDEODRIVER", "kmsdrm");
    }
#endif

    // Every worker also subscribes: shell IPC is not the only input safety path.
    ScreenLockMonitor screenLock;
    SleepMonitor sleepMonitor;
    QObject::connect(&screenLock, &ScreenLockMonitor::changed, &app, [](bool locked) {
        if (locked && Session::get()) Session::get()->releaseForClientLock();
    });
    QTimer sleepReleaseTimer;
    QElapsedTimer sleepWait;
    QObject::connect(&sleepReleaseTimer, &QTimer::timeout, &app, [&] {
        if (Session::get() && Session::get()->inputDispatching() && sleepWait.elapsed() < 3000) return;
        sleepReleaseTimer.stop(); sleepMonitor.release();
    });
    // Cancel the old deadline on wake; it must never close the newly acquired
    // awake inhibitor or interfere with a subsequent quick suspend.
    QObject::connect(&sleepMonitor, &SleepMonitor::resumed, &sleepReleaseTimer, &QTimer::stop);
    QObject::connect(&sleepMonitor, &SleepMonitor::sleeping, &app, [&] {
        if (Session::get()) Session::get()->endForSystemSleep();
        sleepWait.start(); sleepReleaseTimer.start(20);
    });
    if (app.arguments().value(1) == "--session-worker") {
        const auto endpoint = qEnvironmentVariable("DESKPORT_SESSION_ENDPOINT");
        const auto token = qEnvironmentVariable("DESKPORT_SESSION_TOKEN");
        CanvasBridge::setVideoTransport(qEnvironmentVariable("DESKPORT_VIDEO_ENDPOINT"), token);
        qunsetenv("DESKPORT_SESSION_ENDPOINT"); qunsetenv("DESKPORT_SESSION_TOKEN");
        if (endpoint.isEmpty() || token.isEmpty() || app.arguments().size() != 4) return 2;
        app.setQuitOnLastWindowClosed(false);
        SessionWorker worker(endpoint, token, app.arguments().at(2), app.arguments().at(3));
        return worker.run();
    }

    GlobalCommandLineParser parser;
    GlobalCommandLineParser::ParseResult commandLineParserResult = parser.parse([&app] { auto args = app.arguments(); args.removeAll("--background"); args.removeAll("--share"); args.removeAll("--no-host-autostart"); args.removeAll("--no-web-server"); return args; }());
    SingleInstance instance;
    bool pendingActivation = false;
    instance.activate = [&] { pendingActivation = true; };
    if ((commandLineParserResult == GlobalCommandLineParser::NormalStartRequested ||
         commandLineParserResult == GlobalCommandLineParser::StreamRequested) && !instance.start(inputTestProfile, !app.arguments().contains("--background"))) {
        if (!instance.delivered) qWarning() << "DeskPort is already starting or its activation endpoint is unavailable";
        return instance.delivered ? 0 : 1;
    }
    switch (commandLineParserResult) {
    case GlobalCommandLineParser::ListRequested:
        // Don't log to the console since it will jumble the command output
        DeskPortApp::setSuppressVerboseOutput(true);
#ifdef Q_OS_WIN32
        // If we don't have stdout or stderr handles (which will normally be the case
        // since we're a /SUBSYSTEM:WINDOWS app), attach to our parent console and use
        // that for stdout and stderr.
        //
        // If we do have stdout or stderr handles, that means the user has used standard
        // handle redirection. In that case, we don't want to override those handles.
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            // If we didn't have an old stdout/stderr handle, use the new CONOUT$ handle
            if (IS_UNSPECIFIED_HANDLE(oldConOut)) {
                freopen("CONOUT$", "w", stdout);
                setvbuf(stdout, NULL, _IONBF, 0);
            }
            if (IS_UNSPECIFIED_HANDLE(oldConErr)) {
                freopen("CONOUT$", "w", stderr);
                setvbuf(stderr, NULL, _IONBF, 0);
            }
        }
#endif
        break;
    default:
        break;
    }

    int systemPropertiesType = 0;
    DeskPortApp::configurePlatformAndQmlTypes(app, systemPropertiesType);

    MultiSessions* multiSessions = nullptr;
    HostManager hostManager(nullptr, inputTestProfile.isEmpty() ? QString() : inputTestProfile + "/data/host");
#ifdef Q_OS_WIN
    DeskPortApp::installWindowsShutdownFilter(app, hostManager);
#endif
    const bool resident = commandLineParserResult == GlobalCommandLineParser::NormalStartRequested;
    hostManager.setResident(resident);
    if (resident) app.setQuitOnLastWindowClosed(false);
    QObject::connect(&hostManager, &HostManager::fullscreenRequested, &app, [&] {
        if (multiSessions && multiSessions->busy()) { multiSessions->fullscreen(); return; }
        if (Session::get()) {
            SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = DeskPortFullscreen;
            SDL_PushEvent(&event);
        }
    });
    QObject::connect(&hostManager, &HostManager::reconnectRequested, &app, [&] {
        if (multiSessions && multiSessions->busy()) { multiSessions->reconnect(multiSessions->selectedId()); return; }
        if (Session::get()) Session::get()->requestReconnect();
    });
    QObject::connect(&hostManager, &HostManager::disconnectRequested, &app, [&] {
        if (multiSessions && multiSessions->busy()) { multiSessions->disconnectSession(multiSessions->selectedId()); return; }
        if (Session::get()) {
            Session::get()->cancelRecovery();
            SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = DeskPortEndSession;
            SDL_PushEvent(&event);
        }
    });
    QObject::connect(&hostManager, &HostManager::exitRequested, &app, [&] {
        if (multiSessions) multiSessions->shutdown();
        auto timer = new QTimer(&app);
        QObject::connect(timer, &QTimer::timeout, &app, [timer, &hostManager, &multiSessions] {
            if (Session::get()) {
                Session::get()->cancelRecovery();
                SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = DeskPortEndSession;
                SDL_PushEvent(&event);
            }
            // Keep Qt and the tray alive while both independent owners drain.
            // Their destructors should not be the normal shutdown mechanism.
            if (!SessionLifetime::busy() && !hostManager.running() && (!multiSessions || !multiSessions->busy())) {
                timer->stop(); timer->deleteLater(); hostManager.completeExit();
            }
        });
        timer->start(50);
    });
    DeskPortApp::installUnixTerminationHandler(app, hostManager);
    PeerManager peerManager(&hostManager, IdentityManager::get()->getCertificate(), IdentityManager::get()->getPrivateKey(),
        inputTestProfile.isEmpty() ? QString() : inputTestProfile + "/data/binding", 48991, QHostAddress::AnyIPv4,
        inputTestProfile.isEmpty() ? PeerManager::Mode::PlatformDefault : PeerManager::Mode::ClientOnly);
    DeskPortCli::ControlServer controlServer(&hostManager, &peerManager, nullptr, inputTestProfile);
    BrowserHost browserHost(&hostManager, nullptr, inputTestProfile.isEmpty() ? QString() : inputTestProfile + "/data/browser");
    if (resident && inputTestProfile.isEmpty() && !app.arguments().contains("--no-web-server")) browserHost.start();
    controlServer.setBrowserInfo([&browserHost] { return browserHost.localInfo(); });
    controlServer.setBrowserAuthenticator([&browserHost] { return browserHost.listening() ? browserHost.authenticatorUri() : QString(); }, [&browserHost] { return browserHost.resetAuthenticator(); });
    controlServer.setBrowserPairings([&browserHost] { return QJsonArray::fromVariantList(browserHost.pairedBrowsers()); }, [&browserHost](const QString& id) { return browserHost.revokeBrowser(id); });
    if (resident && !controlServer.listen()) qWarning() << "Cannot open the local CLI endpoint:" << controlServer.errorString();
    qmlRegisterType<SessionCanvas>("DeskPort.Canvas", 1, 0, "SessionCanvas");
    MultiSessions managedSessions(&peerManager, IdentityManager::get()->getCertificate(), IdentityManager::get()->getPrivateKey());
    managedSessions.setHostSnapshotProvider([](const QString& id, const QString& address, const QString& appName) {
        auto* cm = ComputerManager::primary();
        return cm ? cm->sessionSnapshotForHost(id, address, appName) : QJsonObject{};
    });
    controlServer.setWindowOpener([&managedSessions](const QString& id, const QString& name, const QString& addr) { managedSessions.open(id, name, addr); return true; });
    GlobalShortcut globalShortcut;
    QObject::connect(&globalShortcut, &GlobalShortcut::fallbackAvailabilityChanged, &managedSessions, [&managedSessions, &globalShortcut](bool enabled) {
        ShortcutState::configure(enabled, globalShortcut.sequence());
        managedSessions.setShortcutEnabled(enabled, globalShortcut.sequence());
    });
    QObject::connect(&managedSessions, &MultiSessions::shortcutRequested, &globalShortcut, &GlobalShortcut::fallbackActivated);
    multiSessions = &managedSessions;
    auto lifecycleChanged = [&] {
        managedSessions.setLifecycleBlocked(SleepMonitor::asleep(), ScreenLockMonitor::locked());
    };
    QObject::connect(&sleepMonitor, &SleepMonitor::sleeping, &managedSessions, lifecycleChanged);
    QObject::connect(&sleepMonitor, &SleepMonitor::resumed, &managedSessions, lifecycleChanged);
    QObject::connect(&screenLock, &ScreenLockMonitor::changed, &managedSessions, lifecycleChanged);
    lifecycleChanged();
    QObject::connect(&Diagnostics::instance(), &Diagnostics::changed, &managedSessions, [&managedSessions] {
        managedSessions.setDiagnosticsEnabled(Diagnostics::instance().enabled());
    });
    QObject::connect(&managedSessions, &MultiSessions::changed, &hostManager, [&] { hostManager.updateSessionMenu(managedSessions.sessions()); });
    QObject::connect(&hostManager, &HostManager::sessionSelected, &managedSessions, &MultiSessions::select);
    QObject::connect(&hostManager, &HostManager::sessionDisconnectRequested, &managedSessions, &MultiSessions::disconnectSession);
    QObject::connect(&hostManager, &HostManager::sessionReconnectRequested, &managedSessions, &MultiSessions::reconnect);
    {
        auto* preferences = StreamingPreferences::get();
        QObject::connect(&hostManager, &HostManager::streamTitleBarToggled, preferences, [preferences](bool hidden) {
            if (preferences->hideStreamTitleBar == hidden) return;
            preferences->hideStreamTitleBar = hidden;
            preferences->save();
            emit preferences->hideStreamTitleBarChanged();
        });
        QObject::connect(preferences, &StreamingPreferences::hideStreamTitleBarChanged, &hostManager, [&hostManager, preferences] {
            hostManager.setStreamTitleBarHidden(preferences->hideStreamTitleBar);
        });
        hostManager.setStreamTitleBarHidden(preferences->hideStreamTitleBar);

        QObject::connect(&hostManager, &HostManager::streamingModeSelected, preferences, [preferences, &managedSessions](int mode) {
            const int normalized = (mode == StreamingPreferences::SM_GAME || mode == StreamingPreferences::SM_DATA_SAVER)
                ? mode : StreamingPreferences::SM_STANDARD;
            if (preferences->getStreamingMode() == normalized) return;
            preferences->setStreamingModeProperty(normalized);
            preferences->save();
            if (managedSessions.busy()) managedSessions.setStreamingModeAll(normalized);
        });
        QObject::connect(preferences, &StreamingPreferences::streamingModeChanged, &hostManager, [&hostManager, preferences] {
            hostManager.setStreamingMode(preferences->getStreamingMode());
        });
        QObject::connect(&hostManager, &HostManager::trayMenuAboutToShow, preferences, [&hostManager, preferences] {
            hostManager.setStreamingMode(preferences->getStreamingMode());
        });
        hostManager.setStreamingMode(preferences->getStreamingMode());
    }
    QObject::connect(&hostManager, &HostManager::trayMenuAboutToShow, &managedSessions, [&] { hostManager.updateSessionMenu(managedSessions.sessions()); });
    QObject::connect(&peerManager, &PeerManager::deviceRemovalFinished, &managedSessions, [&managedSessions](QString id, bool success) {
        if (success) managedSessions.disconnectSession(id.toLower());
    });
    if (app.arguments().contains("--share")) {
        QTimer::singleShot(0, &hostManager, [&hostManager] { hostManager.start(2560, 1440); });
    }
    // Record stalls independently of transport state; never record UI contents.
    QTimer uiHeartbeat;
    QElapsedTimer uiTick; uiTick.start();
    QObject::connect(&uiHeartbeat, &QTimer::timeout, &app, [&uiTick] {
        const auto elapsed = uiTick.restart();
        if (elapsed > 350)
            qInfo("DeskPort navigation stage=event-loop-delay duration_ms=%lld", static_cast<long long>(elapsed));
    });
    uiHeartbeat.start(100);
    QQmlApplicationEngine engine;
    const auto showDevices = DeskPortApp::wireShellWindowNavigation(
        app, engine, hostManager, managedSessions, globalShortcut, instance, pendingActivation);
    engine.rootContext()->setContextProperty("globalShortcut", &globalShortcut);
#ifdef Q_OS_DARWIN
    MacTitleBar macTitleBar;
#endif
    engine.rootContext()->setContextProperty("diagnostics", &Diagnostics::instance());
    engine.rootContext()->setContextProperty("hostManager", &hostManager);
    engine.rootContext()->setContextProperty("browserHost", &browserHost);
    engine.rootContext()->setContextProperty("peerManager", &peerManager);
    TailscaleManager tailscaleManager(&app);
    auto syncTsHost = [&tailscaleManager, &hostManager, &peerManager]() {
        tailscaleManager.syncHostListeners(hostManager.running(), hostManager.basePort(), peerManager.port());
    };
    QObject::connect(&hostManager, &HostManager::changed, &tailscaleManager, syncTsHost);
    QObject::connect(&peerManager, &PeerManager::changed, &tailscaleManager, syncTsHost);
    if (inputTestProfile.isEmpty()) {
        tailscaleManager.bootstrap();
        syncTsHost();
    }
    engine.rootContext()->setContextProperty("tailscaleManager", &tailscaleManager);
    const bool showAfterRestart = QSettings().value("ui/showAfterRestart", false).toBool();
    QSettings().remove("ui/showAfterRestart");
    engine.rootContext()->setContextProperty("startInBackground", app.arguments().contains("--background") && !showAfterRestart);
    engine.rootContext()->setContextProperty("startSharingPage", app.arguments().contains("--share"));
    QString initialView;
    bool hasGUI = true;

    switch (commandLineParserResult) {
    case GlobalCommandLineParser::NormalStartRequested:
        initialView = "qrc:/gui/PcView.qml";
#ifdef Q_OS_LINUX
        if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
            if (QGuiApplication::platformName().startsWith("wayland")) {
                // Old Qt retains a stale Vulkan surface after hiding a Quick
                // window. The video child owns its own Vulkan instance and
                // remap handling; keep the shell on OpenGL on these versions.
                QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
            } else
#endif
            {
                // Keep Devices and connection errors available without an ICD.
                QVulkanInstance probe;
                if (probe.create()) QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
                else qWarning() << "Vulkan is unavailable; using the default shell graphics backend";
            }
        }
#endif
        // No Qt Quick window exists before this point.
        if (!renderLoopOverridden) qunsetenv("QSG_RENDER_LOOP");
        break;
    case GlobalCommandLineParser::StreamRequested:
        {
            initialView = "qrc:/gui/CliStartStreamSegue.qml";
            StreamingPreferences* preferences = StreamingPreferences::get();
            StreamCommandLineParser streamParser;
            streamParser.parse(app.arguments(), preferences);
            QString host    = streamParser.getHost();
            QString appName = streamParser.getAppName();
            auto launcher   = new CliStartStream::Launcher(host, appName, preferences, &app);
            engine.rootContext()->setContextProperty("launcher", launcher);
            break;
        }
    case GlobalCommandLineParser::QuitRequested:
        {
            initialView = "qrc:/gui/CliQuitStreamSegue.qml";
            QuitCommandLineParser quitParser;
            quitParser.parse(app.arguments());
            auto launcher = new CliQuitStream::Launcher(quitParser.getHost(), &app);
            engine.rootContext()->setContextProperty("launcher", launcher);
            break;
        }
    case GlobalCommandLineParser::PairRequested:
        {
            initialView = "qrc:/gui/CliPair.qml";
            PairCommandLineParser pairParser;
            pairParser.parse(app.arguments());
            auto launcher = new CliPair::Launcher(pairParser.getHost(), pairParser.getPredefinedPin(), &app);
            engine.rootContext()->setContextProperty("launcher", launcher);
            break;
        }
    case GlobalCommandLineParser::ListRequested:
        {
            ListCommandLineParser listParser;
            listParser.parse(app.arguments());
            auto launcher = new CliListApps::Launcher(listParser.getHost(), listParser, &app);
            launcher->execute(new ComputerManager(StreamingPreferences::get()));
            hasGUI = false;
            break;
        }
    }

    if (hasGUI) {
        engine.rootContext()->setContextProperty("initialView", initialView);

        // Load the main.qml file
        engine.load(QUrl(QStringLiteral("qrc:/gui/main.qml")));
        if (engine.rootObjects().isEmpty())
            return -1;
        managedSessions.setCanvasWindow(qobject_cast<QWindow*>(engine.rootObjects().first()));
#ifdef Q_OS_WIN
        DeskPortApp::attachWindowsTitleBar(qobject_cast<QWindow*>(engine.rootObjects().first()), engine, systemPropertiesType);
#endif
#ifdef Q_OS_DARWIN
        macTitleBar.attach(qobject_cast<QQuickWindow*>(engine.rootObjects().first()));
        QObject::connect(&managedSessions, &MultiSessions::changed, &macTitleBar, [&] {
            macTitleBar.setCanvasVisible(managedSessions.canvasVisible());
        });
        macTitleBar.setCanvasVisible(managedSessions.canvasVisible());
        auto* titleBarPreferences = StreamingPreferences::get();
        QObject::connect(titleBarPreferences, &StreamingPreferences::hideStreamTitleBarChanged, &macTitleBar, [&, titleBarPreferences] {
            macTitleBar.setStreamTitleBarHidden(titleBarPreferences->hideStreamTitleBar);
        });
        macTitleBar.setStreamTitleBarHidden(titleBarPreferences->hideStreamTitleBar);
#endif
        if (pendingActivation) showDevices();
    }

    if (resident) {
        auto* preferences = StreamingPreferences::get();
        QObject::connect(preferences, &StreamingPreferences::globalShortcutSequenceChanged,
                         &globalShortcut, [preferences, &globalShortcut] {
            globalShortcut.setSequence(preferences->globalShortcutSequence);
        });
        QObject::connect(preferences, &StreamingPreferences::globalShortcutEnabledChanged,
                         &globalShortcut, [preferences, &globalShortcut] {
            globalShortcut.setEnabled(preferences->globalShortcutEnabled);
        });
        globalShortcut.setSequence(preferences->globalShortcutSequence);
        globalShortcut.setEnabled(preferences->globalShortcutEnabled);
        QTimer::singleShot(0, &globalShortcut, &GlobalShortcut::start);
    }
    int err = app.exec();

    if (hostManager.restarting()) DeskPortApp::relaunchAfterExit();

    // Give worker tasks time to properly exit. Fixes PendingQuitTask
    // sometimes freezing and blocking process exit.
    QThreadPool::globalInstance()->waitForDone(30000);

#ifdef Q_OS_WIN32
    // Without an explicit flush, console redirection for the list command
    // doesn't work reliably (sometimes the target file contains no text).
    fflush(stderr);
    fflush(stdout);
#endif

    return err;
}
