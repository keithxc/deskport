// Runtime environment hints, QML type registration and shell window navigation wiring.
// Moved unchanged from main.cpp.
#include "appbootstrap.h"
#include "backend/autoupdatechecker.h"
#include "backend/computermanager.h"
#include "backend/globalshortcut.h"
#include "backend/hostmanager.h"
#include "backend/identitymanager.h"
#include "backend/multisessions.h"
#include "backend/nvapp.h"
#include "backend/singleinstance.h"
#include "backend/systemproperties.h"
#include "backend/trafficbudget.h"
#include "gui/appmodel.h"
#include "gui/computermodel.h"
#include "gui/manual.h"
#include "gui/sdlgamepadkeynavigation.h"
#include "settings/streamingpreferences.h"
#include "streaming/session.h"
#include "streaming/windowactivation.h"
#include "utils.h"
#ifdef Q_OS_MACOS
#include "backend/macdock.h"
#endif
#if defined(Q_OS_WIN32) && defined(HAVE_ANTIHOOKING)
#include "antihookingprotection.h"
#endif
#if defined(Q_OS_LINUX)
#include <openssl/ssl.h>
#endif
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QMetaObject>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryFile>
#include <QTextStream>
#include <QTimer>
#include <QWindow>
#include <SDL.h>
#include <cstdlib>
#include <memory>

namespace DeskPortApp {
bool configureRuntimeEnvironment(QTemporaryFile& eglfsConfigFile, bool& renderLoopOverridden)
{
#if defined(Q_OS_WIN32) && defined(HAVE_ANTIHOOKING)
    // Force AntiHooking.dll to be statically imported and loaded
    // by ntdll on Win32 platforms by calling a dummy function.
    AntiHookingDummyImport();
#elif defined(Q_OS_LINUX)
    // Force libssl.so to be directly linked to our binary, so
    // linuxdeployqt can find it and include it in our AppImage.
    // QtNetwork will pull it in via dlopen().
    SSL_free(nullptr);
#endif

    // We keep this at function scope to ensure it stays around while we're running,
    // becaue the Qt QPA will need to read it. Since the temporary file is only
    // created when open() is called, this doesn't do any harm for other platforms.

    // Avoid using High DPI on EGLFS. It breaks font rendering.
    // https://bugreports.qt.io/browse/QTBUG-64377
    //
    // NB: We can't use QGuiApplication::platformName() here because it is only
    // set once the QGuiApplication is created, which is too late to enable High DPI :(
    if (WMUtils::isRunningWindowManager()) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        // Enable High DPI support on Qt 5.x. It is always enabled on Qt 6.0
        QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
        // Enable fractional High DPI scaling on Qt 5.14 and later
        QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif
    }
    else {
#ifndef STEAM_LINK
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
            qInfo() << "Unable to detect Wayland or X11, so EGLFS will be used by default. Set QT_QPA_PLATFORM to override this.";
            qputenv("QT_QPA_PLATFORM", "eglfs");

            if (!qEnvironmentVariableIsSet("QT_QPA_EGLFS_ALWAYS_SET_MODE")) {
                qInfo() << "Setting display mode by default. Set QT_QPA_EGLFS_ALWAYS_SET_MODE=0 to override this.";

                // The UI doesn't appear on RetroPie without this option.
                qputenv("QT_QPA_EGLFS_ALWAYS_SET_MODE", "1");
            }

            if (!QFile("/dev/dri").exists()) {
                qWarning() << "Unable to find a KMSDRM display device!";
                qWarning() << "On the Raspberry Pi, you must enable the 'fake KMS' driver in raspi-config to use Moonlight outside of the GUI environment.";
            }
            else if (!qEnvironmentVariableIsSet("QT_QPA_EGLFS_KMS_CONFIG")) {
                // HACK: Remove this when Qt is fixed to properly check for display support before picking a card
                QString cardOverride = WMUtils::getDrmCardOverride();
                if (!cardOverride.isEmpty()) {
                    if (eglfsConfigFile.open()) {
                        qInfo() << "Overriding default Qt EGLFS card selection to" << cardOverride;
                        QTextStream(&eglfsConfigFile) << "{ \"device\": \"" << cardOverride << "\" }";
                        qputenv("QT_QPA_EGLFS_KMS_CONFIG", eglfsConfigFile.fileName().toUtf8());
                    }
                }
            }
        }

