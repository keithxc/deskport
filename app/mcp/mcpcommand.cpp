#include "mcpcommand.h"

#include "mcpprotocol.h"
#include "mcprouter.h"
#include "mcpsession.h"
#include "version.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>
#include <QTextStream>
#include <cstdio>
#include <iostream>
#include <string>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace DeskPortMcp {
namespace {

bool g_LogToStderr = false;

void mcpQtMessageHandler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    if (!g_LogToStderr && type != QtCriticalMsg && type != QtFatalMsg) return;
    const QByteArray bytes = msg.toUtf8();
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
}

enum class Framing {
    Newline,
    ContentLength,
};

bool readNextFrame(QByteArray* payloadOut, Framing* framingOut) {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        if (line.rfind("Content-Length:", 0) == 0 || line.rfind("content-length:", 0) == 0) {
            const std::string lenStr = line.substr(15);
            const long long len = std::atoll(lenStr.c_str());
            // Consume remaining headers until blank line.
            std::string hdr;
            while (std::getline(std::cin, hdr)) {
                if (!hdr.empty() && hdr.back() == '\r') hdr.pop_back();
                if (hdr.empty()) break;
            }
            if (len <= 0 || len > 32 * 1024 * 1024) return false;
            QByteArray buf(int(len), Qt::Uninitialized);
            std::cin.read(buf.data(), len);
            if (std::cin.gcount() != len) return false;
            *payloadOut = std::move(buf);
            *framingOut = Framing::ContentLength;
            return true;
        }

        *payloadOut = QByteArray(line.data(), int(line.size()));
        *framingOut = Framing::Newline;
        return true;
    }
    return false;
}

void writeFrame(const QJsonObject& obj, Framing framing) {
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (framing == Framing::ContentLength) {
        std::fprintf(stdout, "Content-Length: %lld\r\n\r\n", static_cast<long long>(bytes.size()));
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    } else {
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        std::fputc('\n', stdout);
    }
    std::fflush(stdout);
}

} // namespace

const char* mcpHelpText() {
    return "Usage: deskport mcp [options]\n"
           "\n"
           "Run DeskPort as a stdio Model Context Protocol (MCP) server so AI agents\n"
           "can headlessly view and control paired remote hosts, VMs, and VPS instances\n"
           "without opening a local GUI. Defaults to low-load on_demand clean IDR capture.\n"
           "\n"
           "Options:\n"
           "  --host TARGET               Pre-connect to a saved remote host/VM at startup\n"
           "  --width N                   Fixed remote display width 640..3840 (default 1280)\n"
           "  --height N                  Fixed remote display height 360..2160 (default 800)\n"
           "  --scale 1|2                 Remote display backing scale (default 1)\n"
           "  --display-policy POLICY     primary_only | primary_mirror | extend (default primary_only)\n"
           "  --stream-mode MODE          on_demand (default) | continuous\n"
           "  --fps N                     Max decode FPS 5..30 when streaming (default 8)\n"
           "  --data-saver                Use low-bandwidth Data Saver mode (default)\n"
           "  --no-data-saver             Disable Data Saver mode for --host\n"
           "  --keep-awake-interval SEC   Harmless anti-sleep pulse interval 10..300s (default 45)\n"
           "  --no-keep-awake             Disable periodic anti-sleep pulses for --host\n"
           "  --takeover                  Allow replacing an active DeskPort session for --host\n"
           "  --preview                   Start a local 127.0.0.1 read-only Web live screen viewer\n"
           "  --preview-port PORT         Optional loopback port for --preview (default ephemeral)\n"
           "  --log-stderr                Forward diagnostic Qt logs to stderr (stdout stays pure JSON-RPC)\n"
           "  -h, --help                  Show this help text\n"
           "\n"
           "Example MCP client config:\n"
           "  {\"mcpServers\":{\"deskport\":{\"command\":\"deskport\",\"args\":[\"mcp\"]}}}\n";
}

bool isMcpCommand(const QStringList& arguments) {
    return arguments.size() > 1 && arguments[1] == QStringLiteral("mcp");
}

