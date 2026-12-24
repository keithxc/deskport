#include "mcpprotocol.h"

#include <QJsonDocument>
#include <QtGlobal>

namespace DeskPortMcp {
namespace {

constexpr int kJsonRpcInvalidRequest = -32600;
constexpr int kJsonRpcMethodNotFound = -32601;
constexpr int kJsonRpcInvalidParams = -32602;

QJsonObject makeResult(const QJsonValue& id, const QJsonObject& result) {
    return {
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), id},
        {QStringLiteral("result"), result},
    };
}

QJsonObject makeError(const QJsonValue& id, int code, const QString& message) {
    return {
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), id},
        {QStringLiteral("error"), QJsonObject{
            {QStringLiteral("code"), code},
            {QStringLiteral("message"), message},
        }},
    };
}

QJsonObject makeToolText(const QJsonObject& payload, bool isError = false) {
    QJsonObject res{
        {QStringLiteral("content"), QJsonArray{
            QJsonObject{
                {QStringLiteral("type"), QStringLiteral("text")},
                {QStringLiteral("text"), QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact))},
            },
        }},
    };
    if (isError) res.insert(QStringLiteral("isError"), true);
    return res;
}

QJsonObject makeToolError(const QString& message) {
    return makeToolText({{QStringLiteral("error"), message}}, true);
}

QJsonObject statusToJson(const SessionStatus& st) {
    QJsonObject obj{
        {QStringLiteral("connected"), st.connected},
        {QStringLiteral("stream_width"), st.streamWidth},
        {QStringLiteral("stream_height"), st.streamHeight},
        {QStringLiteral("target_fps"), st.targetFps},
        {QStringLiteral("data_saver"), st.dataSaver},
        {QStringLiteral("decoded_frames"), qint64(st.decodedFrames)},
        {QStringLiteral("terminated_code"), st.terminatedCode},
        {QStringLiteral("clipboard_ready"), st.clipboardReady},
    };
    if (!st.hostName.isEmpty()) obj.insert(QStringLiteral("host_name"), st.hostName);
    if (!st.hostId.isEmpty()) obj.insert(QStringLiteral("host_id"), st.hostId);
    if (!st.address.isEmpty()) obj.insert(QStringLiteral("address"), st.address);
    return obj;
}

QJsonObject schemaProp(const QString& type, const QString& desc) {
    return {{QStringLiteral("type"), type}, {QStringLiteral("description"), desc}};
}

QJsonObject makeTool(const QString& name, const QString& desc,
                     const QJsonObject& props, const QStringList& required = {}) {
    QJsonObject schema{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"), props},
    };
    if (!required.isEmpty()) {
        QJsonArray req;
        for (const QString& r : required) req.append(r);
        schema.insert(QStringLiteral("required"), req);
    }
    return {
        {QStringLiteral("name"), name},
        {QStringLiteral("description"), desc},
        {QStringLiteral("inputSchema"), schema},
    };
}

} // namespace

McpServer::McpServer(McpBackend* backend, QString serverVersion)
    : m_Backend(backend), m_ServerVersion(std::move(serverVersion)) {}