        // EGLFS uses OpenGLES 2.0, so we will too. Some embedded platforms may not
        // even have working OpenGL implementations, so GLES is the only option.
        // See https://github.com/moonlight-stream/moonlight-qt/issues/868
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
#endif
    }

#if !defined(Q_PROCESSOR_X86) && defined(SDL_HINT_VIDEO_X11_FORCE_EGL)
    // Some ARM and RISC-V embedded devices don't have working GLX which can cause
    // SDL to fail to find a working OpenGL implementation at all. Let's force EGL
    // on non-x86 platforms, since GLX is deprecated anyway.
    SDL_SetHint(SDL_HINT_VIDEO_X11_FORCE_EGL, "1");
#endif

#ifdef Q_OS_MACOS
    // This avoids using the default keychain for SSL, which may cause
    // password prompts on macOS.
    qputenv("QT_SSL_USE_TEMPORARY_KEYCHAIN", "1");
#endif

#if defined(Q_OS_WIN32) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    if (!qEnvironmentVariableIsSet("QT_OPENGL")) {
        // On Windows, use ANGLE so we don't have to load OpenGL
        // user-mode drivers into our app. OGL drivers (especially Intel)
        // seem to crash Moonlight far more often than DirectX.
        qputenv("QT_OPENGL", "angle");
    }
#endif

#if !defined(Q_OS_WIN32) || QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    // Moonlight requires the non-threaded renderer because we depend
    // on being able to control the render thread by blocking in the
    // main thread (and pumping events from the main thread when needed).
    // That doesn't work with the threaded renderer which causes all
    // sorts of odd behavior depending on the platform.
    //
    // NB: Windows defaults to the "windows" non-threaded render loop on
    // Qt 5 and the threaded render loop on Qt 6.
    //
    // DeskPort: only the command-line stream mode still runs a session inside
    // the Qt UI process. The device shell restores Qt's default below, once the
    // command line is known, so a blocking swap cannot stall its event loop.
    renderLoopOverridden = qEnvironmentVariableIsSet("QSG_RENDER_LOOP");
    if (!renderLoopOverridden) qputenv("QSG_RENDER_LOOP", "basic");
#else
    renderLoopOverridden = true;
#endif

#if defined(Q_OS_DARWIN) && defined(QT_DEBUG)
    // Enable Metal valiation for debug builds
    qputenv("MTL_DEBUG_LAYER", "1");
    qputenv("MTL_SHADER_VALIDATION", "1");
#endif

    // We don't want system proxies to apply to us
    QNetworkProxyFactory::setUseSystemConfiguration(false);

    // Clear any default application proxy
    QNetworkProxy noProxy(QNetworkProxy::NoProxy);
    QNetworkProxy::setApplicationProxy(noProxy);

    // Register custom metatypes for use in signals
    qRegisterMetaType<NvApp>("NvApp");

    // Allow the display to sleep by default. We will manually use SDL_DisableScreenSaver()
    // and SDL_EnableScreenSaver() when appropriate. This hint must be set before
    // initializing the SDL video subsystem to have any effect.
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");

    // We use MMAL to render on Raspberry Pi, so we do not require DRM master.
    SDL_SetHint("SDL_KMSDRM_REQUIRE_DRM_MASTER", "0");

    // Use Direct3D 9Ex to avoid a deadlock caused by the D3D device being reset when
    // the user triggers a UAC prompt. This option controls the software/SDL renderer.
    // The DXVA2 renderer uses Direct3D 9Ex itself directly.
    SDL_SetHint("SDL_WINDOWS_USE_D3D9EX", "1");

    // SDL would turn SIGTERM/SIGINT into SDL_QUIT, which only hides a session
    // window and is never read outside one. main() handles them instead.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

    if (SDL_InitSubSystem(SDL_INIT_TIMER) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_TIMER) failed: %s",
                     SDL_GetError());
        return false;
    }

