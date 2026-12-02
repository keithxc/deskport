#include "connectcommand.h"

#include "connectkey.h"
#include "controlclient.h"
#include "inviteclient.h"
#include "backend/identitymanager.h"
#include "backend/inputtestprofile.h"
#include "path.h"
#include "terminal/termrenderer.h"
#include "terminal/termsession.h"
#include "terminal/ttyplatform.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostInfo>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QTextStream>
#include <cstdio>

#ifndef Q_OS_WIN
#include <unistd.h>
#else
#define WIN32_LEAN_AND_MEAN
#include <io.h>
#include <windows.h>
#endif

namespace DeskPortCli {
namespace {

bool isStdinInteractive() {
#ifdef Q_OS_WIN
    DWORD mode = 0;
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    return h && h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode);
#else
    return ::isatty(STDIN_FILENO) != 0;
#endif
}

QString readKeyFromStdin() {
    QByteArray line;
    while (line.size() < kMaxConnectKeyBytes + 16) {
        const int c = std::fgetc(stdin);
        if (c == EOF || c == '\n') break;
        if (c != '\r') line.append(char(c));
    }
    return QString::fromUtf8(line).trimmed();
}

void initializeCliPaths() {
    const QString profile = InputTestProfile::root();
    if (!profile.isEmpty()) {
        Path::initialize(true);
    } else if (QFile::exists(QDir::currentPath() + QStringLiteral("/portable.dat"))) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, QDir::currentPath());
        Path::initialize(true);
    } else {
        Path::initialize(false);
    }
}

QString defaultClientName() {
    const QString host = QHostInfo::localHostName().trimmed();
    return host.isEmpty() ? QStringLiteral("DeskPort CLI") : host;
}

int launchNativeWindow(const ResolvedHost& host, const QString& appName, bool dataSaver) {
    QJsonObject response;
    if (!dataSaver && sendControlRequest({QStringLiteral("open-window"), host.hostId, host.name, host.address}, &response)) {
        QTextStream(stdout) << "Opened native DeskPort window for " << host.name << " (" << host.address << ").\n";
        return 0;
    }
    const QString code = response.value(QStringLiteral("code")).toString();
    if (!dataSaver && !code.isEmpty() && code != QStringLiteral("unavailable")) {
        QTextStream(stderr) << response.value(QStringLiteral("error")).toString() << '\n';
        return 1;
    }
    // Launch DeskPort GUI in stream mode directly (supports per-session --data-saver without mutating saved preferences).
    const QString exe = QCoreApplication::applicationFilePath();
    QStringList streamArgs {QStringLiteral("stream")};
    if (dataSaver) streamArgs << QStringLiteral("--data-saver");
    streamArgs << host.address << appName;
    if (!QProcess::startDetached(exe, streamArgs)) {
        QTextStream(stderr) << "Could not launch DeskPort native window.\n";
        return 1;
    }
    QTextStream(stdout) << "Launched DeskPort native window for " << host.name << " (" << host.address << ")"
                        << (dataSaver ? " [data saver]" : "") << ".\n";
    return 0;
}

} // namespace

const char* connectHelpText() {
    return "Usage: deskport connect [KEY | - | HOST] [options]\n"
           "\n"
           "Open a remote desktop directly in your terminal (default) or in a native DeskPort window.\n"
           "\n"
           "Target:\n"
           "  KEY                 Single-use key from `deskport key` (dpk1.* or deskport://bind URI)\n"
           "  -                   Read KEY from stdin (e.g. `ssh host deskport key --raw | deskport connect -`)\n"
           "  HOST                Name, UUID, or address of an already bound DeskPort host\n"
           "\n"
           "Options:\n"
           "  --terminal          Render the remote desktop inside the current terminal (default)\n"
           "  --window            Open the remote desktop in a native DeskPort GUI window instead\n"
           "  --bind-only         Redeem KEY and save device trust without starting video\n"
           "  --key-stdin         Read KEY from stdin without passing it on the command line\n"
           "  --renderer MODE     Terminal graphics backend: auto|kitty-shm|kitty|sixel|halfblock\n"
           "  --fps N             Maximum terminal frame rate (5..60, default 30; 8 with --data-saver)\n"
           "  --data-saver        Low-bandwidth mode (8 fps cadence, capped bitrate, audio off)\n"
           "  --audio             Enable remote audio playback (default)\n"
           "  --no-audio          Disable remote audio playback\n"
           "  --no-resize         Do not resize the remote virtual display to match the terminal\n"
           "  --no-bar            Hide the bottom terminal status bar\n"
           "  --takeover          Take over if another client currently controls the host\n"
           "  --app NAME          Remote application name (default: Desktop)\n"
           "  -y, --yes           Skip interactive confirmation after verifying host TLS fingerprint\n"
           "  -h, --help          Show this help text\n"
           "\n"
           "In-terminal controls:\n"
           "  Ctrl+] Ctrl+]       Disconnect and return to your local shell\n"
           "  Ctrl+] r            Refresh display size / keyframe\n"
           "  Ctrl+] m            Toggle audio mute\n"
           "  Ctrl+] s            Toggle data saver mode (low bandwidth)\n"
           "  Ctrl+] b            Toggle bottom status bar\n"
           "  Ctrl+] ]            Send literal Ctrl+] to the remote desktop\n";
}

