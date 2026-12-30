#include "mcp/mcppreview.h"
#include "mcp/mcpprotocol.h"
#include "mcp/mcprouter.h"

#include <Limelight.h>
#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QtTest/QtTest>
#include <atomic>
#include <vector>

namespace {

class MockMcpBackend final : public DeskPortMcp::McpBackend {
public:
    bool failNext = false;
    bool connected = false;
    DeskPortMcp::ConnectParams lastConnect;
    DeskPortMcp::ResizeParams lastResize;
    DeskPortMcp::StreamModeParams lastStreamMode;
    DeskPortMcp::ScreenshotParams lastScreenshot;
    DeskPortMcp::WaitParams lastWait;
    DeskPortMcp::PointerTarget lastClickPos;
    QString lastClickButton;
    int lastClickCount = 0;
    char lastClickMods = 0;
    DeskPortMcp::PointerTarget lastDragFrom;
    DeskPortMcp::PointerTarget lastDragTo;
    int lastDragSteps = 0;
    char lastDragMods = 0;
    int lastScrollY = 0;
    int lastScrollX = 0;
    DeskPortMcp::KeySpec lastKey;
    int lastKeyRepeat = 0;
    QString lastKeyAction;
    QString lastTyped;
    bool lastSubmit = false;
    QString lastTypeMethod;
    DeskPortMcp::TouchParams lastTouch;
    DeskPortMcp::PenParams lastPen;
    QString clipboardText = QStringLiteral("initial clip");
    int curW = 1280;
    int curH = 800;
    int curScale = 1;
    QString curStreamMode = QStringLiteral("on_demand");
    bool curVideoPaused = true;
    bool curKeepAwake = true;
    int curKeepAwakeSec = 45;
    DeskPortMcp::PreviewStatus curPreview;

    DeskPortMcp::BackendCapabilities capabilities() const override {
        return {true, false, true, true, true};
    }

    bool listHosts(std::vector<DeskPortMcp::SavedHostSummary>* out, QString* error) override {
        if (failNext) { failNext = false; *error = QStringLiteral("store error"); return false; }
        DeskPortMcp::SavedHostSummary h;
        h.name = QStringLiteral("lab-vm");
        h.hostId = QStringLiteral("00000000-0000-4000-8000-000000000001");
        h.os = QStringLiteral("macOS 26.6");
        h.addresses = {QStringLiteral("198.51.100.10")};
        h.bindingPort = 48991;
        h.hostPort = 47989;
        out->push_back(h);
        return true;
    }

    DeskPortMcp::SessionStatus status() const override {
        DeskPortMcp::SessionStatus st;
        st.connected = connected;
        st.targetKind = QStringLiteral("remote");
        st.hostName = connected ? QStringLiteral("lab-vm") : QString();
        st.hostId = connected ? QStringLiteral("00000000-0000-4000-8000-000000000001") : QString();
        st.hostOs = connected ? QStringLiteral("macOS 26.6") : QString();
        st.address = connected ? QStringLiteral("198.51.100.10") : QString();
        st.streamWidth = connected ? curW : 0;
        st.streamHeight = connected ? curH : 0;
        st.scale = curScale;
        st.targetFps = 8;
        st.dataSaver = true;
        st.displayPolicy = DeskPortMcp::displayPolicyToString(lastConnect.displayPolicy);
        st.streamMode = curStreamMode;
        st.videoPaused = connected && curVideoPaused;
        st.videoPauseSupported = true;
        st.keepAwake = curKeepAwake;
        st.keepAwakeIntervalSec = curKeepAwakeSec;
        st.penTouchSupported = connected;
        st.decodedFrames = connected ? 42 : 0;
        st.keyFramesDecoded = connected ? 5 : 0;
        st.droppedCorruptFrames = 0;
        st.clipboardReady = connected;
        st.preview = curPreview;
        return st;
    }