#ifdef STEAM_LINK
    // Steam Link requires that we initialize video before creating our
    // QGuiApplication in order to configure the framebuffer correctly.
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_VIDEO) failed: %s",
                     SDL_GetError());
        return false;
    }
#endif

    // Use atexit() to ensure SDL_Quit() is called. This avoids
    // racing with object destruction where SDL may be used.
    atexit(SDL_Quit);

    // Avoid the default behavior of changing the timer resolution to 1 ms.
    // We don't want this all the time that Moonlight is open. We will set
    // it manually when we start streaming.
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "0");

    // Disable minimize on focus loss by default. Users seem to want this off by default.
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");

    // SDL 2.0.12 changes the default behavior to use the button label rather than the button
    // position as most other software does. Set this back to 0 to stay consistent with prior
    // releases of Moonlight.
    SDL_SetHint("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0");

    // Disable relative mouse scaling to renderer size or logical DPI. We want to send
    // the mouse motion exactly how it was given to us.
    SDL_SetHint("SDL_MOUSE_RELATIVE_SCALING", "0");

    // Set our app name for SDL to use with PulseAudio and PipeWire. This matches what we
    // provide as our app name to libsoundio too. On SDL 2.0.18+, SDL_APP_NAME is also used
    // for screensaver inhibitor reporting.
    SDL_SetHint("SDL_AUDIO_DEVICE_APP_NAME", "DeskPort");
    SDL_SetHint("SDL_APP_NAME", "DeskPort");

    // We handle capturing the mouse ourselves when it leaves the window, so we don't need
    // SDL doing it for us behind our backs.
    SDL_SetHint("SDL_MOUSE_AUTO_CAPTURE", "0");

    // SDL will try to lock the mouse cursor on Wayland if it's not visible in order to
    // support applications that assume they can warp the cursor (which isn't possible
    // on Wayland). We don't want this behavior because it interferes with seamless mouse
    // mode when toggling between windowed and fullscreen modes by unexpectedly locking
    // the mouse cursor.
    SDL_SetHint("SDL_VIDEO_WAYLAND_EMULATE_MOUSE_WARP", "0");

#ifdef QT_DEBUG
    // Allow thread naming using exceptions on debug builds. SDL doesn't use SEH
    // when throwing the exceptions, so we don't enable it for release builds out
    // of caution.
    SDL_SetHint(SDL_HINT_WINDOWS_DISABLE_THREAD_NAMING, "0");
#endif
    return true;
}

void configurePlatformAndQmlTypes(QApplication& app, int& systemPropertiesType)
{
    Q_UNUSED(systemPropertiesType);
    SDL_version compileVersion;
    SDL_VERSION(&compileVersion);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Compiled with SDL %d.%d.%d",
                compileVersion.major, compileVersion.minor, compileVersion.patch);

    SDL_version runtimeVersion;
    SDL_GetVersion(&runtimeVersion);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Running with SDL %d.%d.%d",
                runtimeVersion.major, runtimeVersion.minor, runtimeVersion.patch);

    // Apply the initial translation based on user preference
    StreamingPreferences::get()->retranslate();

    // Trickily declare the translation for dialog buttons
    QCoreApplication::translate("QPlatformTheme", "&Yes");
    QCoreApplication::translate("QPlatformTheme", "&No");
    QCoreApplication::translate("QPlatformTheme", "OK");
    QCoreApplication::translate("QPlatformTheme", "Help");
    QCoreApplication::translate("QPlatformTheme", "Cancel");

    // After the QGuiApplication is created, the platform stuff will be initialized
    // and we can set the SDL video driver to match Qt.
    if (WMUtils::isRunningWayland() && QGuiApplication::platformName() == "xcb") {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Detected XWayland. This will probably break hardware decoding! Try running with QT_QPA_PLATFORM=wayland or switch to X11.");
        qputenv("SDL_VIDEODRIVER", "x11");
    }
    else if (QGuiApplication::platformName().startsWith("wayland")) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Detected Wayland");
        qputenv("SDL_VIDEODRIVER", "wayland");
    }

