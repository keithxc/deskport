// Standalone CLI, self-test, relaunch and OS lifecycle handlers for DeskPort.
// Moved unchanged from main.cpp.
#include "appmodes.h"
#include "backend/browserhost.h"
#include "backend/hostmanager.h"
#include "backend/peermanager.h"
#include "backend/systemproperties.h"
#include "cli/commandlineparser.h"
#include "cli/connectcommand.h"
#include "cli/hostcontrol.h"
#include "cli/hostsetup.h"
#include "mcp/mcpcommand.h"
#include "settings/streamingpreferences.h"
#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QCoreApplication>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QPushButton>
#include <QQmlApplicationEngine>
#include <QSocketNotifier>
#include <QSslCertificate>
#include <QSslKey>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <cstdio>
#ifdef Q_OS_LINUX
#include "backend/serviceconfig.h"
#endif
#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#endif
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <dwmapi.h>
#endif

namespace {
#ifdef Q_OS_UNIX
static int s_TerminationSocket[2] = {-1, -1};
static void forwardTerminationSignal(int)
{
    const char byte = 1;
    (void)!write(s_TerminationSocket[1], &byte, 1);
}
#endif
#ifdef Q_OS_WIN
// A resident window may treat ordinary close/quit as hide. Restart Manager's
// confirmed shutdown must instead take the same cleanup path as tray Quit.
class WindowsInstallShutdown final : public QAbstractNativeEventFilter {
public:
    explicit WindowsInstallShutdown(HostManager& host) : m_Host(host) {}
    bool nativeEventFilter(const QByteArray&, void* message, qintptr* result) override {
        auto msg = static_cast<MSG*>(message);
        if (!(msg->lParam & ENDSESSION_CLOSEAPP)) return false;
        if (msg->message == WM_QUERYENDSESSION) {
            *result = TRUE;
            return true;
        }
        if (msg->message == WM_ENDSESSION) {
            if (msg->wParam) m_Host.requestExit();
            *result = 0;
            return true;
        }
        return false;
    }
private:
    HostManager& m_Host;
};

// Windows defaults every Win32 title bar to light colors for compatibility.
// DWMWA_USE_IMMERSIVE_DARK_MODE is documented by Microsoft as attribute 20;
// older SDK headers may omit the enum, while DwmSetWindowAttribute simply
// rejects it on unsupported Windows versions.
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
static void updateWindowsTitleBar(QWindow* window, bool dark)
{
    if (!window) return;
    const BOOL value = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(window->winId()),
                          DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value));
}
#endif
}

namespace DeskPortApp {
std::optional<int> runEarlyCliIfRequested(int argc, char** argv, const QStringList& commandArguments)
{
    const bool basicQuery = argc == 2 && (commandArguments[1] == "--version" || commandArguments[1] == "-v" ||
                                        commandArguments[1] == "--help" || commandArguments[1] == "-h");
    const int optionEnd = commandArguments.indexOf(QStringLiteral("--"));
    const QStringList hostOptions = optionEnd < 0 ? commandArguments : commandArguments.mid(0, optionEnd);
    const bool hostHelp = commandArguments.value(1) == "host" &&
        (hostOptions.contains("--help") || hostOptions.contains("-h"));
    if (basicQuery || hostHelp || DeskPortCli::isControlCommand(commandArguments) ||
        DeskPortCli::isSetupCommand(commandArguments) || DeskPortCli::isConnectCommand(commandArguments) ||
        DeskPortMcp::isMcpCommand(commandArguments)) {
#ifdef Q_OS_WIN
        const HANDLE cliIn = GetStdHandle(STD_INPUT_HANDLE), cliOut = GetStdHandle(STD_OUTPUT_HANDLE), cliErr = GetStdHandle(STD_ERROR_HANDLE);
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            if (!cliIn || cliIn == INVALID_HANDLE_VALUE) freopen("CONIN$", "r", stdin);
            if (!cliOut || cliOut == INVALID_HANDLE_VALUE) freopen("CONOUT$", "w", stdout);
            if (!cliErr || cliErr == INVALID_HANDLE_VALUE) freopen("CONOUT$", "w", stderr);
        }
#endif
        QCoreApplication cli(argc, argv);
        if (hostHelp) {
            fputs("Usage: deskport host run [--mode desktop|seamless] [--no-share] [--no-web-server] [-- application [arguments...]]\n"
                  "Run the Linux host in the foreground without a window.\n"
                  "Desktop is the default and retains the existing full-display behavior.\n"
                  "Seamless is experimental, Linux-only, and currently provides local compositor lifecycle/capture plumbing.\n"
                  "--no-share starts management with sharing disabled.\n"
                  "--no-web-server disables browser HTTPS access for this run.\n"
                  "Desktop Mode requires an existing compositor, capture, input, audio and encoder.\n"
                  "An application after -- is launched only inside the Seamless compositor.\n"
                  "Use deskport doctor to inspect prerequisites.\n", stdout);
            return 0;
        }
        if (DeskPortCli::isControlCommand(commandArguments)) return DeskPortCli::runControlCommand(commandArguments);
        if (DeskPortCli::isSetupCommand(commandArguments)) return DeskPortCli::runSetupCommand(commandArguments);
        if (DeskPortCli::isConnectCommand(commandArguments)) return DeskPortCli::runConnectCommand(commandArguments);
        if (DeskPortMcp::isMcpCommand(commandArguments)) return DeskPortMcp::runMcpCommand(commandArguments);
        GlobalCommandLineParser parser;
        parser.parse(cli.arguments());
        return 0;
    }
    return std::nullopt;
}

