#include "mcpprotocol.h"

#include <Limelight.h>

#include <QJsonDocument>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace DeskPortMcp {
namespace {

constexpr int kJsonRpcInvalidRequest = -32600;
constexpr int kJsonRpcMethodNotFound = -32601;
constexpr int kJsonRpcInvalidParams = -32602;
constexpr int kMaxBatchSteps = 32;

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

QJsonObject previewToJson(const PreviewStatus& p) {
    QJsonObject obj{
        {QStringLiteral("active"), p.active},
        {QStringLiteral("viewers"), p.viewers},
    };
    if (p.active && p.port > 0) {
        obj.insert(QStringLiteral("port"), int(p.port));
        obj.insert(QStringLiteral("url"), p.url);
    }
    return obj;
}

QJsonObject statusToJson(const SessionStatus& st) {
    QJsonObject obj{
        {QStringLiteral("connected"), st.connected},
        {QStringLiteral("target_kind"), st.targetKind},
        {QStringLiteral("stream_width"), st.streamWidth},
        {QStringLiteral("stream_height"), st.streamHeight},
        {QStringLiteral("scale"), st.scale},
        {QStringLiteral("target_fps"), st.targetFps},
        {QStringLiteral("data_saver"), st.dataSaver},
        {QStringLiteral("display_policy"), st.displayPolicy},
        {QStringLiteral("stream_mode"), st.streamMode},
        {QStringLiteral("video_paused"), st.videoPaused},
        {QStringLiteral("video_pause_supported"), st.videoPauseSupported},
        {QStringLiteral("keep_awake"), st.keepAwake},
        {QStringLiteral("keep_awake_interval_sec"), st.keepAwakeIntervalSec},
        {QStringLiteral("pen_touch_supported"), st.penTouchSupported},
        {QStringLiteral("decoded_frames"), qint64(st.decodedFrames)},
        {QStringLiteral("key_frames_decoded"), qint64(st.keyFramesDecoded)},
        {QStringLiteral("dropped_corrupt_frames"), qint64(st.droppedCorruptFrames)},
        {QStringLiteral("terminated_code"), st.terminatedCode},
        {QStringLiteral("clipboard_ready"), st.clipboardReady},
        {QStringLiteral("preview"), previewToJson(st.preview)},
    };
    if (!st.hostName.isEmpty()) obj.insert(QStringLiteral("host_name"), st.hostName);
    if (!st.hostId.isEmpty()) obj.insert(QStringLiteral("host_id"), st.hostId);
    if (!st.hostOs.isEmpty()) obj.insert(QStringLiteral("host_os"), st.hostOs);
    if (!st.address.isEmpty()) obj.insert(QStringLiteral("address"), st.address);
    if (!st.displayModes.empty()) {
        QJsonArray modes;
        for (const auto& m : st.displayModes) {
            modes.append(QJsonObject{
                {QStringLiteral("width"), m.width},
                {QStringLiteral("height"), m.height},
            });
        }
        obj.insert(QStringLiteral("display_modes"), modes);
    }
    return obj;
}

QJsonObject schemaProp(const QString& type, const QString& desc) {
    return {{QStringLiteral("type"), type}, {QStringLiteral("description"), desc}};
}

QJsonObject schemaStringArray(const QString& desc) {
    return {
        {QStringLiteral("type"), QStringLiteral("array")},
        {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
        {QStringLiteral("description"), desc},
    };
}

QJsonObject makeAnnotations(bool readOnly, bool destructive, bool idempotent, bool openWorld = false) {
    return {
        {QStringLiteral("readOnlyHint"), readOnly},
        {QStringLiteral("destructiveHint"), destructive},
        {QStringLiteral("idempotentHint"), idempotent},
        {QStringLiteral("openWorldHint"), openWorld},
    };
}

QJsonObject makeTool(const QString& name, const QString& desc,
                     const QJsonObject& props, const QStringList& required,
                     const QJsonObject& annotations) {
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
        {QStringLiteral("annotations"), annotations},
    };
}

bool parsePenPointObj(const QJsonObject& obj, PenPoint* out, QString* error) {
    if (!obj.contains(QStringLiteral("x")) || !obj.contains(QStringLiteral("y"))) {
        if (error) *error = QStringLiteral("Each pen point must specify 'x' and 'y'.");
        return false;
    }
    PenPoint pt;
    pt.x = obj.value(QStringLiteral("x")).toDouble();
    pt.y = obj.value(QStringLiteral("y")).toDouble();
    if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) {
        if (error) *error = QStringLiteral("Pen coordinates must be finite numbers.");
        return false;
    }
    const double p = obj.value(QStringLiteral("pressure")).toDouble(0.5);
    pt.pressure = float(qBound(0.0, std::isfinite(p) ? p : 0.5, 1.0));
    if (obj.contains(QStringLiteral("tilt"))) {
        const double t = obj.value(QStringLiteral("tilt")).toDouble(-1.0);
        if (std::isfinite(t) && t >= 0.0 && t <= 90.0) pt.tilt = uint8_t(std::lround(t));
    }
    if (obj.contains(QStringLiteral("rotation"))) {
        const double r = obj.value(QStringLiteral("rotation")).toDouble(-1.0);
        if (std::isfinite(r) && r >= 0.0 && r <= 359.0) pt.rotation = uint16_t(std::lround(r));
    }
    if (out) *out = pt;
    return true;
}

} // namespace

McpServer::McpServer(McpBackend* backend, QString serverVersion)
    : m_Backend(backend), m_ServerVersion(std::move(serverVersion)) {}