bool isConnectCommand(const QStringList& arguments) {
    return arguments.size() > 1 && arguments[1] == QStringLiteral("connect");
}

int runConnectCommand(const QStringList& arguments) {
    QString target;
    bool useWindow = false;
    bool bindOnly = false;
    bool keyFromStdin = false;
    bool autoConfirm = false;
    DeskPortTerm::TerminalSessionOptions opts;

    for (int i = 2; i < arguments.size(); ++i) {
        const QString& arg = arguments.at(i);
        if (arg == QStringLiteral("-h") || arg == QStringLiteral("--help")) {
            QTextStream(stdout) << connectHelpText();
            return 0;
        } else if (arg == QStringLiteral("--window")) {
            useWindow = true;
        } else if (arg == QStringLiteral("--terminal")) {
            useWindow = false;
        } else if (arg == QStringLiteral("--bind-only")) {
            bindOnly = true;
        } else if (arg == QStringLiteral("--key-stdin")) {
            keyFromStdin = true;
        } else if (arg == QStringLiteral("-y") || arg == QStringLiteral("--yes")) {
            autoConfirm = true;
        } else if (arg == QStringLiteral("--takeover")) {
            opts.allowTakeover = true;
        } else if (arg == QStringLiteral("--data-saver")) {
            opts.dataSaver = true;
        } else if (arg == QStringLiteral("--no-data-saver")) {
            opts.dataSaver = false;
        } else if (arg == QStringLiteral("--audio")) {
            opts.enableAudio = true;
        } else if (arg == QStringLiteral("--no-audio")) {
            opts.enableAudio = false;
        } else if (arg == QStringLiteral("--no-resize")) {
            opts.enableAdaptiveResize = false;
        } else if (arg == QStringLiteral("--no-bar")) {
            opts.showStatusBar = false;
        } else if (arg == QStringLiteral("--renderer")) {
            if (i + 1 >= arguments.size() || !DeskPortTerm::parseRenderBackend(arguments.at(++i), &opts.renderer)) {
                QTextStream(stderr) << "Invalid --renderer value. Use auto, kitty-shm, kitty, sixel, or halfblock.\n";
                return 2;
            }
        } else if (arg == QStringLiteral("--fps")) {
            bool ok = false;
            const int fps = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : 0;
            if (!ok || fps < 5 || fps > 60) {
                QTextStream(stderr) << "Invalid --fps value. Expected an integer between 5 and 60.\n";
                return 2;
            }
            opts.maxFps = fps;
            opts.fpsExplicit = true;
        } else if (arg == QStringLiteral("--app")) {
            if (i + 1 >= arguments.size() || arguments.at(i + 1).trimmed().isEmpty()) {
                QTextStream(stderr) << "Missing value for --app.\n";
                return 2;
            }
            opts.appName = arguments.at(++i).trimmed();
        } else if (arg == QStringLiteral("-")) {
            keyFromStdin = true;
        } else if (arg.startsWith('-')) {
            QTextStream(stderr) << "Unknown option: " << arg << "\nRun `deskport connect --help` for usage.\n";
            return 2;
        } else if (target.isEmpty()) {
            target = arg;
        } else {
            QTextStream(stderr) << "Unexpected extra argument: " << arg << '\n';
            return 2;
        }
    }

    if (keyFromStdin || (target.isEmpty() && !isStdinInteractive())) {
        if (!target.isEmpty()) {
            QTextStream(stderr) << "Do not pass both a positional target and stdin key.\n";
            return 2;
        }
        target = readKeyFromStdin();
    }
    if (target.isEmpty()) {
        QTextStream(stderr) << "Missing connect key or saved host.\n\n" << connectHelpText();
        return 2;
    }

    const bool isKey = looksLikeConnectKey(target);
    ConnectKey parsedKey;
    QString error;
    if (isKey) {
        parsedKey = parseConnectKey(target, &error);
        if (!parsedKey.valid()) {
            QTextStream(stderr) << error << '\n';
            return 2;
        }
    } else if (bindOnly) {
        QTextStream(stderr) << "--bind-only requires a connect key from `deskport key`.\n";
        return 2;
    }

    const QString peersPath = defaultPeersPath();
    if (!isKey && !QFile::exists(peersPath)) {
        QTextStream(stderr) << "No saved DeskPort host matches '" << target
                            << "'. Run `deskport key` on the host to get a connect key.\n";
        return 1;
    }

    initializeCliPaths();
    auto* idMgr = IdentityManager::get();
    const QByteArray clientCert = idMgr->getCertificate();
    const QByteArray clientKey = idMgr->getPrivateKey();

    ResolvedHost host;
    if (isKey) {
        const bool reused = !bindOnly && tryReuseBoundHostForKey(parsedKey, clientCert, clientKey, peersPath, &host);
        if (!reused) {
            InvitePreview preview;
            if (!previewInvite(parsedKey, clientCert, clientKey, peersPath, &preview, &error)) {
                QTextStream(stderr) << error << '\n';
                return 1;
            }
            const QString summary = QStringLiteral("Verified host: %1%2\nAddress:       %3\nFingerprint:   %4\n")
                .arg(preview.hostName,
                     preview.hostOs.isEmpty() ? QString() : QStringLiteral(" (") + preview.hostOs + QStringLiteral(")"),
                     preview.entry,
                     shortFingerprint(preview.fingerprint));
            QTextStream errOut(stderr);
            errOut << summary;
            errOut.flush();

            if (!autoConfirm) {
#ifdef Q_OS_WIN
                const bool stderrIsTty = _isatty(_fileno(stderr)) != 0;
#else
                const bool stderrIsTty = ::isatty(STDERR_FILENO) != 0;
#endif
                // When stderr is redirected (e.g. 2>log), also print the verified host
                // details directly to the interactive TTY right above the [Y/n] prompt.
                const QString prompt = (stderrIsTty ? QString() : summary)
                    + QStringLiteral("Authorize and connect to this host? [Y/n]: ");
                const QString answer = DeskPortTerm::TtyPlatform::readInteractiveLine(prompt);
                if (!answer.isEmpty() && !answer.startsWith('y', Qt::CaseInsensitive)) {
                    errOut << "Cancelled; invitation was not consumed.\n";
                    return 1;
                }
            }
            if (!redeemInvite(parsedKey, clientCert, clientKey, defaultClientName(), peersPath, &host, &error)) {
                QTextStream(stderr) << error << '\n';
                return 1;
            }
            QString saveErr;
            if (!persistResolvedPeer(host, peersPath, QString(), &saveErr)) {
                QTextStream(stderr) << "Warning: connected, but could not persist saved device: " << saveErr << '\n';
            }
            if (bindOnly) {
                QTextStream(stdout) << "Bound " << host.name << " (" << host.address << ").\n";
                return 0;
            }
        }
    } else {
        if (!resolveSavedHost(target, clientCert, clientKey, peersPath, &host, &error)) {
            QTextStream(stderr) << error << '\n';
            return 1;
        }
    }

    if (useWindow) {
        return launchNativeWindow(host, opts.appName, opts.dataSaver);
    }

    const int rc = DeskPortTerm::runTerminalSession(host, clientCert, clientKey, opts, &error);
    if (!error.isEmpty()) QTextStream(stderr) << error << '\n';
    return rc;
}

} // namespace DeskPortCli