int runIsolatedSessionTest(QApplication& app)
{
        QFile certFile("test-cert.pem"), keyFile("test-key.pem");
        if (!certFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly)) return 2;
        const auto cert = certFile.readAll(), key = keyFile.readAll();
        if (QSslCertificate(cert).isNull() || QSslKey(key, QSsl::Rsa).isNull()) return 2;
        QLockFile testLock(QDir::currentPath()+"/session-test.lock");
        if (!testLock.tryLock(0)) return 2;
        HostManager host(nullptr, QDir::currentPath()+"/host");
        const int testBindingPort = qEnvironmentVariableIntValue("DESKPORT_TEST_BINDING_PORT");
        if (testBindingPort && (testBindingPort < 1024 || testBindingPort > 65535)) return 2;
        PeerManager peers(&host, cert, key, QDir::currentPath()+"/binding", quint16(testBindingPort));
        BrowserHost browserHost(&host, nullptr, QDir::currentPath()+"/browser");
        browserHost.start();
        QDialog window;
        window.setWindowTitle("DeskPort temporary session test");
        auto layout = new QVBoxLayout(&window);
        auto status = new QLabel(&window);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto pending = new QLabel(&window);
        pending->setWordWrap(true);
        auto approve = new QPushButton("Approve this device", &window);
        auto reject = new QPushButton("Reject this device", &window);
        auto stop = new QPushButton("Stop temporary host", &window);
        layout->addWidget(status); layout->addWidget(pending);
        layout->addWidget(approve); layout->addWidget(reject); layout->addWidget(stop);
        bool changingTestPort = false;
        auto refresh = [&] {
            if (!testBindingPort && !changingTestPort && host.basePort() != DeskPortNetwork::DefaultBasePort && peers.port() != host.basePort()+2) {
                changingTestPort = true;
                peers.setConnectionPort(host.basePort()+2);
                changingTestPort = false;
            }
            status->setText(QString("Isolated host; extended workspace only; expires after 15 minutes.\nBinding port: %1   Video base port: %2\n%3\n%4")
                            .arg(peers.port()).arg(host.basePort()).arg(host.status(), peers.status()));
            pending->setText(peers.pendingName());
            if (browserHost.listening())
                pending->setText(pending->text() + "\nBrowser: " + browserHost.urls().join("  ") +
                                 "\nAccess code: " + browserHost.accessCode());
            approve->setEnabled(!peers.requestId().isEmpty()); reject->setEnabled(!peers.requestId().isEmpty());
        };
        QObject::connect(&peers, &PeerManager::changed, &window, refresh);
        QObject::connect(&host, &HostManager::changed, &window, refresh);
        QObject::connect(&browserHost, &BrowserHost::changed, &window, refresh);
        QObject::connect(approve, &QPushButton::clicked, &window, [&] { peers.approve(peers.requestId()); });
        QObject::connect(reject, &QPushButton::clicked, &window, [&] { peers.reject(peers.requestId()); });
        QObject::connect(stop, &QPushButton::clicked, &app, &QApplication::quit);
        QObject::connect(&app, &QApplication::aboutToQuit, &host, &HostManager::stop);
        QTimer::singleShot(15 * 60 * 1000, &app, &QApplication::quit);
        app.setQuitOnLastWindowClosed(true);
        refresh(); window.show();
        QTimer::singleShot(0, &host, [&host] { host.start(2560, 1440); });
        return app.exec();
}