QJsonArray McpServer::toolDefinitions() {
    QJsonArray tools;
    tools.append(makeTool(
        QStringLiteral("deskport_list_hosts"),
        QStringLiteral("List previously paired DeskPort hosts saved on this machine (no secrets or keys returned)."),
        QJsonObject{}));
    tools.append(makeTool(
        QStringLiteral("deskport_status"),
        QStringLiteral("Return current DeskPort MCP session state, stream dimensions, frame count, and clipboard readiness."),
        QJsonObject{}));
    tools.append(makeTool(
        QStringLiteral("deskport_connect"),
        QStringLiteral("Connect headlessly to a DeskPort host by saved host name, UUID, address, or single-use dpk1 key."),
        QJsonObject{
            {QStringLiteral("target"), schemaProp(QStringLiteral("string"), QStringLiteral("Saved host name/UUID/IP or dpk1 connect key"))},
            {QStringLiteral("width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Requested remote display width (default 1280)"))},
            {QStringLiteral("height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Requested remote display height (default 800)"))},
            {QStringLiteral("fps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Maximum decode FPS 5..30 (default 8)"))},
            {QStringLiteral("data_saver"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Use low-bandwidth Data Saver mode (default true)"))},
            {QStringLiteral("allow_takeover"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Take over if another client currently controls the host (default false)"))},
            {QStringLiteral("app_name"), schemaProp(QStringLiteral("string"), QStringLiteral("Remote app name (default Desktop)"))},
        },
        {QStringLiteral("target")}));
    tools.append(makeTool(
        QStringLiteral("deskport_disconnect"),
        QStringLiteral("Release all remote input and cleanly disconnect the active DeskPort MCP session."),
        QJsonObject{}));
    tools.append(makeTool(
        QStringLiteral("deskport_screenshot"),
        QStringLiteral("Capture the current remote desktop screen as an image. Automatically sends a harmless Tab key if a sleeping black display is detected."),
        QJsonObject{
            {QStringLiteral("format"), schemaProp(QStringLiteral("string"), QStringLiteral("Image format: png or jpeg (default png)"))},
            {QStringLiteral("max_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional max image width in pixels; preserves aspect ratio (default 1280)"))},
            {QStringLiteral("quality"), schemaProp(QStringLiteral("integer"), QStringLiteral("JPEG quality 10..100 (default 85)"))},
            {QStringLiteral("wait_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional settle delay before capture in ms (0..5000, default 0)"))},
            {QStringLiteral("wake_if_black"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Send a harmless Tab key and re-capture if frame is black (default true)"))},
            {QStringLiteral("save_path"), schemaProp(QStringLiteral("string"), QStringLiteral("Optional local file path to also save the encoded image"))},
        }));
    tools.append(makeTool(
        QStringLiteral("deskport_click"),
        QStringLiteral("Move the remote pointer to (x, y) and click. Pass coord_width/coord_height if coordinates come from a downscaled screenshot."),
        QJsonObject{
            {QStringLiteral("x"), schemaProp(QStringLiteral("integer"), QStringLiteral("X coordinate"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Y coordinate"))},
            {QStringLiteral("button"), schemaProp(QStringLiteral("string"), QStringLiteral("Mouse button: left, right, or middle (default left)"))},
            {QStringLiteral("count"), schemaProp(QStringLiteral("integer"), QStringLiteral("Click count 1..3 (default 1)"))},
            {QStringLiteral("modifiers"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}}, {QStringLiteral("description"), QStringLiteral("Optional modifier keys held during click (cmd, ctrl, alt, shift)")}}},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width of the coordinate space (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height of the coordinate space (default stream_height)"))},
        },
        {QStringLiteral("x"), QStringLiteral("y")}));
    tools.append(makeTool(
        QStringLiteral("deskport_move"),
        QStringLiteral("Move the remote pointer to (x, y) without clicking."),
        QJsonObject{
            {QStringLiteral("x"), schemaProp(QStringLiteral("integer"), QStringLiteral("X coordinate"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Y coordinate"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        },
        {QStringLiteral("x"), QStringLiteral("y")}));
    tools.append(makeTool(
        QStringLiteral("deskport_drag"),
        QStringLiteral("Press a mouse button at (from_x, from_y), drag smoothly to (to_x, to_y), and release."),
        QJsonObject{
            {QStringLiteral("from_x"), schemaProp(QStringLiteral("integer"), QStringLiteral("Start X coordinate"))},
            {QStringLiteral("from_y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Start Y coordinate"))},
            {QStringLiteral("to_x"), schemaProp(QStringLiteral("integer"), QStringLiteral("End X coordinate"))},
            {QStringLiteral("to_y"), schemaProp(QStringLiteral("integer"), QStringLiteral("End Y coordinate"))},
            {QStringLiteral("button"), schemaProp(QStringLiteral("string"), QStringLiteral("Mouse button: left, right, or middle (default left)"))},
            {QStringLiteral("steps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Intermediate drag steps 2..40 (default 10)"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        },
        {QStringLiteral("from_x"), QStringLiteral("from_y"), QStringLiteral("to_x"), QStringLiteral("to_y")}));
    tools.append(makeTool(
        QStringLiteral("deskport_scroll"),
        QStringLiteral("Scroll vertically and/or horizontally, optionally moving to (x, y) first."),
        QJsonObject{
            {QStringLiteral("delta_y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Vertical scroll delta (positive = up, negative = down; ~120 per wheel notch)"))},
            {QStringLiteral("delta_x"), schemaProp(QStringLiteral("integer"), QStringLiteral("Horizontal scroll delta (default 0)"))},
            {QStringLiteral("x"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional X coordinate to move pointer to before scrolling"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional Y coordinate to move pointer to before scrolling"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        }));
    tools.append(makeTool(
        QStringLiteral("deskport_key"),
        QStringLiteral("Send a key or shortcut chord (e.g. 'Return', 'Tab', 'Escape', 'Cmd+L', 'Ctrl+C', 'Cmd+Shift+V')."),
        QJsonObject{
            {QStringLiteral("key"), schemaProp(QStringLiteral("string"), QStringLiteral("Key or modifier chord"))},
            {QStringLiteral("repeat"), schemaProp(QStringLiteral("integer"), QStringLiteral("Number of times to press 1..20 (default 1)"))},
        },
        {QStringLiteral("key")}));
    tools.append(makeTool(
        QStringLiteral("deskport_type_text"),
        QStringLiteral("Type UTF-8 text into the active remote window (newlines send Return, tabs send Tab)."),
        QJsonObject{
            {QStringLiteral("text"), schemaProp(QStringLiteral("string"), QStringLiteral("UTF-8 text to type"))},
            {QStringLiteral("submit"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Press Return after typing (default false)"))},
        },
        {QStringLiteral("text")}));
    tools.append(makeTool(
        QStringLiteral("deskport_clipboard_get"),
        QStringLiteral("Read UTF-8 text from the remote host clipboard over DeskPort's encrypted clipboard channel."),
        QJsonObject{}));
    tools.append(makeTool(
        QStringLiteral("deskport_clipboard_set"),
        QStringLiteral("Write UTF-8 text to the remote host clipboard (ideal before Cmd+V / Ctrl+V for non-ASCII or long text)."),
        QJsonObject{
            {QStringLiteral("text"), schemaProp(QStringLiteral("string"), QStringLiteral("UTF-8 text to place on the remote clipboard"))},
        },
        {QStringLiteral("text")}));
    return tools;
}

std::optional<QJsonObject> McpServer::handleMessage(const QJsonObject& request) {
    if (request.value(QStringLiteral("jsonrpc")).toString() != QStringLiteral("2.0")) {
        return makeError(request.value(QStringLiteral("id")), kJsonRpcInvalidRequest,
                         QStringLiteral("Expected jsonrpc 2.0."));
    }
    const QString method = request.value(QStringLiteral("method")).toString();
    const bool hasId = request.contains(QStringLiteral("id"));
    const QJsonValue id = request.value(QStringLiteral("id"));

    if (method.isEmpty()) {
        return hasId ? std::optional<QJsonObject>(makeError(id, kJsonRpcInvalidRequest, QStringLiteral("Missing method.")))
                     : std::nullopt;
    }

    if (method == QStringLiteral("notifications/initialized") ||
        method == QStringLiteral("notifications/cancelled")) {
        return std::nullopt;
    }
    if (!hasId) return std::nullopt;

    if (method == QStringLiteral("initialize")) {
        return handleInitialize(id, request.value(QStringLiteral("params")).toObject());
    }
    if (method == QStringLiteral("ping")) {
        return makeResult(id, QJsonObject{});
    }
    if (method == QStringLiteral("tools/list")) {
        return makeResult(id, QJsonObject{{QStringLiteral("tools"), toolDefinitions()}});
    }
    if (method == QStringLiteral("tools/call")) {
        return handleToolCall(id, request.value(QStringLiteral("params")).toObject());
    }
    return makeError(id, kJsonRpcMethodNotFound, QStringLiteral("Unknown method '%1'.").arg(method));
}

QJsonObject McpServer::handleInitialize(const QJsonValue& id, const QJsonObject& params) {
    const QString requested = params.value(QStringLiteral("protocolVersion")).toString();
    if (requested == QStringLiteral("2025-03-26") || requested == QStringLiteral("2024-11-05")) {
        m_ProtocolVersion = requested;
    } else {
        m_ProtocolVersion = QStringLiteral("2024-11-05");
    }
    QJsonObject result{
        {QStringLiteral("protocolVersion"), m_ProtocolVersion},
        {QStringLiteral("capabilities"), QJsonObject{
            {QStringLiteral("tools"), QJsonObject{{QStringLiteral("listChanged"), false}}},
        }},
        {QStringLiteral("serverInfo"), QJsonObject{
            {QStringLiteral("name"), QStringLiteral("deskport")},
            {QStringLiteral("version"), m_ServerVersion},
        }},
        {QStringLiteral("instructions"), QStringLiteral(
            "DeskPort MCP provides headless remote desktop control over paired DeskPort hosts. "
            "Call deskport_list_hosts then deskport_connect, use deskport_screenshot to inspect the screen "
            "(coordinates default to stream_width x stream_height, or pass coord_width/coord_height matching image_width/image_height), "
            "and call deskport_disconnect when done.")},
    };
    return makeResult(id, result);
}

QJsonObject McpServer::handleToolCall(const QJsonValue& id, const QJsonObject& params) {
    if (!m_Backend) {
        return makeResult(id, makeToolError(QStringLiteral("MCP backend is unavailable.")));
    }
    const QString name = params.value(QStringLiteral("name")).toString();
    const QJsonObject args = params.value(QStringLiteral("arguments")).toObject();
    QString err;

    if (name == QStringLiteral("deskport_list_hosts")) {
        std::vector<SavedHostSummary> hosts;
        if (!m_Backend->listHosts(&hosts, &err)) return makeResult(id, makeToolError(err));
        QJsonArray arr;
        for (const auto& h : hosts) {
            QJsonArray addrs;
            for (const QString& a : h.addresses) addrs.append(a);
            arr.append(QJsonObject{
                {QStringLiteral("name"), h.name},
                {QStringLiteral("host_id"), h.hostId},
                {QStringLiteral("addresses"), addrs},
                {QStringLiteral("binding_port"), int(h.bindingPort)},
                {QStringLiteral("host_port"), int(h.hostPort)},
            });
        }
        return makeResult(id, makeToolText({{QStringLiteral("hosts"), arr}}));
    }
    if (name == QStringLiteral("deskport_status")) {
        return makeResult(id, makeToolText(statusToJson(m_Backend->status())));
    }
    if (name == QStringLiteral("deskport_connect")) {
        ConnectParams cp;
        cp.target = args.value(QStringLiteral("target")).toString().trimmed();
        if (cp.target.isEmpty()) return makeResult(id, makeToolError(QStringLiteral("Missing required argument 'target'.")));
        cp.width = qBound(640, args.value(QStringLiteral("width")).toInt(1280), 3840);
        cp.height = qBound(480, args.value(QStringLiteral("height")).toInt(800), 2160);
        cp.fps = qBound(5, args.value(QStringLiteral("fps")).toInt(8), 30);
        cp.dataSaver = args.value(QStringLiteral("data_saver")).toBool(true);
        cp.allowTakeover = args.value(QStringLiteral("allow_takeover")).toBool(false);
        cp.appName = args.value(QStringLiteral("app_name")).toString(QStringLiteral("Desktop")).trimmed();
        if (cp.appName.isEmpty()) cp.appName = QStringLiteral("Desktop");
        SessionStatus st;
        if (!m_Backend->connectSession(cp, &st, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText(statusToJson(st)));
    }
    if (name == QStringLiteral("deskport_disconnect")) {
        if (!m_Backend->disconnectSession(&err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("disconnected"), true}}));
    }
    if (name == QStringLiteral("deskport_screenshot")) {
        ScreenshotParams sp;
        sp.format = args.value(QStringLiteral("format")).toString(QStringLiteral("png"));
        sp.maxWidth = qBound(0, args.value(QStringLiteral("max_width")).toInt(1280), 3840);
        sp.quality = qBound(10, args.value(QStringLiteral("quality")).toInt(85), 100);
        sp.waitMs = qBound(0, args.value(QStringLiteral("wait_ms")).toInt(0), 5000);
        sp.timeoutMs = qBound(250, args.value(QStringLiteral("timeout_ms")).toInt(4000), 15000);
        sp.wakeIfBlack = args.value(QStringLiteral("wake_if_black")).toBool(true);
        sp.savePath = args.value(QStringLiteral("save_path")).toString().trimmed();
        ScreenshotResult sr;
        if (!m_Backend->screenshot(sp, &sr, &err)) return makeResult(id, makeToolError(err));
        QJsonObject meta{
            {QStringLiteral("stream_width"), sr.streamWidth},
            {QStringLiteral("stream_height"), sr.streamHeight},
            {QStringLiteral("image_width"), sr.imageWidth},
            {QStringLiteral("image_height"), sr.imageHeight},
            {QStringLiteral("decoded_frames"), qint64(sr.decodedFrames)},
            {QStringLiteral("woke_display"), sr.wokeDisplay},
            {QStringLiteral("is_black"), sr.isBlack},
        };
        if (!sr.savedPath.isEmpty()) meta.insert(QStringLiteral("saved_path"), sr.savedPath);
        QJsonArray content;
        content.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("image")},
            {QStringLiteral("data"), QString::fromLatin1(sr.imageBytes.toBase64())},
            {QStringLiteral("mimeType"), sr.mimeType},
        });
        content.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("text"), QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact))},
        });
        return makeResult(id, QJsonObject{{QStringLiteral("content"), content}});
    }
    if (name == QStringLiteral("deskport_click")) {
        if (!args.contains(QStringLiteral("x")) || !args.contains(QStringLiteral("y")))
            return makeResult(id, makeToolError(QStringLiteral("Missing required arguments 'x' and 'y'.")));
        PointerTarget pt{
            args.value(QStringLiteral("x")).toInt(),
            args.value(QStringLiteral("y")).toInt(),
            args.value(QStringLiteral("coord_width")).toInt(0),
            args.value(QStringLiteral("coord_height")).toInt(0),
        };
        const QString button = args.value(QStringLiteral("button")).toString(QStringLiteral("left")).trimmed().toLower();
        const int count = qBound(1, args.value(QStringLiteral("count")).toInt(1), 3);
        char mods = 0;
        if (args.contains(QStringLiteral("modifiers")) &&
            !parseModifierList(args.value(QStringLiteral("modifiers")).toArray(), &mods, &err)) {
            return makeResult(id, makeToolError(err));
        }
        if (!m_Backend->click(pt, button, count, mods, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("x"), pt.x}, {QStringLiteral("y"), pt.y}, {QStringLiteral("button"), button}, {QStringLiteral("count"), count}}));
    }
    if (name == QStringLiteral("deskport_move")) {
        if (!args.contains(QStringLiteral("x")) || !args.contains(QStringLiteral("y")))
            return makeResult(id, makeToolError(QStringLiteral("Missing required arguments 'x' and 'y'.")));
        PointerTarget pt{
            args.value(QStringLiteral("x")).toInt(),
            args.value(QStringLiteral("y")).toInt(),
            args.value(QStringLiteral("coord_width")).toInt(0),
            args.value(QStringLiteral("coord_height")).toInt(0),
        };
        if (!m_Backend->move(pt, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("x"), pt.x}, {QStringLiteral("y"), pt.y}}));
    }
    if (name == QStringLiteral("deskport_drag")) {
        if (!args.contains(QStringLiteral("from_x")) || !args.contains(QStringLiteral("from_y")) ||
            !args.contains(QStringLiteral("to_x")) || !args.contains(QStringLiteral("to_y"))) {
            return makeResult(id, makeToolError(QStringLiteral("Missing required drag coordinates.")));
        }
        const int cw = args.value(QStringLiteral("coord_width")).toInt(0);
        const int ch = args.value(QStringLiteral("coord_height")).toInt(0);
        PointerTarget from{args.value(QStringLiteral("from_x")).toInt(), args.value(QStringLiteral("from_y")).toInt(), cw, ch};
        PointerTarget to{args.value(QStringLiteral("to_x")).toInt(), args.value(QStringLiteral("to_y")).toInt(), cw, ch};
        const QString button = args.value(QStringLiteral("button")).toString(QStringLiteral("left")).trimmed().toLower();
        const int steps = qBound(2, args.value(QStringLiteral("steps")).toInt(10), 40);
        if (!m_Backend->drag(from, to, button, steps, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}}));
    }
    if (name == QStringLiteral("deskport_scroll")) {
        const int dy = args.value(QStringLiteral("delta_y")).toInt(0);
        const int dx = args.value(QStringLiteral("delta_x")).toInt(0);
        if (dy == 0 && dx == 0) return makeResult(id, makeToolError(QStringLiteral("Specify non-zero delta_y or delta_x.")));
        std::optional<PointerTarget> pos;
        if (args.contains(QStringLiteral("x")) && args.contains(QStringLiteral("y"))) {
            pos = PointerTarget{
                args.value(QStringLiteral("x")).toInt(),
                args.value(QStringLiteral("y")).toInt(),
                args.value(QStringLiteral("coord_width")).toInt(0),
                args.value(QStringLiteral("coord_height")).toInt(0),
            };
        }
        if (!m_Backend->scroll(pos, dy, dx, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("delta_y"), dy}, {QStringLiteral("delta_x"), dx}}));
    }
    if (name == QStringLiteral("deskport_key")) {
        const QString spec = args.value(QStringLiteral("key")).toString();
        KeySpec ks;
        if (!parseKeySpec(spec, &ks, &err)) return makeResult(id, makeToolError(err));
        const int repeat = qBound(1, args.value(QStringLiteral("repeat")).toInt(1), 20);
        if (!m_Backend->pressKey(ks, repeat, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("key"), spec}, {QStringLiteral("repeat"), repeat}}));
    }
    if (name == QStringLiteral("deskport_type_text")) {
        if (!args.contains(QStringLiteral("text")) || !args.value(QStringLiteral("text")).isString())
            return makeResult(id, makeToolError(QStringLiteral("Missing required string argument 'text'.")));
        const QString text = args.value(QStringLiteral("text")).toString();
        const bool submit = args.value(QStringLiteral("submit")).toBool(false);
        if (!m_Backend->typeText(text, submit, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("length"), int(text.size())}, {QStringLiteral("submit"), submit}}));
    }
    if (name == QStringLiteral("deskport_clipboard_get")) {
        QString text;
        if (!m_Backend->clipboardGet(&text, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("text"), text}}));
    }
    if (name == QStringLiteral("deskport_clipboard_set")) {
        if (!args.contains(QStringLiteral("text")) || !args.value(QStringLiteral("text")).isString())
            return makeResult(id, makeToolError(QStringLiteral("Missing required string argument 'text'.")));
        const QString text = args.value(QStringLiteral("text")).toString();
        if (!m_Backend->clipboardSet(text, &err)) return makeResult(id, makeToolError(err));
        return makeResult(id, makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("length"), int(text.size())}}));
    }
    return makeError(id, kJsonRpcInvalidParams, QStringLiteral("Unknown tool '%1'.").arg(name));
}

} // namespace DeskPortMcp