#ifdef STEAM_LINK
    // Qt 5.9 from the Steam Link SDK is not able to load any fonts
    // since the Steam Link doesn't include any of the ones it looks
    // for. We know it has NotoSans so we will explicitly ask for that.
    if (app.font().family().isEmpty()) {
        qWarning() << "SL HACK: No default font - using NotoSans";

        QFont fon("NotoSans");
        app.setFont(fon);
    }

    // Move the mouse to the bottom right so it's invisible when using
    // gamepad-only navigation.
    QCursor().setPos(0xFFFF, 0xFFFF);
#elif !SDL_VERSION_ATLEAST(2, 0, 11) && defined(Q_OS_LINUX) && (defined(__arm__) || defined(__aarch64__))
    if (qgetenv("SDL_VIDEO_GL_DRIVER").isEmpty() && QGuiApplication::platformName() == "eglfs") {
        // Look for Raspberry Pi GLES libraries. SDL 2.0.10 and earlier needs some help finding
        // the correct libraries for the KMSDRM backend if not compiled with the RPI backend enabled.
        if (SDL_LoadObject("libbrcmGLESv2.so") != nullptr) {
            qputenv("SDL_VIDEO_GL_DRIVER", "libbrcmGLESv2.so");
        }
        else if (SDL_LoadObject("/opt/vc/lib/libbrcmGLESv2.so") != nullptr) {
            qputenv("SDL_VIDEO_GL_DRIVER", "/opt/vc/lib/libbrcmGLESv2.so");
        }
    }
#endif

#ifndef Q_OS_DARWIN
    // Keep the native layered macOS icon and its system-selected appearance.
    app.setWindowIcon(QIcon(":/res/deskport.svg"));
#endif
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    // Every icon is a bundled resource. Qt Quick still consults the desktop
    // icon theme for each icon load and recolor; on NixOS/KDE that is ~90
    // XDG data directories, which made a theme switch block for seconds.
    // A non-empty list keeps Qt from restoring the system defaults.
    QIcon::setThemeSearchPaths({QStringLiteral(":/icons")});
    QIcon::setFallbackSearchPaths({QStringLiteral(":/icons")});
#endif

    // This is necessary to show our icon correctly on Wayland
    app.setDesktopFileName("io.github.keithxc.DeskPort");
    qputenv("SDL_VIDEO_WAYLAND_WMCLASS", "io.github.keithxc.DeskPort");
    qputenv("SDL_VIDEO_X11_WMCLASS", "io.github.keithxc.DeskPort");

    // Register our C++ types for QML
    qmlRegisterType<ComputerModel>("ComputerModel", 1, 0, "ComputerModel");
    qmlRegisterType<AppModel>("AppModel", 1, 0, "AppModel");
    qmlRegisterUncreatableType<Session>("Session", 1, 0, "Session", "Session cannot be created from QML");
    qmlRegisterSingletonType<ComputerManager>("ComputerManager", 1, 0,
                                              "ComputerManager",
                                              [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                  auto* manager = new ComputerManager(StreamingPreferences::get(qmlEngine));
                                                  ComputerManager::setPrimary(manager);
                                                  return manager;
                                              });
    qmlRegisterSingletonType<AutoUpdateChecker>("AutoUpdateChecker", 1, 0,
                                                "AutoUpdateChecker",
                                                [](QQmlEngine*, QJSEngine*) -> QObject* {
                                                    return new AutoUpdateChecker();
                                                });
    qmlRegisterSingletonType<Manual>("Manual", 1, 0, "Manual",
                                     [](QQmlEngine*, QJSEngine*) -> QObject* { return new Manual(); });
