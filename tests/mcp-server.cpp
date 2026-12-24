#include "mcp/mcpprotocol.h"

#include <Limelight.h>
#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest/QtTest>
#include <vector>

namespace {

class MockMcpBackend final : public DeskPortMcp::McpBackend {
public:
    bool failNext = false;
    bool connected = false;
    DeskPortMcp::ConnectParams lastConnect;
    DeskPortMcp::PointerTarget lastClickPos;
    QString lastClickButton;
    int lastClickCount = 0;
    char lastClickMods = 0;
    DeskPortMcp::PointerTarget lastDragFrom;
    DeskPortMcp::PointerTarget lastDragTo;
    int lastDragSteps = 0;
    int lastScrollY = 0;
    int lastScrollX = 0;
    DeskPortMcp::KeySpec lastKey;
    int lastKeyRepeat = 0;
    QString lastTyped;
    bool lastSubmit = false;
    QString clipboardText = QStringLiteral("initial clip");

    bool listHosts(std::vector<DeskPortMcp::SavedHostSummary>* out, QString* error) override {
        if (failNext) { failNext = false; *error = QStringLiteral("store error"); return false; }
        DeskPortMcp::SavedHostSummary h;
        h.name = QStringLiteral("lab-vm");
        h.hostId = QStringLiteral("00000000-0000-4000-8000-000000000001");
        h.addresses = {QStringLiteral("198.51.100.10")};
        h.bindingPort = 48991;
        h.hostPort = 47989;
        out->push_back(h);
        return true;
    }

    DeskPortMcp::SessionStatus status() const override {
        DeskPortMcp::SessionStatus st;
        st.connected = connected;
        st.hostName = connected ? QStringLiteral("lab-vm") : QString();
        st.hostId = connected ? QStringLiteral("00000000-0000-4000-8000-000000000001") : QString();
        st.address = connected ? QStringLiteral("198.51.100.10") : QString();
        st.streamWidth = connected ? 1280 : 0;
        st.streamHeight = connected ? 800 : 0;
        st.targetFps = 8;
        st.dataSaver = true;
        st.decodedFrames = connected ? 42 : 0;
        st.clipboardReady = connected;
        return st;
    }

    bool connectSession(const DeskPortMcp::ConnectParams& params,
                        DeskPortMcp::SessionStatus* out, QString* error) override {
        if (failNext) { failNext = false; *error = QStringLiteral("host busy"); return false; }
        lastConnect = params;
        connected = true;
        *out = status();
        return true;
    }

    bool disconnectSession(QString* /*error*/) override {
        connected = false;
        return true;
    }

    bool screenshot(const DeskPortMcp::ScreenshotParams& params,
                    DeskPortMcp::ScreenshotResult* out, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        std::vector<uint8_t> rgb(size_t(64) * size_t(36) * 3u, 180);
        if (!DeskPortMcp::encodeRgb24Image(rgb.data(), 64, 36, params.maxWidth,
                                           params.format, params.quality,
                                           &out->imageBytes, &out->imageWidth, &out->imageHeight,
                                           &out->mimeType, error)) {
            return false;
        }
        out->streamWidth = 1280;
        out->streamHeight = 800;
        out->decodedFrames = 42;
        out->wokeDisplay = false;
        out->isBlack = false;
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
              const QString& /*button*/, int steps, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastDragFrom = from;
        lastDragTo = to;
        lastDragSteps = steps;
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

    bool pressKey(const DeskPortMcp::KeySpec& key, int repeat, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastKey = key;
        lastKeyRepeat = repeat;
        return true;
    }

    bool typeText(const QString& text, bool submit, QString* error) override {
        if (!connected) { *error = QStringLiteral("Not connected."); return false; }
        lastTyped = text;
        lastSubmit = submit;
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

        QVERIFY(!DeskPortMcp::parseKeySpec(QStringLiteral(""), &ks, &err));
        QVERIFY(!DeskPortMcp::parseKeySpec(QStringLiteral("BogusMod+A"), &ks, &err));
        QVERIFY(!DeskPortMcp::parseKeySpec(QStringLiteral("Cmd+NotAKey"), &ks, &err));
    }

    void blackFrameDetectionAndImageEncode() {
        std::vector<uint8_t> black(64 * 36 * 3, 0);
        QVERIFY(DeskPortMcp::isMostlyBlackRgb24(black.data(), 64, 36));

        std::vector<uint8_t> bright(160 * 100 * 3, 0);
        for (size_t i = 0; i < bright.size(); i += 3) {
            bright[i] = 40;
            bright[i + 1] = 120;
            bright[i + 2] = 200;
        }
        QVERIFY(!DeskPortMcp::isMostlyBlackRgb24(bright.data(), 160, 100));

        QByteArray pngBytes;
        int outW = 0, outH = 0;
        QString mime, err;
        QVERIFY(DeskPortMcp::encodeRgb24Image(bright.data(), 160, 100, 80,
                                              QStringLiteral("png"), 85,
                                              &pngBytes, &outW, &outH, &mime, &err));
        QCOMPARE(outW, 80);
        QCOMPARE(outH, 50);
        QCOMPARE(mime, QStringLiteral("image/png"));
        QVERIFY(pngBytes.startsWith("\x89PNG"));

        QImage decoded;
        QVERIFY(decoded.loadFromData(pngBytes, "PNG"));
        QCOMPARE(decoded.width(), 80);
        QCOMPARE(decoded.height(), 50);

        QVERIFY(!DeskPortMcp::encodeRgb24Image(bright.data(), 160, 100, 80,
                                               QStringLiteral("bmp"), 85,
                                               &pngBytes, &outW, &outH, &mime, &err));
    }

    void coordinateMapping() {
        int x = 0, y = 0;
        DeskPortMcp::mapCoordinates(320, 200, 640, 400, 1280, 800, &x, &y);
        QCOMPARE(x, 640);
        QCOMPARE(y, 400);

        DeskPortMcp::mapCoordinates(5000, -10, 0, 0, 1280, 800, &x, &y);
        QCOMPARE(x, 1279);
        QCOMPARE(y, 0);
    }

    void fullProtocolFlow() {
        MockMcpBackend backend;
        DeskPortMcp::McpServer server(&backend, QStringLiteral("2.9.8-test"));

        // Initialize
        auto initReply = server.handleMessage({
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("id"), 1},
            {QStringLiteral("method"), QStringLiteral("initialize")},
            {QStringLiteral("params"), QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2025-03-26")}}},
        });
        QVERIFY(initReply.has_value());
        const QJsonObject initRes = initReply->value(QStringLiteral("result")).toObject();
        QCOMPARE(initRes.value(QStringLiteral("protocolVersion")).toString(), QStringLiteral("2025-03-26"));
        QCOMPARE(initRes.value(QStringLiteral("serverInfo")).toObject().value(QStringLiteral("name")).toString(),
                 QStringLiteral("deskport"));

        // Notification produces no reply
        auto notifReply = server.handleMessage({
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("method"), QStringLiteral("notifications/initialized")},
        });
        QVERIFY(!notifReply.has_value());

        // tools/list returns all 13 tools
        auto listReply = server.handleMessage({
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("id"), 2},
            {QStringLiteral("method"), QStringLiteral("tools/list")},
        });
        QVERIFY(listReply.has_value());
        QCOMPARE(listReply->value(QStringLiteral("result")).toObject().value(QStringLiteral("tools")).toArray().size(), 13);