    bool connectSession(const DeskPortMcp::ConnectParams& params,
                        DeskPortMcp::SessionStatus* out, QString* error) override {
        if (failNext) { failNext = false; *error = QStringLiteral("host busy"); return false; }
        lastConnect = params;
        curW = params.width;
        curH = params.height;
        curScale = params.scale;
        curStreamMode = DeskPortMcp::streamModeToString(params.streamMode);
        curVideoPaused = (params.streamMode == DeskPortMcp::StreamMode::OnDemand);
        curKeepAwake = params.keepAwake;
        curKeepAwakeSec = params.keepAwakeIntervalSec;
        connected = true;
        *out = status();
        return true;
    }

    bool disconnectSession(QString* /*error*/) override {
        connected = false;
        return true;
    }

    bool resizeDisplay(const DeskPortMcp::ResizeParams& params,
                       DeskPortMcp::SessionStatus* out, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastResize = params;
        curW = params.width;
        curH = params.height;
        curScale = params.scale;
        *out = status();
        return true;
    }

    bool setStreamMode(const DeskPortMcp::StreamModeParams& params,
                       DeskPortMcp::SessionStatus* out, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastStreamMode = params;
        if (params.mode.has_value()) {
            curStreamMode = DeskPortMcp::streamModeToString(*params.mode);
            curVideoPaused = (*params.mode == DeskPortMcp::StreamMode::OnDemand);
        }
        if (params.keepAwake.has_value()) curKeepAwake = *params.keepAwake;
        if (params.keepAwakeIntervalSec.has_value()) curKeepAwakeSec = *params.keepAwakeIntervalSec;
        *out = status();
        return true;
    }

    bool previewControl(const QString& action, quint16 port,
                        DeskPortMcp::PreviewStatus* out, QString* /*error*/) override {
        if (action == QStringLiteral("start")) {
            curPreview.active = true;
            curPreview.port = port > 0 ? port : 55123;
            curPreview.url = QStringLiteral("http://127.0.0.1:%1/?token=mock").arg(curPreview.port);
        } else if (action == QStringLiteral("stop")) {
            curPreview = {};
        }
        *out = curPreview;
        return true;
    }

    bool screenshot(const DeskPortMcp::ScreenshotParams& params,
                    DeskPortMcp::ScreenshotResult* out, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastScreenshot = params;
        std::vector<uint8_t> rgb(size_t(160) * size_t(100) * 3u, 180);
        int cx = 0, cy = 0, cw = 0, ch = 0;
        if (!DeskPortMcp::encodeRgb24Image(rgb.data(), 160, 100, params.maxWidth,
                                           params.format, params.quality,
                                           &out->imageBytes, &out->imageWidth, &out->imageHeight,
                                           &out->mimeType, error, params.region, &cx, &cy, &cw, &ch)) {
            return false;
        }
        out->streamWidth = curW;
        out->streamHeight = curH;
        out->cropped = params.region.has_value();
        out->cropX = cx;
        out->cropY = cy;
        out->cropWidth = cw;
        out->cropHeight = ch;
        out->decodedFrames = 42;
        out->isKeyFrame = true;
        out->streamMode = curStreamMode;
        out->videoPaused = curVideoPaused;
        out->wokeDisplay = false;
        out->wakeAttempts = 0;
        out->isBlack = false;
        return true;
    }

    bool waitScreen(const DeskPortMcp::WaitParams& params,
                    DeskPortMcp::WaitResult* out, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastWait = params;
        out->waitedMs = params.ms;
        out->changed = params.waitForChange;
        out->diffRatio = params.waitForChange ? 0.12 : 0.0;
        return true;
    }

    bool click(const DeskPortMcp::PointerTarget& pos, const QString& button, int count,
               char modifiers, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastClickPos = pos;
        lastClickButton = button;
        lastClickCount = count;
        lastClickMods = modifiers;
        return true;
    }

    bool move(const DeskPortMcp::PointerTarget& pos, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastClickPos = pos;
        return true;
    }