#ifdef Q_OS_WIN
    systemPropertiesType =
#endif
    qmlRegisterSingletonType<SystemProperties>("SystemProperties", 1, 0,
                                               "SystemProperties",
                                               [](QQmlEngine*, QJSEngine*) -> QObject* {
                                                   return new SystemProperties();
                                               });
    qmlRegisterSingletonType<SdlGamepadKeyNavigation>("SdlGamepadKeyNavigation", 1, 0,
                                                      "SdlGamepadKeyNavigation",
                                                      [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                          return new SdlGamepadKeyNavigation(StreamingPreferences::get(qmlEngine));
                                                      });
    qmlRegisterSingletonType<StreamingPreferences>("StreamingPreferences", 1, 0,
                                                   "StreamingPreferences",
                                                   [](QQmlEngine* qmlEngine, QJSEngine*) -> QObject* {
                                                       return StreamingPreferences::get(qmlEngine);
                                                   });

    // Create the identity manager on the main thread
    IdentityManager::get();

    // We require the Material theme
    QQuickStyle::setStyle("Material");

    // Our icons are styled for a dark theme, so we do not allow the user to override this
    qputenv("QT_QUICK_CONTROLS_MATERIAL_THEME", "Dark");

    // These are defaults that we allow the user to override
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_MATERIAL_ACCENT")) {
        qputenv("QT_QUICK_CONTROLS_MATERIAL_ACCENT", "Purple");
    }
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_MATERIAL_VARIANT")) {
        qputenv("QT_QUICK_CONTROLS_MATERIAL_VARIANT", "Dense");
    }
}