        // Connect + screenshot + click + key + type + clipboard + disconnect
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

        auto hostsRes = callTool(3, QStringLiteral("deskport_list_hosts"), {});
        QVERIFY(!hostsRes.value(QStringLiteral("isError")).toBool());

        auto connRes = callTool(4, QStringLiteral("deskport_connect"), {
            {QStringLiteral("target"), QStringLiteral("lab-vm")},
            {QStringLiteral("width"), 1440},
            {QStringLiteral("height"), 900},
            {QStringLiteral("allow_takeover"), true},
        });
        QVERIFY(!connRes.value(QStringLiteral("isError")).toBool());
        QCOMPARE(backend.lastConnect.width, 1440);
        QCOMPARE(backend.lastConnect.allowTakeover, true);

        auto shotRes = callTool(5, QStringLiteral("deskport_screenshot"), {{QStringLiteral("format"), QStringLiteral("png")}});
        const QJsonArray shotContent = shotRes.value(QStringLiteral("content")).toArray();
        QCOMPARE(shotContent.size(), 2);
        QCOMPARE(shotContent.at(0).toObject().value(QStringLiteral("type")).toString(), QStringLiteral("image"));
        QCOMPARE(shotContent.at(0).toObject().value(QStringLiteral("mimeType")).toString(), QStringLiteral("image/png"));
        const QByteArray rawImg = QByteArray::fromBase64(shotContent.at(0).toObject().value(QStringLiteral("data")).toString().toLatin1());
        QVERIFY(rawImg.startsWith("\x89PNG"));

        callTool(6, QStringLiteral("deskport_click"), {
            {QStringLiteral("x"), 100}, {QStringLiteral("y"), 200},
            {QStringLiteral("button"), QStringLiteral("right")}, {QStringLiteral("count"), 2},
            {QStringLiteral("modifiers"), QJsonArray{QStringLiteral("cmd"), QStringLiteral("shift")}},
        });
        QCOMPARE(backend.lastClickButton, QStringLiteral("right"));
        QCOMPARE(backend.lastClickCount, 2);
        QCOMPARE(backend.lastClickMods, char(MODIFIER_META | MODIFIER_SHIFT));

        callTool(7, QStringLiteral("deskport_key"), {{QStringLiteral("key"), QStringLiteral("Cmd+L")}, {QStringLiteral("repeat"), 2}});
        QCOMPARE(backend.lastKey.vkCode, short('L'));
        QCOMPARE(backend.lastKeyRepeat, 2);

        callTool(8, QStringLiteral("deskport_type_text"), {{QStringLiteral("text"), QStringLiteral("hello")}, {QStringLiteral("submit"), true}});
        QCOMPARE(backend.lastTyped, QStringLiteral("hello"));
        QCOMPARE(backend.lastSubmit, true);

        callTool(9, QStringLiteral("deskport_clipboard_set"), {{QStringLiteral("text"), QStringLiteral("測試剪貼簿")}});
        auto clipRes = callTool(10, QStringLiteral("deskport_clipboard_get"), {});
        const QJsonObject clipJson = QJsonDocument::fromJson(
            clipRes.value(QStringLiteral("content")).toArray().at(0).toObject().value(QStringLiteral("text")).toString().toUtf8()).object();
        QCOMPARE(clipJson.value(QStringLiteral("text")).toString(), QStringLiteral("測試剪貼簿"));

        auto discRes = callTool(11, QStringLiteral("deskport_disconnect"), {});
        QVERIFY(!discRes.value(QStringLiteral("isError")).toBool());
        QVERIFY(!backend.connected);

        // Screenshot while disconnected returns tool error (isError=true)
        auto errShot = callTool(12, QStringLiteral("deskport_screenshot"), {});
        QVERIFY(errShot.value(QStringLiteral("isError")).toBool());
    }
};

QTEST_GUILESS_MAIN(McpServerTests)
#include "mcp-server.moc"