    bool drag(const DeskPortMcp::PointerTarget& from, const DeskPortMcp::PointerTarget& to,
              const QString& /*button*/, int steps, char modifiers, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastDragFrom = from;
        lastDragTo = to;
        lastDragSteps = steps;
        lastDragMods = modifiers;
        return true;
    }

    bool scroll(const std::optional<DeskPortMcp::PointerTarget>& pos,
                int deltaY, int deltaX, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        if (pos) lastClickPos = *pos;
        lastScrollY = deltaY;
        lastScrollX = deltaX;
        return true;
    }

    bool pressKey(const DeskPortMcp::KeySpec& key, int repeat, const QString& action, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastKey = key;
        lastKeyRepeat = repeat;
        lastKeyAction = action;
        return true;
    }

    bool typeText(const QString& text, bool submit, const QString& method, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastTyped = text;
        lastSubmit = submit;
        lastTypeMethod = method;
        return true;
    }

    bool touch(const DeskPortMcp::TouchParams& params, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastTouch = params;
        return true;
    }

    bool pen(const DeskPortMcp::PenParams& params, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastPen = params;
        return true;
    }

    bool clipboardGet(QString* outText, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        *outText = clipboardText;
        return true;
    }

    bool clipboardSet(const QString& text, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        clipboardText = text;
        return true;
    }
};

QByteArray httpGet(quint16 port, const QString& pathAndQuery, int readTimeoutMs = 2000) {
    QTcpSocket sock;
    sock.connectToHost(QStringLiteral("127.0.0.1"), port);
    if (!sock.waitForConnected(2000)) return {};
    const QByteArray req = "GET " + pathAndQuery.toUtf8() + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    sock.write(req);
    sock.waitForBytesWritten(1000);
    QByteArray response;
    QElapsedTimer t;
    t.start();
    while (sock.state() != QAbstractSocket::UnconnectedState && t.elapsed() < readTimeoutMs) {
        if (sock.waitForReadyRead(100)) {
            response += sock.readAll();
        }
    }
    response += sock.readAll();
    return response;
}

} // namespace