std::function<void()> wireShellWindowNavigation(
    QApplication& app,
    QQmlApplicationEngine& engine,
    HostManager& hostManager,
    MultiSessions& managedSessions,
    GlobalShortcut& globalShortcut,
    SingleInstance& instance,
    bool& pendingActivation)
{
    std::function<void()> showDevices = [&engine, &pendingActivation, &managedSessions] {
        WindowActivation::setPending({});
        managedSessions.showDevices();
        QElapsedTimer presentation;
        presentation.start();
        qInfo("DeskPort navigation stage=devices-request duration_ms=0");
        if (engine.rootObjects().isEmpty()) { pendingActivation = true; return; }
        QMetaObject::invokeMethod(engine.rootObjects().first(), "showDevices");
        if (auto window = qobject_cast<QWindow*>(engine.rootObjects().first())) {
            if (auto quickWindow = qobject_cast<QQuickWindow*>(window)) {
                // A context object makes this a one-shot connection and also
                // cancels it if the window closes without submitting a frame.
                auto frame = new QObject(quickWindow);
                QObject::connect(quickWindow, &QQuickWindow::frameSwapped, frame, [frame, presentation] {
                    qInfo("DeskPort navigation stage=devices-frame duration_ms=%lld", static_cast<long long>(presentation.elapsed()));
                    delete frame;
                }, Qt::QueuedConnection);
                QTimer::singleShot(5000, frame, &QObject::deleteLater);
            }
            if (window->windowState() == Qt::WindowMinimized) window->showNormal();
            else window->setVisible(true);
            window->raise(); window->requestActivate();
#ifdef Q_OS_MACOS
            // Ordering a window front does not activate an accessory application.
            deskPortActivateApplication();
#endif
        }
        qInfo("DeskPort navigation stage=devices-ready duration_ms=%lld", static_cast<long long>(presentation.elapsed()));
        // Window presentation must precede the command to the media owner.
        // The command only releases input and hides video; it never ends a session.
        if (SessionLifetime::busy()) {
            SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = DeskPortShowDevices;
            SDL_PushEvent(&event);
        }
    };
    std::function<void()> recallViewer = [&engine, showDevices, &managedSessions] {
        if (managedSessions.busy() && managedSessions.recall()) return;
        QVariant handled;
        if (!engine.rootObjects().isEmpty())
            QMetaObject::invokeMethod(engine.rootObjects().first(), "prepareViewerRecall", Q_RETURN_ARG(QVariant, handled));
        if (handled.toBool()) {
            if (SessionLifetime::busy()) {
                SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = DeskPortRecallWindow;
                SDL_PushEvent(&event);
            }
            return;
        }
        showDevices();
    };
    QObject::connect(&hostManager, &HostManager::hideRequested, &app, [&engine, &managedSessions] {
        WindowActivation::setPending({});
        if (managedSessions.busy()) managedSessions.showDevices();
        if (Session::get()) {
            SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = DeskPortHideWindow;
            SDL_PushEvent(&event);
        } else if (!engine.rootObjects().isEmpty()) {
            if (auto window = qobject_cast<QWindow*>(engine.rootObjects().first())) window->hide();
        }
    });
    // The tray's left button is the one-action route to the window: it shows the
    // remote desktop when one is connected, otherwise it toggles the device list.
    // A click hides the window only when it is the one in front. A visible
    // window behind other applications is brought forward instead, so a single
    // click always shows it.
    // Clicking a panel icon can take focus from the window just before the
    // click is reported, so a window that was active a moment ago still counts.
    auto frontLeft = std::make_shared<QElapsedTimer>();
    QObject::connect(&app, &QGuiApplication::focusWindowChanged, &app, [frontLeft](QWindow* focus) {
        if (!focus) frontLeft->start();
    });
    const auto windowInFront = [frontLeft](QWindow* window, bool trayClick) {
        if (!window || !window->isVisible() || window->windowState() == Qt::WindowMinimized) return false;
        const auto focus = QGuiApplication::focusWindow();
        if (focus && window->isAncestorOf(focus)) return true;
#ifdef HAS_X11
        if (!trayClick) return WindowActivation::shortcutWindowIsActive(window);
#endif
        return window->isActive() || (trayClick && frontLeft->isValid() && frontLeft->elapsed() < 600);
    };
    auto toggleWindow = [&engine, showDevices, recallViewer, &managedSessions, windowInFront](bool trayClick, const QByteArray& token) {
        auto window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QWindow*>(engine.rootObjects().first());
        const auto prepareQtRecall = [=] {
            if (!trayClick) WindowActivation::prepareShortcutRecall(window, token);
        };
        // Qt raises its own window with the shell's activation token from the
        // environment. An SDL viewer window in this process or in a session
        // worker needs the token handed over explicitly.
        // The retained canvas belongs to this process, including its loading
        // page. A worker cannot report its focus until video is ready, so using
        // that report here makes every connecting-window toggle a recall.
        const bool viewerInFront = managedSessions.canvasEnabled()
            ? managedSessions.canvasVisible() && windowInFront(window, trayClick)
            : managedSessions.viewerInFront(trayClick);
        if (managedSessions.busy() && viewerInFront) {
            // Hiding the viewer releases its input; the sessions stay connected.
            managedSessions.showDevices();
            if (managedSessions.canvasEnabled() && window) window->hide();
        } else if (managedSessions.busy()) {
            // Go straight to the last viewed desktop, never through the device
            // list; the list stays available from the tray menu.
            if (managedSessions.canvasEnabled()) prepareQtRecall();
            managedSessions.setActivationToken(token, !trayClick);
            if (!managedSessions.recall()) {
                managedSessions.setActivationToken({});
                if (!windowInFront(window, trayClick)) { prepareQtRecall(); showDevices(); }
                else window->hide();
            }
        } else if (SessionLifetime::busy() && (!Session::get() || !Session::get()->viewerReady())) {
            WindowActivation::setPending(token, !trayClick);
            prepareQtRecall();
            recallViewer();
        } else if (Session::get()) {
            WindowActivation::setPending(token, !trayClick);
            SDL_Event event {}; event.type = SDL_USEREVENT; event.user.code = trayClick ? DeskPortToggleWindow : DeskPortShortcutToggleWindow;
            SDL_PushEvent(&event);
        } else {
            if (windowInFront(window, trayClick)) window->hide();
            else { prepareQtRecall(); showDevices(); }
        }
        // A token is valid for one activation only; never keep it for a later one.
        qunsetenv("XDG_ACTIVATION_TOKEN");
    };
    QObject::connect(&managedSessions, &MultiSessions::devicesRequested, &engine, [&engine] {
        if (!engine.rootObjects().isEmpty()) QMetaObject::invokeMethod(engine.rootObjects().first(), "presentDevices");
    });
    QObject::connect(&managedSessions, &MultiSessions::viewerShown, &engine, [&engine, &managedSessions] {
        if (!engine.rootObjects().isEmpty()) if(auto window=qobject_cast<QWindow*>(engine.rootObjects().first())) {
            if (!managedSessions.canvasEnabled()) window->hide();
        }
    });
    engine.rootContext()->setContextProperty("sessionManager", &managedSessions);
    // Daily traffic budget: worker sessions report through the shell; an
    // in-process session is sampled here once a second.
    auto& trafficBudget = TrafficBudget::instance();
    engine.rootContext()->setContextProperty("trafficBudget", &trafficBudget);
    QObject::connect(&managedSessions, &MultiSessions::sessionTraffic, &trafficBudget,
                     [&trafficBudget](QString id, double total) { trafficBudget.account(id, qint64(total)); });
    QObject::connect(&managedSessions, &MultiSessions::sessionClosed, &trafficBudget,
                     [&trafficBudget](QString id) { trafficBudget.forget(id); });
    auto* inProcessTraffic = new QTimer(&app);
    QObject::connect(inProcessTraffic, &QTimer::timeout, &trafficBudget, [&trafficBudget] {
        if (auto* session = Session::get()) {
            const auto traffic = session->traffic();
            trafficBudget.account(QStringLiteral("in-process"),
                                  qint64(traffic.value("received").toDouble() + traffic.value("sent").toDouble()));
        }
    });
    inProcessTraffic->start(1000);
    instance.activate = showDevices;
    QObject::connect(&hostManager, &HostManager::openRequested, &app, showDevices);
    QObject::connect(&hostManager, &HostManager::showDevicesRequested, &app, showDevices);
    const auto showOperation = [&engine, showDevices](const QString& text) {
        showDevices();
        if (!engine.rootObjects().isEmpty())
            QMetaObject::invokeMethod(engine.rootObjects().first(), "showOperation", Q_ARG(QVariant, text));
    };
    QObject::connect(&hostManager, &HostManager::operationRequested, &app, showOperation);
    QObject::connect(&hostManager, &HostManager::disconnectRequested, &app, [&engine, showOperation] {
        auto session = Session::get();
        if (!session) return;
        showOperation(QCoreApplication::translate("MainWindow", "Disconnecting…"));
        QObject::connect(session, &Session::transportCleanupFinished, &engine, [&engine] {
            if (!engine.rootObjects().isEmpty())
                QMetaObject::invokeMethod(engine.rootObjects().first(), "finishOperation");
        });
    });
    QObject::connect(&hostManager, &HostManager::viewerRecallRequested, &app, recallViewer);
    QObject::connect(&hostManager, &HostManager::toggleWindowRequested, &app, [toggleWindow] {
        toggleWindow(true, qgetenv("XDG_ACTIVATION_TOKEN"));
    });
    QObject::connect(&globalShortcut, &GlobalShortcut::activated, &app, [toggleWindow](const QByteArray& token) {
        // Qt consumes the token for its own window; SDL workers receive it via IPC.
        if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token);
        toggleWindow(false, token);
    });
    return showDevices;
}
}