int runHostSelfTest(QApplication& app)
{
        QTemporaryDir directory;
        if (!directory.isValid()) return 1;
        HostManager host(nullptr, directory.path());
        if (!host.available()) return 3;
        QNetworkAccessManager network;
        network.setProxy(QNetworkProxy::NoProxy);
        QObject::connect(&host, &HostManager::changed, &app, [&host] {
            fprintf(stderr, "%s\n", qPrintable(host.status()));
        });
        QTimer::singleShot(0, &app, [&host] { host.start(2560, 1440); });
        QTimer::singleShot(8000, &app, [&] {
            if (!host.canPair()) { host.stop(); app.exit(1); return; }
            auto reply = network.get(QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/serverinfo").arg(host.basePort()))));
            QObject::connect(reply, &QNetworkReply::finished, &app, [&, reply] {
                const bool ready = reply->error() == QNetworkReply::NoError && reply->readAll().contains("<hostname>DeskPort</hostname>");
                fprintf(stderr, "%s: bundled host and native virtual display startup\n", ready ? "PASS" : "FAIL");
                host.stop(); app.exit(ready ? 0 : 1); reply->deleteLater();
            });
        });
        QTimer::singleShot(15000, &app, [&] { host.stop(); app.exit(1); });
        return app.exec();
}

void relaunchAfterExit()
{
#ifdef Q_OS_UNIX
    const auto quote = [](const QString& value) -> QString {
        QString quoted = value; quoted.replace("'", "'\\''"); return "'" + quoted + "'";
    };
    QStringList arguments = QCoreApplication::arguments();
    if (!arguments.isEmpty()) arguments.removeFirst();
    QString options;
    for (const QString& argument : arguments) options += " " + quote(argument);

    QString relaunch;
#ifdef Q_OS_MACOS
    const QString label = QStringLiteral("io.github.keithxc.DeskPort");
    // Prefer the login agent, so the new process stays launchd-managed.
    if (QFile::exists(QDir::homePath() + "/Library/LaunchAgents/" + label + ".plist"))
        relaunch = QString("launchctl kickstart gui/%1/%2 || ").arg(getuid()).arg(label);
    const QString bundle = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../..");
    relaunch += "open -n -a " + quote(bundle);
    if (!options.isEmpty()) relaunch += " --args" + options;
#else
    if (QFile::exists(DeskPortService::unitPath()))
        relaunch = "systemctl --user restart io.github.keithxc.DeskPort.service || ";
    relaunch += quote(QCoreApplication::applicationFilePath()) + options;
#endif
    const QString command = QString("while kill -0 %1 2>/dev/null; do sleep 0.2; done; %2")
            .arg(QCoreApplication::applicationPid()).arg(relaunch);
    if (!QProcess::startDetached("/bin/sh", {"-c", command}))
        qCritical() << "Could not schedule the restart";
#elif defined(Q_OS_WIN)
    QStringList arguments{"relaunch", QString::number(QCoreApplication::applicationPid()), QDir::toNativeSeparators(QCoreApplication::applicationFilePath())};
    arguments.append(QCoreApplication::arguments().mid(1));
    if (!QProcess::startDetached(QCoreApplication::applicationDirPath() + "/deskport-maintenance.exe", arguments))
        qCritical() << "Could not schedule the Windows restart";
#else
    QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
#endif
}

void installUnixTerminationHandler(QApplication& app, HostManager& hostManager)
{
#ifdef Q_OS_UNIX
    // Logout, shutdown and `systemctl stop` must end the session and host
    // processes instead of waiting for systemd's SIGKILL.
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, s_TerminationSocket) == 0) {
        auto notifier = new QSocketNotifier(s_TerminationSocket[0], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [&hostManager] {
            char byte;
            (void)!read(s_TerminationSocket[0], &byte, 1);
            qInfo() << "Termination signal received; exiting";
            hostManager.requestExit();
        });
        struct sigaction action {};
        action.sa_handler = forwardTerminationSignal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESTART;
        sigaction(SIGTERM, &action, nullptr);
        sigaction(SIGINT, &action, nullptr);
    }
#else
    Q_UNUSED(app);
    Q_UNUSED(hostManager);
#endif
}
#ifdef Q_OS_WIN
void installWindowsShutdownFilter(QApplication& app, HostManager& hostManager)
{
    auto* filter = new WindowsInstallShutdown(hostManager);
    app.installNativeEventFilter(filter);
    QObject::connect(&app, &QObject::destroyed, [filter] { delete filter; });
}

void attachWindowsTitleBar(QWindow* window, QQmlApplicationEngine& engine, int systemPropertiesType)
{
    if (!window) return;
    auto* preferences = StreamingPreferences::get();
    auto* appearance = engine.singletonInstance<SystemProperties*>(systemPropertiesType);
    const auto applyTitleBar = [window, preferences, appearance] {
        const bool dark = preferences->uiTheme == 2 ||
            (preferences->uiTheme == 0 && appearance->systemDark());
        updateWindowsTitleBar(window, dark);
    };
    QObject::connect(preferences, &StreamingPreferences::uiThemeChanged, window, applyTitleBar);
    QObject::connect(appearance, &SystemProperties::appearanceChanged, window, applyTitleBar);
    QObject::connect(window, &QWindow::visibleChanged, window, applyTitleBar);
    applyTitleBar();
}
#endif
}