class McpServerTests : public QObject {
    Q_OBJECT
private slots:
    void keySpecParsing() {
        DeskPortMcp::KeySpec ks;
        QString err;

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Return"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0x0D));
        QCOMPARE(ks.modifiers, char(0));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Cmd+L"), &ks, &err));
        QCOMPARE(ks.vkCode, short('L'));
        QCOMPARE(ks.modifiers, char(MODIFIER_META));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Ctrl+Shift+V"), &ks, &err));
        QCOMPARE(ks.vkCode, short('V'));
        QCOMPARE(ks.modifiers, char(MODIFIER_CTRL | MODIFIER_SHIFT));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Alt+Tab"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0x09));
        QCOMPARE(ks.modifiers, char(MODIFIER_ALT));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("F12"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0x7B));
        QCOMPARE(ks.modifiers, char(0));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Cmd++"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0xBB));
        QVERIFY(ks.modifiers & MODIFIER_META);

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("RShift"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0xA1));
        QCOMPARE(ks.modifiers, char(0));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Numpad7"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0x67));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("VolumeUp"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0xAF));

        QVERIFY(DeskPortMcp::parseKeySpec(QStringLiteral("Equal"), &ks, &err));
        QCOMPARE(ks.vkCode, short(0xBB));
        QCOMPARE(ks.modifiers, char(0));

        QVERIFY(!DeskPortMcp::parseKeySpec(QStringLiteral(""), &ks, &err));
        QVERIFY(!DeskPortMcp::parseKeySpec(QStringLiteral("BogusMod+A"), &ks, &err));
        QVERIFY(!DeskPortMcp::parseKeySpec(QStringLiteral("Cmd+NotAKey"), &ks, &err));
    }

    void localTargetDetectionAndRouterPolicy() {
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("local")));
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("SELF")));
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("localhost")));
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("127.0.0.1")));
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("127.0.0.1:48991")));
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("::1")));
        QVERIFY(DeskPortMcp::isLocalTargetSpec(QStringLiteral("[::1]:48991")));
        QVERIFY(!DeskPortMcp::isLocalTargetSpec(QStringLiteral("lab-vm")));
        QVERIFY(!DeskPortMcp::isLocalTargetSpec(QStringLiteral("198.51.100.10")));

        MockMcpBackend remote;
        DeskPortMcp::McpBackendRouter router(&remote, nullptr);
        QVERIFY(router.capabilities().remoteControl);
        QVERIFY(!router.capabilities().localControl);

        DeskPortMcp::ConnectParams cp;
        cp.target = QStringLiteral("local");
        DeskPortMcp::SessionStatus st;
        QString err;
        QVERIFY(!router.connectSession(cp, &st, &err));
        QVERIFY(err.contains(QStringLiteral("disabled"), Qt::CaseInsensitive));

        cp.target = QStringLiteral("127.0.0.1");
        err.clear();
        QVERIFY(!router.connectSession(cp, &st, &err));
        QVERIFY(err.contains(QStringLiteral("disabled"), Qt::CaseInsensitive));

        cp.target = QStringLiteral("lab-vm");
        QVERIFY(router.connectSession(cp, &st, &err));
        QVERIFY(st.connected);
    }

    void blackFrameRegionCropAndDiff() {
        std::vector<uint8_t> black(64 * 36 * 3, 0);
        QVERIFY(DeskPortMcp::isMostlyBlackRgb24(black.data(), 64, 36));

        std::vector<uint8_t> bright(160 * 100 * 3, 0);
        for (size_t i = 0; i < bright.size(); i += 3) {
            bright[i] = 40;
            bright[i + 1] = 120;
            bright[i + 2] = 200;
        }
        QVERIFY(!DeskPortMcp::isMostlyBlackRgb24(bright.data(), 160, 100));
        QCOMPARE(DeskPortMcp::computeRgb24DiffRatio(bright.data(), bright.data(), 160, 100), 0.0);

        std::vector<uint8_t> altered = bright;
        for (size_t i = 0; i < altered.size() / 2; i += 3) altered[i] = 240;
        QVERIFY(DeskPortMcp::computeRgb24DiffRatio(bright.data(), altered.data(), 160, 100) > 0.4);

        DeskPortMcp::CropRegion crop{20, 10, 60, 40, 160, 100};
        QByteArray pngBytes;
        int outW = 0, outH = 0, cx = 0, cy = 0, cw = 0, ch = 0;
        QString mime, err;
        QVERIFY(DeskPortMcp::encodeRgb24Image(bright.data(), 160, 100, 1280,
                                              QStringLiteral("png"), 85,
                                              &pngBytes, &outW, &outH, &mime, &err,
                                              crop, &cx, &cy, &cw, &ch));
        QCOMPARE(cx, 20);
        QCOMPARE(cy, 10);
        QCOMPARE(cw, 60);
        QCOMPARE(ch, 40);
        QCOMPARE(outW, 60);
        QCOMPARE(outH, 40);
        QCOMPARE(mime, QStringLiteral("image/png"));
        QImage decoded;
        QVERIFY(decoded.loadFromData(pngBytes, "PNG"));
        QCOMPARE(decoded.width(), 60);
        QCOMPARE(decoded.height(), 40);
    }

    void coordinateMappingAndNormalization() {
        int x = 0, y = 0;
        DeskPortMcp::mapCoordinates(320, 200, 640, 400, 1280, 800, &x, &y);
        QCOMPARE(x, 640);
        QCOMPARE(y, 400);

        float nx = 0.0f, ny = 0.0f;
        DeskPortMcp::mapNormalizedCoordinates(640.0, 400.0, 1280, 800, 1280, 800, &nx, &ny);
        QVERIFY(qAbs(nx - 0.5f) < 0.001f);
        QVERIFY(qAbs(ny - 0.5f) < 0.001f);

        DeskPortMcp::mapNormalizedCoordinates(0.25, 0.75, 1, 1, 1280, 800, &nx, &ny);
        QVERIFY(qAbs(nx - 0.25f) < 0.001f);
        QVERIFY(qAbs(ny - 0.75f) < 0.001f);
    }

    void fullProtocolFlowWithTouchPenResizePreviewAndBatch() {
        MockMcpBackend remote;
        DeskPortMcp::McpBackendRouter router(&remote, nullptr);
        DeskPortMcp::McpServer server(&router, QStringLiteral("2.9.9-test"));

        auto initReply = server.handleMessage({
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("id"), 1},
            {QStringLiteral("method"), QStringLiteral("initialize")},
            {QStringLiteral("params"), QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2025-11-25")}}},
        });
        QVERIFY(initReply.has_value());
        QCOMPARE(initReply->value(QStringLiteral("result")).toObject().value(QStringLiteral("protocolVersion")).toString(),
                 QStringLiteral("2025-11-25"));

        auto listReply = server.handleMessage({
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("id"), 2},
            {QStringLiteral("method"), QStringLiteral("tools/list")},
        });
        const QJsonArray tools = listReply->value(QStringLiteral("result")).toObject().value(QStringLiteral("tools")).toArray();
        QCOMPARE(tools.size(), 20);
        for (const QJsonValue& tv : tools) {
            QVERIFY(tv.toObject().contains(QStringLiteral("annotations")));
        }

        auto callTool = [&](int id, const QString& name, const QJsonObject& args) {
            auto r = server.handleMessage({
                {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                {QStringLiteral("id"), id},
                {QStringLiteral("method"), QStringLiteral("tools/call")},
                {QStringLiteral("params"), QJsonObject{{QStringLiteral("name"), name}, {QStringLiteral("arguments"), args}}},
            });
            Q_ASSERT(r.has_value());
            return r->value(QStringLiteral("result")).toObject();
        };

        // Local target must error via router.
        auto localErr = callTool(3, QStringLiteral("deskport_connect"), {{QStringLiteral("target"), QStringLiteral("localhost")}});
        QVERIFY(localErr.value(QStringLiteral("isError")).toBool());

        // Remote VM connect with fixed resolution, scale, display_policy, on_demand stream mode.
        auto connRes = callTool(4, QStringLiteral("deskport_connect"), {
            {QStringLiteral("target"), QStringLiteral("lab-vm")},
            {QStringLiteral("width"), 1440},
            {QStringLiteral("height"), 900},
            {QStringLiteral("scale"), 2},
            {QStringLiteral("display_policy"), QStringLiteral("extend")},
            {QStringLiteral("stream_mode"), QStringLiteral("on_demand")},
            {QStringLiteral("keep_awake"), true},
            {QStringLiteral("keep_awake_interval_sec"), 30},
        });
        QVERIFY(!connRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.lastConnect.width, 1440);
        QCOMPARE(remote.lastConnect.scale, 2);
        QCOMPARE(remote.lastConnect.displayPolicy, DeskPortMcp::DisplayPolicy::Extend);
        QCOMPARE(remote.lastConnect.streamMode, DeskPortMcp::StreamMode::OnDemand);
        QCOMPARE(remote.lastConnect.keepAwakeIntervalSec, 30);

        // Resize mid-session.
        auto resRes = callTool(5, QStringLiteral("deskport_resize"), {
            {QStringLiteral("width"), 1920},
            {QStringLiteral("height"), 1080},
            {QStringLiteral("scale"), 1},
        });
        QVERIFY(!resRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.curW, 1920);
        QCOMPARE(remote.curH, 1080);

        // Switch stream mode to continuous and back.
        auto modeRes = callTool(6, QStringLiteral("deskport_stream_mode"), {
            {QStringLiteral("mode"), QStringLiteral("continuous")},
            {QStringLiteral("fps"), 15},
        });
        QVERIFY(!modeRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.curStreamMode, QStringLiteral("continuous"));

        // Screenshot with region crop and include_image=false.
        auto cropShot = callTool(7, QStringLiteral("deskport_screenshot"), {
            {QStringLiteral("region"), QJsonObject{{QStringLiteral("x"), 10}, {QStringLiteral("y"), 10}, {QStringLiteral("width"), 50}, {QStringLiteral("height"), 30}}},
            {QStringLiteral("include_image"), false},
        });
        QVERIFY(!cropShot.value(QStringLiteral("isError")).toBool());
        QCOMPARE(cropShot.value(QStringLiteral("content")).toArray().size(), 1);

        // Touch swipe & pinch.
        auto swipeRes = callTool(8, QStringLiteral("deskport_touch"), {
            {QStringLiteral("action"), QStringLiteral("swipe")},
            {QStringLiteral("from_x"), 200}, {QStringLiteral("from_y"), 400},
            {QStringLiteral("to_x"), 800}, {QStringLiteral("to_y"), 400},
            {QStringLiteral("fingers"), 3},
            {QStringLiteral("steps"), 15},
        });
        QVERIFY(!swipeRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.lastTouch.action, QStringLiteral("swipe"));
        QCOMPARE(remote.lastTouch.fingers, 3);

        auto pinchRes = callTool(9, QStringLiteral("deskport_touch"), {
            {QStringLiteral("action"), QStringLiteral("pinch")},
            {QStringLiteral("x"), 640}, {QStringLiteral("y"), 400},
            {QStringLiteral("start_distance"), 0.12},
            {QStringLiteral("end_distance"), 0.42},
        });
        QVERIFY(!pinchRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.lastTouch.action, QStringLiteral("pinch"));

        // Pen stroke with pressure, tilt, rotation, barrel button.
        auto penRes = callTool(10, QStringLiteral("deskport_pen"), {
            {QStringLiteral("action"), QStringLiteral("stroke")},
            {QStringLiteral("tool"), QStringLiteral("pen")},
            {QStringLiteral("buttons"), QJsonArray{QStringLiteral("primary")}},
            {QStringLiteral("points"), QJsonArray{
                QJsonObject{{QStringLiteral("x"), 100}, {QStringLiteral("y"), 100}, {QStringLiteral("pressure"), 0.3}, {QStringLiteral("tilt"), 30}},
                QJsonObject{{QStringLiteral("x"), 300}, {QStringLiteral("y"), 220}, {QStringLiteral("pressure"), 0.9}, {QStringLiteral("tilt"), 45}},
            }},
        });
        QVERIFY(!penRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.lastPen.action, QStringLiteral("stroke"));
        QCOMPARE(remote.lastPen.buttons, uint8_t(LI_PEN_BUTTON_PRIMARY));
        QCOMPARE(int(remote.lastPen.points.size()), 2);

        // Batch execution with trailing screenshot.
        auto batchRes = callTool(11, QStringLiteral("deskport_batch"), {
            {QStringLiteral("steps"), QJsonArray{
                QJsonObject{{QStringLiteral("tool"), QStringLiteral("click")}, {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("x"), 50}, {QStringLiteral("y"), 60}}}},
                QJsonObject{{QStringLiteral("tool"), QStringLiteral("type_text")}, {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("text"), QStringLiteral("你好世界")}, {QStringLiteral("method"), QStringLiteral("paste")}}}},
                QJsonObject{{QStringLiteral("tool"), QStringLiteral("wait")}, {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("wait_for_change"), true}}}},
            }},
            {QStringLiteral("screenshot_after"), true},
        });
        QVERIFY(!batchRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(remote.lastTyped, QStringLiteral("你好世界"));
        QCOMPARE(remote.lastTypeMethod, QStringLiteral("paste"));
        QVERIFY(remote.lastWait.waitForChange);
        QCOMPARE(batchRes.value(QStringLiteral("content")).toArray().size(), 2);
        QCOMPARE(batchRes.value(QStringLiteral("content")).toArray().at(0).toObject().value(QStringLiteral("type")).toString(),
                 QStringLiteral("image"));

        // Preview control.
        auto prevStart = callTool(12, QStringLiteral("deskport_preview"), {{QStringLiteral("action"), QStringLiteral("start")}});
        QVERIFY(!prevStart.value(QStringLiteral("isError")).toBool());
        QVERIFY(remote.curPreview.active);

        auto discRes = callTool(13, QStringLiteral("deskport_disconnect"), {});
        QVERIFY(!discRes.value(QStringLiteral("isError")).toBool());
        QVERIFY(!remote.connected);
    }

    void loopbackWebPreviewServer() {
        DeskPortMcp::McpPreviewServer preview;
        std::atomic<int> reportedViewers{0};
        preview.setZeroViewerDebounceMs(80);
        preview.setViewerCallback([&](int v) { reportedViewers.store(v); });

        DeskPortMcp::PreviewStatus ps;
        QString err;
        QVERIFY2(preview.start(0, &ps, &err), qPrintable(err));
        QVERIFY(ps.active);
        QVERIFY(ps.port > 0);
        QVERIFY(ps.url.startsWith(QStringLiteral("http://127.0.0.1:")));

        const QUrl parsed(ps.url);
        const QString token = QUrlQuery(parsed).queryItemValue(QStringLiteral("token"));
        QVERIFY(token.size() == 64);

        // Unauthorized requests must get 403.
        const QByteArray noTok = httpGet(ps.port, QStringLiteral("/"));
        QVERIFY(noTok.startsWith("HTTP/1.1 403"));
        const QByteArray badTok = httpGet(ps.port, QStringLiteral("/meta?token=wrong"));
        QVERIFY(badTok.startsWith("HTTP/1.1 403"));

        // Authorized HTML + meta.
        DeskPortMcp::SessionStatus st;
        st.connected = true;
        st.hostName = QStringLiteral("vm-test");
        st.hostOs = QStringLiteral("Linux");
        st.streamWidth = 1280;
        st.streamHeight = 800;
        st.streamMode = QStringLiteral("on_demand");
        preview.updateSessionMeta(st);

        std::vector<uint8_t> frame(80 * 50 * 3, 140);
        preview.pushFrameRgb24(frame.data(), 80, 50, 1, true);

        const QByteArray htmlResp = httpGet(ps.port, QStringLiteral("/?token=") + token);
        QVERIFY(htmlResp.startsWith("HTTP/1.1 200"));
        QVERIFY(htmlResp.contains("DeskPort MCP Live View"));

        const QByteArray metaResp = httpGet(ps.port, QStringLiteral("/meta?token=") + token);
        QVERIFY(metaResp.startsWith("HTTP/1.1 200"));
        QVERIFY(metaResp.contains("\"vm-test\""));

        const QByteArray jpgResp = httpGet(ps.port, QStringLiteral("/frame.jpg?token=") + token);
        QVERIFY(jpgResp.startsWith("HTTP/1.1 200"));
        QVERIFY(jpgResp.contains("\r\n\r\n\xFF\xD8"));

        // MJPEG stream increments viewers -> 1 and decrements back to 0 on disconnect.
        QTcpSocket streamSock;
        streamSock.connectToHost(QStringLiteral("127.0.0.1"), ps.port);
        QVERIFY(streamSock.waitForConnected(2000));
        streamSock.write("GET /stream?token=" + token.toUtf8() + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        streamSock.waitForBytesWritten(1000);
        QVERIFY(streamSock.waitForReadyRead(2000));
        const QByteArray streamHead = streamSock.readAll();
        QVERIFY(streamHead.startsWith("HTTP/1.1 200"));
        QVERIFY(streamHead.contains("multipart/x-mixed-replace"));

        QTRY_COMPARE_WITH_TIMEOUT(reportedViewers.load(), 1, 1500);

        streamSock.disconnectFromHost();
        if (streamSock.state() != QAbstractSocket::UnconnectedState) {
            streamSock.waitForDisconnected(1000);
        }
        QTRY_COMPARE_WITH_TIMEOUT(reportedViewers.load(), 0, 2000);

        preview.stop();
        QVERIFY(!preview.status().active);
    }
};

QTEST_GUILESS_MAIN(McpServerTests)
#include "mcp-server.moc"