int runMcpCommand(const QStringList& arguments) {
    QString preconnectHost;
    ConnectParams preParams;
    bool startPreview = false;
    quint16 previewPort = 0;

    for (int i = 2; i < arguments.size(); ++i) {
        const QString& arg = arguments.at(i);
        if (arg == QStringLiteral("-h") || arg == QStringLiteral("--help")) {
            QTextStream(stdout) << mcpHelpText();
            return 0;
        } else if (arg == QStringLiteral("--host")) {
            if (i + 1 >= arguments.size()) {
                QTextStream(stderr) << "Missing value for --host.\n";
                return 2;
            }
            preconnectHost = arguments.at(++i).trimmed();
        } else if (arg == QStringLiteral("--width")) {
            bool ok = false;
            const int w = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : 0;
            if (!ok || w < 640 || w > 3840) { QTextStream(stderr) << "Invalid --width (640..3840).\n"; return 2; }
            preParams.width = w;
        } else if (arg == QStringLiteral("--height")) {
            bool ok = false;
            const int h = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : 0;
            if (!ok || h < 360 || h > 2160) { QTextStream(stderr) << "Invalid --height (360..2160).\n"; return 2; }
            preParams.height = h;
        } else if (arg == QStringLiteral("--scale")) {
            bool ok = false;
            const int s = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : 0;
            if (!ok || (s != 1 && s != 2)) { QTextStream(stderr) << "Invalid --scale (1 or 2).\n"; return 2; }
            preParams.scale = s;
        } else if (arg == QStringLiteral("--display-policy")) {
            QString err;
            const QString val = (i + 1 < arguments.size()) ? arguments.at(++i) : QString();
            if (!parseDisplayPolicy(val, &preParams.displayPolicy, &err)) {
                QTextStream(stderr) << err << '\n';
                return 2;
            }
            preParams.displayPolicyExplicit = true;
        } else if (arg == QStringLiteral("--stream-mode")) {
            QString err;
            const QString val = (i + 1 < arguments.size()) ? arguments.at(++i) : QString();
            if (!parseStreamMode(val, &preParams.streamMode, &err)) {
                QTextStream(stderr) << err << '\n';
                return 2;
            }
        } else if (arg == QStringLiteral("--fps")) {
            bool ok = false;
            const int f = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : 0;
            if (!ok || f < 5 || f > 30) { QTextStream(stderr) << "Invalid --fps (5..30).\n"; return 2; }
            preParams.fps = f;
        } else if (arg == QStringLiteral("--data-saver")) {
            preParams.dataSaver = true;
        } else if (arg == QStringLiteral("--no-data-saver")) {
            preParams.dataSaver = false;
        } else if (arg == QStringLiteral("--no-keep-awake")) {
            preParams.keepAwake = false;
        } else if (arg == QStringLiteral("--keep-awake-interval")) {
            bool ok = false;
            const int sec = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : 0;
            if (!ok || sec < 10 || sec > 300) {
                QTextStream(stderr) << "Invalid --keep-awake-interval (10..300).\n";
                return 2;
            }
            preParams.keepAwake = true;
            preParams.keepAwakeIntervalSec = sec;
        } else if (arg == QStringLiteral("--takeover")) {
            preParams.allowTakeover = true;
        } else if (arg == QStringLiteral("--preview")) {
            startPreview = true;
        } else if (arg == QStringLiteral("--preview-port")) {
            bool ok = false;
            const int p = (i + 1 < arguments.size()) ? arguments.at(++i).toInt(&ok) : -1;
            if (!ok || p < 0 || p > 65535) { QTextStream(stderr) << "Invalid --preview-port (0..65535).\n"; return 2; }
            previewPort = quint16(p);
            startPreview = true;
        } else if (arg == QStringLiteral("--log-stderr")) {
            g_LogToStderr = true;
        } else {
            QTextStream(stderr) << "Unknown option: " << arg << "\nRun `deskport mcp --help` for usage.\n";
            return 2;
        }
    }

#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif

    // Never allow stray Qt debug/warning logs to corrupt JSON-RPC on stdout.
    const QtMessageHandler prevHandler = qInstallMessageHandler(mcpQtMessageHandler);

    LiveMcpBackend remoteBackend;
    McpBackendRouter router(&remoteBackend, nullptr /* local control disabled */);

    if (startPreview) {
        PreviewStatus ps;
        QString err;
        if (!router.previewControl(QStringLiteral("start"), previewPort, &ps, &err)) {
            QTextStream(stderr) << "deskport mcp: preview failed: " << err << '\n';
            qInstallMessageHandler(prevHandler);
            return 1;
        }
        QTextStream(stderr) << "deskport mcp: read-only web preview at " << ps.url << '\n';
    }

    if (!preconnectHost.isEmpty()) {
        preParams.target = preconnectHost;
        SessionStatus st;
        QString err;
        if (!router.connectSession(preParams, &st, &err)) {
            QTextStream(stderr) << "deskport mcp: pre-connect failed: " << err << '\n';
            qInstallMessageHandler(prevHandler);
            return 1;
        }
    }

    McpServer server(&router, QStringLiteral(VERSION_STR));

    QByteArray rawPayload;
    Framing framing = Framing::Newline;
    while (readNextFrame(&rawPayload, &framing)) {
        QJsonParseError parseErr;
        const QJsonDocument doc = QJsonDocument::fromJson(rawPayload, &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            writeFrame(QJsonObject{
                {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                {QStringLiteral("id"), QJsonValue::Null},
                {QStringLiteral("error"), QJsonObject{
                    {QStringLiteral("code"), -32700},
                    {QStringLiteral("message"), QStringLiteral("Parse error: %1").arg(parseErr.errorString())},
                }},
            }, framing);
            continue;
        }
        const std::optional<QJsonObject> reply = server.handleMessage(doc.object());
        if (reply.has_value()) {
            writeFrame(*reply, framing);
        }
    }

    QString ignored;
    router.disconnectSession(&ignored);
    qInstallMessageHandler(prevHandler);
    return 0;
}

} // namespace DeskPortMcp