QJsonArray McpServer::toolDefinitions() {
    QJsonArray tools;
    tools.append(makeTool(
        QStringLiteral("deskport_list_hosts"),
        QStringLiteral("List previously paired remote DeskPort hosts/VMs/VPS saved on this machine (includes host OS, no secrets returned)."),
        QJsonObject{}, {},
        makeAnnotations(true, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_status"),
        QStringLiteral("Return current DeskPort MCP session state, host OS, stream dimensions/scale, display policy, stream mode (on_demand/continuous), pause/keep-awake state, touch/pen capability, and web preview status."),
        QJsonObject{}, {},
        makeAnnotations(true, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_connect"),
        QStringLiteral("Connect headlessly to a remote DeskPort host/VM/VPS by saved host name, UUID, address, or single-use dpk1 key. Defaults to low-load on_demand keyframe capture with keep-awake enabled. Local machine targets are rejected."),
        QJsonObject{
            {QStringLiteral("target"), schemaProp(QStringLiteral("string"), QStringLiteral("Saved remote host name/UUID/IP or dpk1 connect key"))},
            {QStringLiteral("width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Fixed remote display width 640..3840 (default 1280)"))},
            {QStringLiteral("height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Fixed remote display height 360..2160 (default 800)"))},
            {QStringLiteral("scale"), schemaProp(QStringLiteral("integer"), QStringLiteral("Remote display backing scale factor: 1 or 2 (default 1)"))},
            {QStringLiteral("display_policy"), schemaProp(QStringLiteral("string"), QStringLiteral("Virtual screen policy: primary_only (default, ideal for VMs), primary_mirror, or extend"))},
            {QStringLiteral("stream_mode"), schemaProp(QStringLiteral("string"), QStringLiteral("Video delivery mode: on_demand (default, pauses host encoder between screenshots) or continuous"))},
            {QStringLiteral("fps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Maximum decode FPS 5..30 when streaming continuously (default 8)"))},
            {QStringLiteral("data_saver"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Use low-bandwidth Data Saver mode (default true)"))},
            {QStringLiteral("keep_awake"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Send periodic harmless keep-awake pulses so remote VMs/hosts do not blank their screen (default true)"))},
            {QStringLiteral("keep_awake_interval_sec"), schemaProp(QStringLiteral("integer"), QStringLiteral("Keep-awake interval in seconds 10..300 (default 45)"))},
            {QStringLiteral("allow_takeover"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Take over if another client currently controls the host (default false)"))},
            {QStringLiteral("app_name"), schemaProp(QStringLiteral("string"), QStringLiteral("Remote app name (default Desktop)"))},
        },
        {QStringLiteral("target")},
        makeAnnotations(false, false, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_disconnect"),
        QStringLiteral("Release all remote input (mouse, keyboard, touch, pen) and cleanly disconnect the active DeskPort MCP session."),
        QJsonObject{}, {},
        makeAnnotations(false, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_resize"),
        QStringLiteral("Change the connected VM/remote host virtual display resolution and/or HiDPI scale mid-session while keeping the session admitted."),
        QJsonObject{
            {QStringLiteral("width"), schemaProp(QStringLiteral("integer"), QStringLiteral("New display width 640..3840"))},
            {QStringLiteral("height"), schemaProp(QStringLiteral("integer"), QStringLiteral("New display height 360..2160"))},
            {QStringLiteral("scale"), schemaProp(QStringLiteral("integer"), QStringLiteral("Display scale factor: 1 or 2 (default current scale)"))},
        },
        {QStringLiteral("width"), QStringLiteral("height")},
        makeAnnotations(false, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_stream_mode"),
        QStringLiteral("Switch between low-load on_demand keyframe capture and continuous live video, or update FPS and keep-awake settings without reconnecting."),
        QJsonObject{
            {QStringLiteral("mode"), schemaProp(QStringLiteral("string"), QStringLiteral("on_demand or continuous"))},
            {QStringLiteral("fps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional max decode FPS 5..30"))},
            {QStringLiteral("keep_awake"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Optional enable/disable periodic keep-awake pulse"))},
            {QStringLiteral("keep_awake_interval_sec"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional keep-awake interval 10..300 seconds"))},
        },
        {},
        makeAnnotations(false, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_preview"),
        QStringLiteral("Start, stop, or inspect the local loopback-only (127.0.0.1) read-only Web live screen viewer. Opening the URL automatically promotes video to continuous while watching and restores on_demand sleep when closed."),
        QJsonObject{
            {QStringLiteral("action"), schemaProp(QStringLiteral("string"), QStringLiteral("start, stop, or status (default status)"))},
            {QStringLiteral("port"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional 127.0.0.1 TCP port (default 0 for automatic ephemeral port)"))},
        },
        {},
        makeAnnotations(false, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_screenshot"),
        QStringLiteral("Capture a clean remote screen frame as PNG or JPEG. In on_demand mode, wakes the host encoder for a fresh clean IDR keyframe (never a broken P-frame) and pauses it again afterward. Supports region crop and safe black-screen wake."),
        QJsonObject{
            {QStringLiteral("format"), schemaProp(QStringLiteral("string"), QStringLiteral("Image format: png or jpeg (default png)"))},
            {QStringLiteral("max_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional max image width in pixels; preserves aspect ratio (default 1280)"))},
            {QStringLiteral("quality"), schemaProp(QStringLiteral("integer"), QStringLiteral("JPEG quality 10..100 (default 85)"))},
            {QStringLiteral("wait_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional settle delay before capture in ms (0..5000, default 0)"))},
            {QStringLiteral("timeout_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Frame wait timeout in ms (250..15000, default 4000)"))},
            {QStringLiteral("fresh"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Require a fresh clean frame instead of cached image (default true)"))},
            {QStringLiteral("wake_if_black"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Use harmless pointer nudge then bare LCtrl tap to wake a black sleeping display (default true)"))},
            {QStringLiteral("include_image"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Include base64 image in MCP response (default true; set false with save_path to save tokens)"))},
            {QStringLiteral("region"), QJsonObject{
                {QStringLiteral("type"), QStringLiteral("object")},
                {QStringLiteral("description"), QStringLiteral("Optional crop rectangle {x, y, width, height, coord_width?, coord_height?} for crisp close-up inspection")},
                {QStringLiteral("properties"), QJsonObject{
                    {QStringLiteral("x"), schemaProp(QStringLiteral("integer"), QStringLiteral("Left X"))},
                    {QStringLiteral("y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Top Y"))},
                    {QStringLiteral("width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Crop width"))},
                    {QStringLiteral("height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Crop height"))},
                    {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional reference width"))},
                    {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional reference height"))},
                }},
            }},
            {QStringLiteral("save_path"), schemaProp(QStringLiteral("string"), QStringLiteral("Optional local file path to also save the encoded image"))},
        },
        {},
        makeAnnotations(true, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_wait"),
        QStringLiteral("Wait for a fixed duration in ms, or poll until the remote screen pixels change (useful while waiting for VM apps or pages to load)."),
        QJsonObject{
            {QStringLiteral("ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Fixed delay in ms 50..10000 when wait_for_change is false (default 500)"))},
            {QStringLiteral("wait_for_change"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Poll clean frames until screen content changes (default false)"))},
            {QStringLiteral("timeout_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Max wait for change in ms 250..15000 (default 5000)"))},
            {QStringLiteral("poll_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Polling interval in ms 100..2000 (default 300)"))},
            {QStringLiteral("change_threshold"), schemaProp(QStringLiteral("number"), QStringLiteral("Sampled changed-pixel ratio 0.001..1.0 to count as changed (default 0.01)"))},
        },
        {},
        makeAnnotations(true, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_click"),
        QStringLiteral("Move the remote pointer to (x, y) and click. Pass coord_width/coord_height if coordinates come from a downscaled screenshot."),
        QJsonObject{
            {QStringLiteral("x"), schemaProp(QStringLiteral("integer"), QStringLiteral("X coordinate"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Y coordinate"))},
            {QStringLiteral("button"), schemaProp(QStringLiteral("string"), QStringLiteral("Mouse button: left, right, middle, x1, or x2 (default left)"))},
            {QStringLiteral("count"), schemaProp(QStringLiteral("integer"), QStringLiteral("Click count 1..3 (default 1)"))},
            {QStringLiteral("modifiers"), schemaStringArray(QStringLiteral("Optional modifier keys held during click (cmd, ctrl, alt, shift)"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width of the coordinate space (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height of the coordinate space (default stream_height)"))},
        },
        {QStringLiteral("x"), QStringLiteral("y")},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_move"),
        QStringLiteral("Move the remote pointer to (x, y) without clicking."),
        QJsonObject{
            {QStringLiteral("x"), schemaProp(QStringLiteral("integer"), QStringLiteral("X coordinate"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Y coordinate"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        },
        {QStringLiteral("x"), QStringLiteral("y")},
        makeAnnotations(false, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_drag"),
        QStringLiteral("Press a mouse button at (from_x, from_y), drag smoothly to (to_x, to_y), and release (supports optional modifier keys)."),
        QJsonObject{
            {QStringLiteral("from_x"), schemaProp(QStringLiteral("integer"), QStringLiteral("Start X coordinate"))},
            {QStringLiteral("from_y"), schemaProp(QStringLiteral("integer"), QStringLiteral("Start Y coordinate"))},
            {QStringLiteral("to_x"), schemaProp(QStringLiteral("integer"), QStringLiteral("End X coordinate"))},
            {QStringLiteral("to_y"), schemaProp(QStringLiteral("integer"), QStringLiteral("End Y coordinate"))},
            {QStringLiteral("button"), schemaProp(QStringLiteral("string"), QStringLiteral("Mouse button: left, right, or middle (default left)"))},
            {QStringLiteral("steps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Intermediate drag steps 2..40 (default 10)"))},
            {QStringLiteral("modifiers"), schemaStringArray(QStringLiteral("Optional modifier keys held during drag (cmd, ctrl, alt, shift)"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        },
        {QStringLiteral("from_x"), QStringLiteral("from_y"), QStringLiteral("to_x"), QStringLiteral("to_y")},
        makeAnnotations(false, false, false)));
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
        },
        {},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_key"),
        QStringLiteral("Send a key or shortcut chord (e.g. 'Return', 'Tab', 'Escape', 'Cmd+L', 'Ctrl+C', 'Cmd+Shift+V', 'F1'..'F24', 'RShift', 'Numpad5', 'VolumeUp'). Supports tap, down, or up actions."),
        QJsonObject{
            {QStringLiteral("key"), schemaProp(QStringLiteral("string"), QStringLiteral("Key or modifier chord"))},
            {QStringLiteral("repeat"), schemaProp(QStringLiteral("integer"), QStringLiteral("Number of times to press 1..20 (default 1, tap only)"))},
            {QStringLiteral("action"), schemaProp(QStringLiteral("string"), QStringLiteral("Key action: tap (default), down, or up"))},
        },
        {QStringLiteral("key")},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_type_text"),
        QStringLiteral("Type UTF-8 text into the active remote window. method='auto' uses direct UTF-8 for short ASCII and clipboard paste (with backup/restore and OS-aware Cmd/Ctrl+V) for non-ASCII/long text."),
        QJsonObject{
            {QStringLiteral("text"), schemaProp(QStringLiteral("string"), QStringLiteral("UTF-8 text to type"))},
            {QStringLiteral("submit"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Press Return after typing (default false)"))},
            {QStringLiteral("method"), schemaProp(QStringLiteral("string"), QStringLiteral("Input method: auto (default), utf8, or paste"))},
        },
        {QStringLiteral("text")},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_touch"),
        QStringLiteral("Simulate native multi-touch input over DeskPort's touch channel (macOS VirtualHID, Linux uinput/Wayland/X11, Windows touch). Supports high-level gestures (tap, long_press, swipe, pinch) and raw phases (down, move, up, hover, cancel, cancel_all)."),
        QJsonObject{
            {QStringLiteral("action"), schemaProp(QStringLiteral("string"), QStringLiteral("tap, long_press, swipe, pinch, down, move, up, hover, hover_leave, cancel, or cancel_all"))},
            {QStringLiteral("x"), schemaProp(QStringLiteral("number"), QStringLiteral("X coordinate (pixels, or normalized 0..1 when coord_width=1 & coord_height=1)"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("number"), QStringLiteral("Y coordinate"))},
            {QStringLiteral("from_x"), schemaProp(QStringLiteral("number"), QStringLiteral("Start X for swipe"))},
            {QStringLiteral("from_y"), schemaProp(QStringLiteral("number"), QStringLiteral("Start Y for swipe"))},
            {QStringLiteral("to_x"), schemaProp(QStringLiteral("number"), QStringLiteral("End X for swipe"))},
            {QStringLiteral("to_y"), schemaProp(QStringLiteral("number"), QStringLiteral("End Y for swipe"))},
            {QStringLiteral("pointer_id"), schemaProp(QStringLiteral("integer"), QStringLiteral("Finger contact ID 0..15 for raw events (default 0)"))},
            {QStringLiteral("count"), schemaProp(QStringLiteral("integer"), QStringLiteral("Tap count 1..3 for tap (default 1)"))},
            {QStringLiteral("fingers"), schemaProp(QStringLiteral("integer"), QStringLiteral("Finger count 1..5 for swipe (default 1)"))},
            {QStringLiteral("steps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Interpolation steps 2..60 for swipe/pinch (default 12)"))},
            {QStringLiteral("duration_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Duration in ms for long_press/swipe/pinch (default 250)"))},
            {QStringLiteral("start_distance"), schemaProp(QStringLiteral("number"), QStringLiteral("Initial finger separation for pinch (0..1 normalized or >1 pixels; default 0.15)"))},
            {QStringLiteral("end_distance"), schemaProp(QStringLiteral("number"), QStringLiteral("Final finger separation for pinch (0..1 normalized or >1 pixels; default 0.45)"))},
            {QStringLiteral("pressure"), schemaProp(QStringLiteral("number"), QStringLiteral("Contact pressure 0..1 (default 1.0)"))},
            {QStringLiteral("contact_area_major"), schemaProp(QStringLiteral("number"), QStringLiteral("Optional normalized contact ellipse major axis 0..1"))},
            {QStringLiteral("contact_area_minor"), schemaProp(QStringLiteral("number"), QStringLiteral("Optional normalized contact ellipse minor axis 0..1"))},
            {QStringLiteral("rotation"), schemaProp(QStringLiteral("integer"), QStringLiteral("Optional contact rotation degrees 0..359"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width; pass 1 with coord_height=1 for normalized 0..1)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        },
        {QStringLiteral("action")},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_pen"),
        QStringLiteral("Simulate native stylus/tablet pen input with pressure, tilt, barrel rotation, eraser, and barrel buttons over DeskPort's pen channel (macOS, Linux, Windows). Supports tap, stroke, and raw phases (hover, down, move, up, hover_leave, cancel, button_only)."),
        QJsonObject{
            {QStringLiteral("action"), schemaProp(QStringLiteral("string"), QStringLiteral("tap, stroke, hover, down, move, up, hover_leave, cancel, or button_only"))},
            {QStringLiteral("tool"), schemaProp(QStringLiteral("string"), QStringLiteral("Tool type: pen (default), eraser, or unknown"))},
            {QStringLiteral("buttons"), schemaStringArray(QStringLiteral("Optional barrel buttons held: primary, secondary, tertiary"))},
            {QStringLiteral("x"), schemaProp(QStringLiteral("number"), QStringLiteral("X coordinate for tap or raw events"))},
            {QStringLiteral("y"), schemaProp(QStringLiteral("number"), QStringLiteral("Y coordinate for tap or raw events"))},
            {QStringLiteral("from_x"), schemaProp(QStringLiteral("number"), QStringLiteral("Optional start X for 2-point stroke"))},
            {QStringLiteral("from_y"), schemaProp(QStringLiteral("number"), QStringLiteral("Optional start Y for 2-point stroke"))},
            {QStringLiteral("to_x"), schemaProp(QStringLiteral("number"), QStringLiteral("Optional end X for 2-point stroke"))},
            {QStringLiteral("to_y"), schemaProp(QStringLiteral("number"), QStringLiteral("Optional end Y for 2-point stroke"))},
            {QStringLiteral("points"), QJsonObject{
                {QStringLiteral("type"), QStringLiteral("array")},
                {QStringLiteral("description"), QStringLiteral("Polyline vertices [{x, y, pressure?, tilt?, rotation?}, ...] for stroke")},
                {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
            }},
            {QStringLiteral("pressure"), schemaProp(QStringLiteral("number"), QStringLiteral("Pen tip pressure 0..1 (default 0.5)"))},
            {QStringLiteral("tilt"), schemaProp(QStringLiteral("integer"), QStringLiteral("Pen tilt angle from vertical in degrees 0..90"))},
            {QStringLiteral("rotation"), schemaProp(QStringLiteral("integer"), QStringLiteral("Barrel/azimuth rotation degrees 0..359"))},
            {QStringLiteral("steps"), schemaProp(QStringLiteral("integer"), QStringLiteral("Interpolation steps 2..80 for 2-point stroke (default 12)"))},
            {QStringLiteral("duration_ms"), schemaProp(QStringLiteral("integer"), QStringLiteral("Total stroke duration in ms 20..5000 (default 250)"))},
            {QStringLiteral("coord_width"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference width (default stream_width; pass 1 with coord_height=1 for normalized 0..1)"))},
            {QStringLiteral("coord_height"), schemaProp(QStringLiteral("integer"), QStringLiteral("Reference height (default stream_height)"))},
        },
        {QStringLiteral("action")},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_batch"),
        QStringLiteral("Execute a sequence of up to 32 DeskPort actions (click, move, drag, scroll, key, type_text, touch, pen, wait, clipboard_set, screenshot) in a single round-trip, optionally ending with a screenshot."),
        QJsonObject{
            {QStringLiteral("steps"), QJsonObject{
                {QStringLiteral("type"), QStringLiteral("array")},
                {QStringLiteral("description"), QStringLiteral("Ordered array of {tool, arguments?} objects (tool name with or without 'deskport_' prefix)")},
                {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}}},
            }},
            {QStringLiteral("screenshot_after"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Capture a fresh screenshot after all steps succeed (default false)"))},
            {QStringLiteral("screenshot_options"), QJsonObject{
                {QStringLiteral("type"), QStringLiteral("object")},
                {QStringLiteral("description"), QStringLiteral("Optional arguments for the trailing screenshot")},
            }},
            {QStringLiteral("continue_on_error"), schemaProp(QStringLiteral("boolean"), QStringLiteral("Continue remaining steps if one step fails (default false)"))},
        },
        {QStringLiteral("steps")},
        makeAnnotations(false, false, false)));
    tools.append(makeTool(
        QStringLiteral("deskport_clipboard_get"),
        QStringLiteral("Read UTF-8 text from the remote host clipboard over DeskPort's encrypted clipboard channel."),
        QJsonObject{}, {},
        makeAnnotations(true, false, true)));
    tools.append(makeTool(
        QStringLiteral("deskport_clipboard_set"),
        QStringLiteral("Write UTF-8 text to the remote host clipboard (ideal before Cmd+V / Ctrl+V for non-ASCII or long text)."),
        QJsonObject{
            {QStringLiteral("text"), schemaProp(QStringLiteral("string"), QStringLiteral("UTF-8 text to place on the remote clipboard"))},
        },
        {QStringLiteral("text")},
        makeAnnotations(false, false, true)));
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
    if (requested == QStringLiteral("2025-11-25") ||
        requested == QStringLiteral("2025-06-18") ||
        requested == QStringLiteral("2025-03-26") ||
        requested == QStringLiteral("2024-11-05")) {
        m_ProtocolVersion = requested;
    } else {
        m_ProtocolVersion = QStringLiteral("2025-03-26");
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
            "DeskPort MCP provides headless remote desktop control over paired remote DeskPort hosts, VMs, and VPS instances "
            "(local machine control is disabled). Call deskport_list_hosts then deskport_connect (defaults to low-load on_demand "
            "clean IDR keyframe capture with keep_awake enabled). Use deskport_screenshot (supports region crop), deskport_batch, "
            "deskport_resize, deskport_stream_mode, deskport_touch, deskport_pen, and optional read-only web viewer deskport_preview. "
            "Call deskport_disconnect when done.")},
    };
    return makeResult(id, result);
}

QJsonObject McpServer::handleToolCall(const QJsonValue& id, const QJsonObject& params) {
    if (!m_Backend) {
        return makeResult(id, makeToolError(QStringLiteral("MCP backend is unavailable.")));
    }
    const QString name = params.value(QStringLiteral("name")).toString();
    const QJsonObject args = params.value(QStringLiteral("arguments")).toObject();
    bool unknown = false;
    const QJsonObject res = executeTool(name, args, true, &unknown);
    if (unknown) {
        return makeError(id, kJsonRpcInvalidParams, QStringLiteral("Unknown tool '%1'.").arg(name));
    }
    return makeResult(id, res);
}

QJsonObject McpServer::executeTool(const QString& name, const QJsonObject& args, bool allowBatch, bool* outUnknownTool) {
    if (outUnknownTool) *outUnknownTool = false;
    QString err;

    if (name == QStringLiteral("deskport_list_hosts")) {
        std::vector<SavedHostSummary> hosts;
        if (!m_Backend->listHosts(&hosts, &err)) return makeToolError(err);
        QJsonArray arr;
        for (const auto& h : hosts) {
            QJsonArray addrs;
            for (const QString& a : h.addresses) addrs.append(a);
            QJsonObject entry{
                {QStringLiteral("name"), h.name},
                {QStringLiteral("host_id"), h.hostId},
                {QStringLiteral("addresses"), addrs},
                {QStringLiteral("binding_port"), int(h.bindingPort)},
                {QStringLiteral("host_port"), int(h.hostPort)},
            };
            if (!h.os.isEmpty()) entry.insert(QStringLiteral("os"), h.os);
            arr.append(entry);
        }
        const BackendCapabilities caps = m_Backend->capabilities();
        return makeToolText({
            {QStringLiteral("hosts"), arr},
            {QStringLiteral("capabilities"), QJsonObject{
                {QStringLiteral("remote_control"), caps.remoteControl},
                {QStringLiteral("local_control"), caps.localControl},
                {QStringLiteral("web_preview"), caps.webPreview},
                {QStringLiteral("touch_and_pen"), caps.touchAndPen},
                {QStringLiteral("on_demand_capture"), caps.onDemandCapture},
            }},
        });
    }
    if (name == QStringLiteral("deskport_status")) {
        return makeToolText(statusToJson(m_Backend->status()));
    }
    if (name == QStringLiteral("deskport_connect")) {
        ConnectParams cp;
        cp.target = args.value(QStringLiteral("target")).toString().trimmed();
        if (cp.target.isEmpty()) return makeToolError(QStringLiteral("Missing required argument 'target'."));
        cp.width = qBound(640, args.value(QStringLiteral("width")).toInt(1280), 3840);
        cp.height = qBound(360, args.value(QStringLiteral("height")).toInt(800), 2160);
        cp.scale = args.value(QStringLiteral("scale")).toInt(1) == 2 ? 2 : 1;
        if (args.contains(QStringLiteral("display_policy"))) {
            if (!parseDisplayPolicy(args.value(QStringLiteral("display_policy")).toString(), &cp.displayPolicy, &err)) {
                return makeToolError(err);
            }
            cp.displayPolicyExplicit = true;
        }
        if (args.contains(QStringLiteral("stream_mode"))) {
            if (!parseStreamMode(args.value(QStringLiteral("stream_mode")).toString(), &cp.streamMode, &err)) {
                return makeToolError(err);
            }
        }
        cp.fps = qBound(5, args.value(QStringLiteral("fps")).toInt(8), 30);
        cp.dataSaver = args.value(QStringLiteral("data_saver")).toBool(true);
        cp.keepAwake = args.value(QStringLiteral("keep_awake")).toBool(true);
        cp.keepAwakeIntervalSec = qBound(10, args.value(QStringLiteral("keep_awake_interval_sec")).toInt(45), 300);
        cp.allowTakeover = args.value(QStringLiteral("allow_takeover")).toBool(false);
        cp.appName = args.value(QStringLiteral("app_name")).toString(QStringLiteral("Desktop")).trimmed();
        if (cp.appName.isEmpty()) cp.appName = QStringLiteral("Desktop");
        SessionStatus st;
        if (!m_Backend->connectSession(cp, &st, &err)) return makeToolError(err);
        return makeToolText(statusToJson(st));
    }
    if (name == QStringLiteral("deskport_disconnect")) {
        if (!m_Backend->disconnectSession(&err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("disconnected"), true}});
    }
    if (name == QStringLiteral("deskport_resize")) {
        if (!args.contains(QStringLiteral("width")) || !args.contains(QStringLiteral("height"))) {
            return makeToolError(QStringLiteral("Missing required arguments 'width' and 'height'."));
        }
        ResizeParams rp;
        rp.width = qBound(640, args.value(QStringLiteral("width")).toInt(1280), 3840);
        rp.height = qBound(360, args.value(QStringLiteral("height")).toInt(800), 2160);
        if (args.contains(QStringLiteral("scale"))) {
            const int sc = args.value(QStringLiteral("scale")).toInt(1);
            if (sc != 1 && sc != 2) return makeToolError(QStringLiteral("Invalid scale (must be 1 or 2)."));
            rp.scale = sc;
        } else {
            rp.scale = m_Backend->status().scale == 2 ? 2 : 1;
        }
        SessionStatus st;
        if (!m_Backend->resizeDisplay(rp, &st, &err)) return makeToolError(err);
        return makeToolText(statusToJson(st));
    }
    if (name == QStringLiteral("deskport_stream_mode")) {
        StreamModeParams sp;
        if (args.contains(QStringLiteral("mode"))) {
            StreamMode mode = StreamMode::OnDemand;
            if (!parseStreamMode(args.value(QStringLiteral("mode")).toString(), &mode, &err)) {
                return makeToolError(err);
            }
            sp.mode = mode;
        }
        if (args.contains(QStringLiteral("fps"))) {
            sp.fps = qBound(5, args.value(QStringLiteral("fps")).toInt(8), 30);
        }
        if (args.contains(QStringLiteral("keep_awake"))) {
            sp.keepAwake = args.value(QStringLiteral("keep_awake")).toBool(true);
        }
        if (args.contains(QStringLiteral("keep_awake_interval_sec"))) {
            sp.keepAwakeIntervalSec = qBound(10, args.value(QStringLiteral("keep_awake_interval_sec")).toInt(45), 300);
        }
        if (!sp.mode.has_value() && !sp.fps.has_value() &&
            !sp.keepAwake.has_value() && !sp.keepAwakeIntervalSec.has_value()) {
            return makeToolError(QStringLiteral("Specify at least one of mode, fps, keep_awake, or keep_awake_interval_sec."));
        }
        SessionStatus st;
        if (!m_Backend->setStreamMode(sp, &st, &err)) return makeToolError(err);
        return makeToolText(statusToJson(st));
    }
    if (name == QStringLiteral("deskport_preview")) {
        const QString action = args.value(QStringLiteral("action")).toString(QStringLiteral("status")).trimmed().toLower();
        if (action != QStringLiteral("start") && action != QStringLiteral("stop") && action != QStringLiteral("status")) {
            return makeToolError(QStringLiteral("Unsupported preview action '%1' (use start, stop, or status).").arg(action));
        }
        const int rawPort = args.value(QStringLiteral("port")).toInt(0);
        if (rawPort < 0 || rawPort > 65535) {
            return makeToolError(QStringLiteral("Invalid preview port (0..65535)."));
        }
        PreviewStatus ps;
        if (!m_Backend->previewControl(action, quint16(rawPort), &ps, &err)) return makeToolError(err);
        return makeToolText(previewToJson(ps));
    }
    if (name == QStringLiteral("deskport_screenshot")) {
        ScreenshotParams sp;
        sp.format = args.value(QStringLiteral("format")).toString(QStringLiteral("png"));
        sp.maxWidth = qBound(0, args.value(QStringLiteral("max_width")).toInt(1280), 3840);
        sp.quality = qBound(10, args.value(QStringLiteral("quality")).toInt(85), 100);
        sp.waitMs = qBound(0, args.value(QStringLiteral("wait_ms")).toInt(0), 5000);
        sp.timeoutMs = qBound(250, args.value(QStringLiteral("timeout_ms")).toInt(4000), 15000);
        sp.fresh = args.value(QStringLiteral("fresh")).toBool(true);
        sp.wakeIfBlack = args.value(QStringLiteral("wake_if_black")).toBool(true);
        sp.includeImage = args.value(QStringLiteral("include_image")).toBool(true);
        sp.savePath = args.value(QStringLiteral("save_path")).toString().trimmed();
        if (args.contains(QStringLiteral("region")) && args.value(QStringLiteral("region")).isObject()) {
            const QJsonObject r = args.value(QStringLiteral("region")).toObject();
            if (!r.contains(QStringLiteral("x")) || !r.contains(QStringLiteral("y")) ||
                !r.contains(QStringLiteral("width")) || !r.contains(QStringLiteral("height"))) {
                return makeToolError(QStringLiteral("Region must specify x, y, width, and height."));
            }
            CropRegion cr;
            cr.x = r.value(QStringLiteral("x")).toInt();
            cr.y = r.value(QStringLiteral("y")).toInt();
            cr.width = r.value(QStringLiteral("width")).toInt();
            cr.height = r.value(QStringLiteral("height")).toInt();
            cr.coordWidth = r.value(QStringLiteral("coord_width")).toInt(0);
            cr.coordHeight = r.value(QStringLiteral("coord_height")).toInt(0);
            if (cr.width <= 0 || cr.height <= 0) {
                return makeToolError(QStringLiteral("Region width and height must be positive."));
            }
            sp.region = cr;
        }
        ScreenshotResult sr;
        if (!m_Backend->screenshot(sp, &sr, &err)) return makeToolError(err);
        QJsonObject meta{
            {QStringLiteral("stream_width"), sr.streamWidth},
            {QStringLiteral("stream_height"), sr.streamHeight},
            {QStringLiteral("image_width"), sr.imageWidth},
            {QStringLiteral("image_height"), sr.imageHeight},
            {QStringLiteral("decoded_frames"), qint64(sr.decodedFrames)},
            {QStringLiteral("is_keyframe"), sr.isKeyFrame},
            {QStringLiteral("stream_mode"), sr.streamMode},
            {QStringLiteral("video_paused"), sr.videoPaused},
            {QStringLiteral("woke_display"), sr.wokeDisplay},
            {QStringLiteral("wake_attempts"), sr.wakeAttempts},
            {QStringLiteral("is_black"), sr.isBlack},
        };
        if (sr.cropped) {
            meta.insert(QStringLiteral("crop"), QJsonObject{
                {QStringLiteral("x"), sr.cropX},
                {QStringLiteral("y"), sr.cropY},
                {QStringLiteral("width"), sr.cropWidth},
                {QStringLiteral("height"), sr.cropHeight},
            });
        }
        if (!sr.hint.isEmpty()) meta.insert(QStringLiteral("hint"), sr.hint);
        if (!sr.savedPath.isEmpty()) meta.insert(QStringLiteral("saved_path"), sr.savedPath);
        QJsonArray content;
        if (sp.includeImage) {
            content.append(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("image")},
                {QStringLiteral("data"), QString::fromLatin1(sr.imageBytes.toBase64())},
                {QStringLiteral("mimeType"), sr.mimeType},
            });
        }
        content.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("text"), QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact))},
        });
        return QJsonObject{{QStringLiteral("content"), content}};
    }
    if (name == QStringLiteral("deskport_wait")) {
        WaitParams wp;
        wp.ms = qBound(50, args.value(QStringLiteral("ms")).toInt(500), 10000);
        wp.waitForChange = args.value(QStringLiteral("wait_for_change")).toBool(false);
        wp.timeoutMs = qBound(250, args.value(QStringLiteral("timeout_ms")).toInt(5000), 15000);
        wp.pollMs = qBound(100, args.value(QStringLiteral("poll_ms")).toInt(300), 2000);
        const double thresh = args.value(QStringLiteral("change_threshold")).toDouble(0.01);
        wp.changeThreshold = qBound(0.001, std::isfinite(thresh) ? thresh : 0.01, 1.0);
        WaitResult wr;
        if (!m_Backend->waitScreen(wp, &wr, &err)) return makeToolError(err);
        return makeToolText({
            {QStringLiteral("ok"), true},
            {QStringLiteral("waited_ms"), wr.waitedMs},
            {QStringLiteral("changed"), wr.changed},
            {QStringLiteral("diff_ratio"), wr.diffRatio},
        });
    }
    if (name == QStringLiteral("deskport_click")) {
        if (!args.contains(QStringLiteral("x")) || !args.contains(QStringLiteral("y")))
            return makeToolError(QStringLiteral("Missing required arguments 'x' and 'y'."));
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
            return makeToolError(err);
        }
        if (!m_Backend->click(pt, button, count, mods, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("x"), pt.x}, {QStringLiteral("y"), pt.y}, {QStringLiteral("button"), button}, {QStringLiteral("count"), count}});
    }
    if (name == QStringLiteral("deskport_move")) {
        if (!args.contains(QStringLiteral("x")) || !args.contains(QStringLiteral("y")))
            return makeToolError(QStringLiteral("Missing required arguments 'x' and 'y'."));
        PointerTarget pt{
            args.value(QStringLiteral("x")).toInt(),
            args.value(QStringLiteral("y")).toInt(),
            args.value(QStringLiteral("coord_width")).toInt(0),
            args.value(QStringLiteral("coord_height")).toInt(0),
        };
        if (!m_Backend->move(pt, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("x"), pt.x}, {QStringLiteral("y"), pt.y}});
    }
    if (name == QStringLiteral("deskport_drag")) {
        if (!args.contains(QStringLiteral("from_x")) || !args.contains(QStringLiteral("from_y")) ||
            !args.contains(QStringLiteral("to_x")) || !args.contains(QStringLiteral("to_y"))) {
            return makeToolError(QStringLiteral("Missing required drag coordinates."));
        }
        const int cw = args.value(QStringLiteral("coord_width")).toInt(0);
        const int ch = args.value(QStringLiteral("coord_height")).toInt(0);
        PointerTarget from{args.value(QStringLiteral("from_x")).toInt(), args.value(QStringLiteral("from_y")).toInt(), cw, ch};
        PointerTarget to{args.value(QStringLiteral("to_x")).toInt(), args.value(QStringLiteral("to_y")).toInt(), cw, ch};
        const QString button = args.value(QStringLiteral("button")).toString(QStringLiteral("left")).trimmed().toLower();
        const int steps = qBound(2, args.value(QStringLiteral("steps")).toInt(10), 40);
        char mods = 0;
        if (args.contains(QStringLiteral("modifiers")) &&
            !parseModifierList(args.value(QStringLiteral("modifiers")).toArray(), &mods, &err)) {
            return makeToolError(err);
        }
        if (!m_Backend->drag(from, to, button, steps, mods, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}});
    }
    if (name == QStringLiteral("deskport_scroll")) {
        const int dy = args.value(QStringLiteral("delta_y")).toInt(0);
        const int dx = args.value(QStringLiteral("delta_x")).toInt(0);
        if (dy == 0 && dx == 0) return makeToolError(QStringLiteral("Specify non-zero delta_y or delta_x."));
        std::optional<PointerTarget> pos;
        if (args.contains(QStringLiteral("x")) && args.contains(QStringLiteral("y"))) {
            pos = PointerTarget{
                args.value(QStringLiteral("x")).toInt(),
                args.value(QStringLiteral("y")).toInt(),
                args.value(QStringLiteral("coord_width")).toInt(0),
                args.value(QStringLiteral("coord_height")).toInt(0),
            };
        }
        if (!m_Backend->scroll(pos, dy, dx, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("delta_y"), dy}, {QStringLiteral("delta_x"), dx}});
    }
    if (name == QStringLiteral("deskport_key")) {
        const QString spec = args.value(QStringLiteral("key")).toString();
        KeySpec ks;
        if (!parseKeySpec(spec, &ks, &err)) return makeToolError(err);
        const QString action = args.value(QStringLiteral("action")).toString(QStringLiteral("tap")).trimmed().toLower();
        if (action != QStringLiteral("tap") && action != QStringLiteral("down") && action != QStringLiteral("up")) {
            return makeToolError(QStringLiteral("Unsupported key action '%1' (use tap, down, or up).").arg(action));
        }
        const int repeat = action == QStringLiteral("tap") ? qBound(1, args.value(QStringLiteral("repeat")).toInt(1), 20) : 1;
        if (!m_Backend->pressKey(ks, repeat, action, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("key"), spec}, {QStringLiteral("action"), action}, {QStringLiteral("repeat"), repeat}});
    }
    if (name == QStringLiteral("deskport_type_text")) {
        if (!args.contains(QStringLiteral("text")) || !args.value(QStringLiteral("text")).isString())
            return makeToolError(QStringLiteral("Missing required string argument 'text'."));
        const QString text = args.value(QStringLiteral("text")).toString();
        const bool submit = args.value(QStringLiteral("submit")).toBool(false);
        const QString method = args.value(QStringLiteral("method")).toString(QStringLiteral("auto")).trimmed().toLower();
        if (method != QStringLiteral("auto") && method != QStringLiteral("utf8") && method != QStringLiteral("paste")) {
            return makeToolError(QStringLiteral("Unsupported type method '%1' (use auto, utf8, or paste).").arg(method));
        }
        if (!m_Backend->typeText(text, submit, method, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("length"), int(text.size())}, {QStringLiteral("submit"), submit}, {QStringLiteral("method"), method}});
    }
    if (name == QStringLiteral("deskport_touch")) {
        TouchParams tp;
        tp.action = args.value(QStringLiteral("action")).toString().trimmed().toLower();
        static const QStringList kValidActions = {
            QStringLiteral("tap"), QStringLiteral("long_press"), QStringLiteral("swipe"), QStringLiteral("pinch"),
            QStringLiteral("down"), QStringLiteral("move"), QStringLiteral("up"),
            QStringLiteral("hover"), QStringLiteral("hover_leave"), QStringLiteral("cancel"), QStringLiteral("cancel_all"),
        };
        if (!kValidActions.contains(tp.action)) {
            return makeToolError(QStringLiteral("Unsupported touch action '%1'.").arg(tp.action));
        }
        const int cw = args.value(QStringLiteral("coord_width")).toInt(0);
        const int ch = args.value(QStringLiteral("coord_height")).toInt(0);
        const double pressure = args.value(QStringLiteral("pressure")).toDouble(1.0);
        const float pClamped = float(qBound(0.0, std::isfinite(pressure) ? pressure : 1.0, 1.0));
        const float areaMaj = float(qBound(0.0, args.value(QStringLiteral("contact_area_major")).toDouble(0.0), 1.0));
        const float areaMin = float(qBound(0.0, args.value(QStringLiteral("contact_area_minor")).toDouble(double(areaMaj)), 1.0));
        uint16_t rot = LI_ROT_UNKNOWN;
        if (args.contains(QStringLiteral("rotation"))) {
            const double r = args.value(QStringLiteral("rotation")).toDouble(-1.0);
            if (std::isfinite(r) && r >= 0.0 && r <= 359.0) rot = uint16_t(std::lround(r));
        }
        tp.pointerId = uint32_t(qBound(0, args.value(QStringLiteral("pointer_id")).toInt(0), 15));
        tp.count = qBound(1, args.value(QStringLiteral("count")).toInt(1), 3);
        tp.fingers = qBound(1, args.value(QStringLiteral("fingers")).toInt(1), 5);
        tp.steps = qBound(2, args.value(QStringLiteral("steps")).toInt(12), 60);
        tp.durationMs = qBound(30, args.value(QStringLiteral("duration_ms")).toInt(tp.action == QStringLiteral("long_press") ? 650 : 250), 5000);
        tp.startDistance = args.value(QStringLiteral("start_distance")).toDouble(0.15);
        tp.endDistance = args.value(QStringLiteral("end_distance")).toDouble(0.45);
        if (!std::isfinite(tp.startDistance) || tp.startDistance <= 0.0 ||
            !std::isfinite(tp.endDistance) || tp.endDistance <= 0.0) {
            return makeToolError(QStringLiteral("Pinch distances must be positive finite numbers."));
        }
        tp.point = TouchPoint{args.value(QStringLiteral("x")).toDouble(), args.value(QStringLiteral("y")).toDouble(),
                              cw, ch, pClamped, areaMaj, areaMin, rot};
        if (tp.action == QStringLiteral("swipe")) {
            if (!args.contains(QStringLiteral("from_x")) || !args.contains(QStringLiteral("from_y")) ||
                !args.contains(QStringLiteral("to_x")) || !args.contains(QStringLiteral("to_y"))) {
                return makeToolError(QStringLiteral("Swipe requires from_x, from_y, to_x, and to_y."));
            }
            tp.point.x = args.value(QStringLiteral("from_x")).toDouble();
            tp.point.y = args.value(QStringLiteral("from_y")).toDouble();
            tp.to = TouchPoint{args.value(QStringLiteral("to_x")).toDouble(), args.value(QStringLiteral("to_y")).toDouble(),
                               cw, ch, pClamped, areaMaj, areaMin, rot};
        } else if (tp.action != QStringLiteral("cancel") && tp.action != QStringLiteral("cancel_all")) {
            if (!args.contains(QStringLiteral("x")) || !args.contains(QStringLiteral("y"))) {
                return makeToolError(QStringLiteral("Touch action '%1' requires x and y coordinates.").arg(tp.action));
            }
        }
        if (!m_Backend->touch(tp, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("action"), tp.action}});
    }
    if (name == QStringLiteral("deskport_pen")) {
        PenParams pp;
        pp.action = args.value(QStringLiteral("action")).toString().trimmed().toLower();
        static const QStringList kValidPenActions = {
            QStringLiteral("tap"), QStringLiteral("stroke"), QStringLiteral("hover"),
            QStringLiteral("down"), QStringLiteral("move"), QStringLiteral("up"),
            QStringLiteral("hover_leave"), QStringLiteral("cancel"), QStringLiteral("button_only"),
        };
        if (!kValidPenActions.contains(pp.action)) {
            return makeToolError(QStringLiteral("Unsupported pen action '%1'.").arg(pp.action));
        }
        pp.tool = args.value(QStringLiteral("tool")).toString(QStringLiteral("pen")).trimmed().toLower();
        if (pp.tool != QStringLiteral("pen") && pp.tool != QStringLiteral("eraser") && pp.tool != QStringLiteral("unknown")) {
            return makeToolError(QStringLiteral("Unsupported pen tool '%1' (use pen, eraser, or unknown).").arg(pp.tool));
        }
        if (args.contains(QStringLiteral("buttons")) &&
            !parsePenButtons(args.value(QStringLiteral("buttons")).toArray(), &pp.buttons, &err)) {
            return makeToolError(err);
        }
        pp.coordWidth = args.value(QStringLiteral("coord_width")).toInt(0);
        pp.coordHeight = args.value(QStringLiteral("coord_height")).toInt(0);
        pp.steps = qBound(2, args.value(QStringLiteral("steps")).toInt(12), 80);
        pp.durationMs = qBound(20, args.value(QStringLiteral("duration_ms")).toInt(250), 5000);

        if (pp.action == QStringLiteral("stroke")) {
            if (args.contains(QStringLiteral("points")) && args.value(QStringLiteral("points")).isArray()) {
                const QJsonArray pts = args.value(QStringLiteral("points")).toArray();
                if (pts.size() < 2 || pts.size() > 256) {
                    return makeToolError(QStringLiteral("Pen stroke 'points' must contain between 2 and 256 vertices."));
                }
                for (const QJsonValue& v : pts) {
                    PenPoint pt;
                    if (!parsePenPointObj(v.toObject(), &pt, &err)) return makeToolError(err);
                    pp.points.push_back(pt);
                }
            } else if (args.contains(QStringLiteral("from_x")) && args.contains(QStringLiteral("from_y")) &&
                       args.contains(QStringLiteral("to_x")) && args.contains(QStringLiteral("to_y"))) {
                PenPoint startPt;
                startPt.x = args.value(QStringLiteral("from_x")).toDouble();
                startPt.y = args.value(QStringLiteral("from_y")).toDouble();
                startPt.pressure = float(qBound(0.0, args.value(QStringLiteral("pressure")).toDouble(0.5), 1.0));
                if (args.contains(QStringLiteral("tilt"))) {
                    const double t = args.value(QStringLiteral("tilt")).toDouble(-1.0);
                    if (std::isfinite(t) && t >= 0.0 && t <= 90.0) startPt.tilt = uint8_t(std::lround(t));
                }
                if (args.contains(QStringLiteral("rotation"))) {
                    const double r = args.value(QStringLiteral("rotation")).toDouble(-1.0);
                    if (std::isfinite(r) && r >= 0.0 && r <= 359.0) startPt.rotation = uint16_t(std::lround(r));
                }
                PenPoint endPt = startPt;
                endPt.x = args.value(QStringLiteral("to_x")).toDouble();
                endPt.y = args.value(QStringLiteral("to_y")).toDouble();
                pp.points.push_back(startPt);
                pp.points.push_back(endPt);
            } else {
                return makeToolError(QStringLiteral("Pen stroke requires 'points' array or from_x/from_y/to_x/to_y."));
            }
        } else if (pp.action != QStringLiteral("cancel") && pp.action != QStringLiteral("button_only")) {
            if (!parsePenPointObj(args, &pp.point, &err)) return makeToolError(err);
        }
        if (!m_Backend->pen(pp, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("action"), pp.action}, {QStringLiteral("tool"), pp.tool}});
    }
    if (name == QStringLiteral("deskport_batch")) {
        if (!allowBatch) {
            return makeToolError(QStringLiteral("Nested deskport_batch is not allowed."));
        }
        const QJsonArray steps = args.value(QStringLiteral("steps")).toArray();
        if (steps.isEmpty() || steps.size() > kMaxBatchSteps) {
            return makeToolError(QStringLiteral("Batch 'steps' must contain between 1 and %1 items.").arg(kMaxBatchSteps));
        }
        const bool continueOnError = args.value(QStringLiteral("continue_on_error")).toBool(false);
        const bool screenshotAfter = args.value(QStringLiteral("screenshot_after")).toBool(false);
        QJsonArray results;
        QJsonObject lastImage;
        bool anyError = false;
        int completed = 0;

        for (int i = 0; i < steps.size(); ++i) {
            const QJsonObject step = steps.at(i).toObject();
            QString toolName = step.value(QStringLiteral("tool")).toString().trimmed();
            if (toolName.isEmpty()) {
                anyError = true;
                results.append(QJsonObject{{QStringLiteral("index"), i}, {QStringLiteral("error"), QStringLiteral("Missing step 'tool'.")}});
                if (!continueOnError) break;
                continue;
            }
            if (!toolName.startsWith(QStringLiteral("deskport_"))) {
                toolName.prepend(QStringLiteral("deskport_"));
            }
            const QJsonObject stepArgs = step.value(QStringLiteral("arguments")).toObject();
            bool unknownStep = false;
            const QJsonObject stepRes = executeTool(toolName, stepArgs, false, &unknownStep);
            if (unknownStep) {
                anyError = true;
                results.append(QJsonObject{{QStringLiteral("index"), i}, {QStringLiteral("tool"), toolName}, {QStringLiteral("error"), QStringLiteral("Unknown tool.")}});
                if (!continueOnError) break;
                continue;
            }
            const bool failed = stepRes.value(QStringLiteral("isError")).toBool(false);
            QJsonObject entry{{QStringLiteral("index"), i}, {QStringLiteral("tool"), toolName}, {QStringLiteral("ok"), !failed}};
            const QJsonArray content = stepRes.value(QStringLiteral("content")).toArray();
            for (const QJsonValue& c : content) {
                const QJsonObject co = c.toObject();
                if (co.value(QStringLiteral("type")).toString() == QStringLiteral("image")) {
                    lastImage = co;
                } else if (co.value(QStringLiteral("type")).toString() == QStringLiteral("text")) {
                    const QJsonDocument parsed = QJsonDocument::fromJson(co.value(QStringLiteral("text")).toString().toUtf8());
                    if (parsed.isObject()) entry.insert(QStringLiteral("result"), parsed.object());
                }
            }
            results.append(entry);
            if (failed) {
                anyError = true;
                if (!continueOnError) break;
            } else {
                ++completed;
            }
        }

        if (screenshotAfter && !anyError) {
            bool ignoredUnknown = false;
            const QJsonObject shotRes = executeTool(QStringLiteral("deskport_screenshot"),
                                                    args.value(QStringLiteral("screenshot_options")).toObject(),
                                                    false, &ignoredUnknown);
            if (shotRes.value(QStringLiteral("isError")).toBool(false)) {
                anyError = true;
                results.append(QJsonObject{{QStringLiteral("tool"), QStringLiteral("deskport_screenshot")}, {QStringLiteral("ok"), false}});
            } else {
                for (const QJsonValue& c : shotRes.value(QStringLiteral("content")).toArray()) {
                    const QJsonObject co = c.toObject();
                    if (co.value(QStringLiteral("type")).toString() == QStringLiteral("image")) {
                        lastImage = co;
                    } else if (co.value(QStringLiteral("type")).toString() == QStringLiteral("text")) {
                        const QJsonDocument parsed = QJsonDocument::fromJson(co.value(QStringLiteral("text")).toString().toUtf8());
                        if (parsed.isObject()) {
                            results.append(QJsonObject{{QStringLiteral("tool"), QStringLiteral("deskport_screenshot")}, {QStringLiteral("ok"), true}, {QStringLiteral("result"), parsed.object()}});
                        }
                    }
                }
            }
        }

        QJsonObject summary{
            {QStringLiteral("ok"), !anyError},
            {QStringLiteral("completed_steps"), completed},
            {QStringLiteral("total_steps"), int(steps.size())},
            {QStringLiteral("steps"), results},
        };
        QJsonArray content;
        if (!lastImage.isEmpty()) content.append(lastImage);
        content.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("text"), QString::fromUtf8(QJsonDocument(summary).toJson(QJsonDocument::Compact))},
        });
        QJsonObject out{{QStringLiteral("content"), content}};
        if (anyError) out.insert(QStringLiteral("isError"), true);
        return out;
    }
    if (name == QStringLiteral("deskport_clipboard_get")) {
        QString text;
        if (!m_Backend->clipboardGet(&text, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("text"), text}});
    }
    if (name == QStringLiteral("deskport_clipboard_set")) {
        if (!args.contains(QStringLiteral("text")) || !args.value(QStringLiteral("text")).isString())
            return makeToolError(QStringLiteral("Missing required string argument 'text'."));
        const QString text = args.value(QStringLiteral("text")).toString();
        if (!m_Backend->clipboardSet(text, &err)) return makeToolError(err);
        return makeToolText({{QStringLiteral("ok"), true}, {QStringLiteral("length"), int(text.size())}});
    }
    if (outUnknownTool) *outUnknownTool = true;
    return {};
}

} // namespace DeskPortMcp
