#include "cli/connectkey.h"
#include "cli/inviteclient.h"
#include "terminal/terminput.h"
#include "terminal/termrenderer.h"
#include "terminal/ttyplatform.h"

#include <Limelight.h>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <QtTest/QtTest>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

using namespace DeskPortCli;
using namespace DeskPortTerm;

namespace {

struct RecordedEvent {
    QString kind;
    int a = 0, b = 0, c = 0, d = 0;
    QByteArray text;
};

class MockInputSink final : public TerminalInputSink {
public:
    QVector<RecordedEvent> events;

    void sendKey(short vkCode, bool down, char modifiers, bool repeat) override {
        events.append({QStringLiteral("key"), vkCode, down ? 1 : 0, int(modifiers), repeat ? 1 : 0, {}});
    }
    void sendText(const QByteArray& utf8) override {
        events.append({QStringLiteral("text"), 0, 0, 0, 0, utf8});
    }
    void sendMouseMove(int x, int y, int refW, int refH) override {
        events.append({QStringLiteral("move"), x, y, refW, refH, {}});
    }
    void sendMouseButton(int button, bool down) override {
        events.append({QStringLiteral("btn"), button, down ? 1 : 0, 0, 0, {}});
    }
    void sendMouseScroll(int v, int h) override {
        events.append({QStringLiteral("scroll"), v, h, 0, 0, {}});
    }
    void onPixelSizeReport(int w, int h) override {
        events.append({QStringLiteral("px"), w, h, 0, 0, {}});
    }
    void onLocalAction(LocalAction action) override {
        events.append({QStringLiteral("action"), int(action), 0, 0, 0, {}});
    }
};

class LoopbackInviteServer : public QThread {
public:
    QSslCertificate serverCert;
    QSslKey serverKey;
    QByteArray streamCertPem;
    QString hostId = QStringLiteral("11111111-2222-4333-8444-555555555555");
    QString hostName = QStringLiteral("Test Host");
    QString expectedToken;
    int hostPort = 48989;
    int refreshedPort = 48995;
    bool rejectToken = false;
    bool badTx = false;
    std::atomic<int> requestCount{0};
    quint16 listenPort = 0;
    QMutex readyMutex;
    QWaitCondition readyCond;
    bool started = false;
    std::atomic<bool> stopFlag{false};

    ~LoopbackInviteServer() override { stopAndWait(); }
    void startAndWait() {
        start();
        QMutexLocker lock(&readyMutex);
        while (!started) readyCond.wait(&readyMutex, 50);
    }
    void stopAndWait() {
        stopFlag.store(true);
        wait(5000);
    }

protected:
    void run() override {
        class SslServer final : public QTcpServer {
        public:
            QSslConfiguration ssl;
            QList<QSslSocket*> queue;
            void incomingConnection(qintptr handle) override {
                auto* s = new QSslSocket(this);
                s->setSocketDescriptor(handle);
                s->setSslConfiguration(ssl);
                s->startServerEncryption();
                queue.append(s);
            }
        } server;

        QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
        ssl.setProtocol(QSsl::TlsV1_2OrLater);
        ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
        ssl.setLocalCertificate(serverCert);
        ssl.setPrivateKey(serverKey);
        server.ssl = ssl;

        const bool listening = server.listen(QHostAddress::LocalHost, 0);
        {
            QMutexLocker lock(&readyMutex);
            listenPort = listening ? server.serverPort() : 0;
            started = true;
            readyCond.wakeAll();
        }
        if (!listening) return;

        while (!stopFlag.load()) {
            if (!server.waitForNewConnection(40)) continue;
            while (!server.queue.isEmpty()) {
                std::unique_ptr<QSslSocket> sock(server.queue.takeFirst());
                if (!sock->waitForEncrypted(3000)) continue;
                handleClient(sock.get());
            }
        }
    }

private:
    void sendObj(QSslSocket* sock, const QJsonObject& obj) {
        sock->write(QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n');
        sock->waitForBytesWritten(2000);
    }

    void handleClient(QSslSocket* sock) {
        const QJsonObject meta{
            {QStringLiteral("version"), 1},
            {QStringLiteral("name"), hostName},
            {QStringLiteral("os"), QStringLiteral("TestOS")},
            {QStringLiteral("hostId"), hostId},
            {QStringLiteral("hostPort"), hostPort},
            {QStringLiteral("bindingPort"), int(listenPort)},
            {QStringLiteral("hostCert"), QString::fromUtf8(streamCertPem)},
            {QStringLiteral("clientBinding"), 1},
            {QStringLiteral("pairingInvite"), 1},
            {QStringLiteral("endpointRefresh"), 1}
        };
        sendObj(sock, {{QStringLiteral("type"), QStringLiteral("hello")}, {QStringLiteral("meta"), meta}});

        if (!sock->waitForReadyRead(1000)) return;
        const QJsonObject req = QJsonDocument::fromJson(sock->readLine()).object();
        const QString type = req.value(QStringLiteral("type")).toString();

        if (type == QStringLiteral("endpoint-query")) {
            QJsonObject refreshed = meta;
            refreshed[QStringLiteral("hostPort")] = refreshedPort;
            sendObj(sock, {{QStringLiteral("type"), QStringLiteral("endpoint-result")},
                           {QStringLiteral("meta"), refreshed}});
            sock->disconnectFromHost();
            return;
        }
        if (type == QStringLiteral("request")) {
            requestCount.fetch_add(1);
            const QString tx = badTx ? QStringLiteral("wrong-tx") : req.value(QStringLiteral("tx")).toString();
            if (rejectToken || req.value(QStringLiteral("inviteToken")).toString() != expectedToken) {
                sendObj(sock, {{QStringLiteral("type"), QStringLiteral("error")},
                               {QStringLiteral("message"), QStringLiteral("Invalid token")}});
                return;
            }
            sendObj(sock, {{QStringLiteral("type"), QStringLiteral("pending")}, {QStringLiteral("tx"), tx}});
            sendObj(sock, {{QStringLiteral("type"), QStringLiteral("accept")}, {QStringLiteral("tx"), tx}});
            sendObj(sock, {{QStringLiteral("type"), QStringLiteral("ready")},
                           {QStringLiteral("tx"), tx}, {QStringLiteral("hostPort"), hostPort}});
            if (!sock->waitForReadyRead(2000)) return;
            const QJsonObject cr = QJsonDocument::fromJson(sock->readLine()).object();
            if (cr.value(QStringLiteral("type")).toString() == QStringLiteral("client-ready") &&
                cr.value(QStringLiteral("tx")).toString() == tx) {
                sendObj(sock, {{QStringLiteral("type"), QStringLiteral("bound")}, {QStringLiteral("tx"), tx}});
            }
            sock->disconnectFromHost();
        }
    }
};

} // namespace

class TerminalConnectTests final : public QObject {
    Q_OBJECT
private slots:
    void testConnectKeyCodecAndValidation() {
        const qint64 now = 1796000000;
        const QByteArray rawTok(32, 'K');
        const QString token = QString::fromLatin1(rawTok.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
        const QString fp(64, QLatin1Char('a'));

        ConnectKey k;
        k.version = 1;
        k.entry = QStringLiteral("192.168.1.42:48991");
        k.host = QStringLiteral("192.168.1.42");
        k.port = 48991;
        k.hostId = QStringLiteral("12345678-1234-4234-8234-123456789abc");
        k.fingerprint = fp;
        k.token = token;
        k.expiresAt = now + 300;

        const QString compact = encodeConnectKey(k);
        QVERIFY(compact.startsWith(QStringLiteral("dpk1.")));
        QVERIFY(QRegularExpression(QStringLiteral("^[A-Za-z0-9._-]+$")).match(compact).hasMatch());
        QVERIFY(looksLikeConnectKey(compact));

        QString err;
        const ConnectKey decoded = parseConnectKey(compact, &err, true, now);
        QVERIFY2(decoded.valid(), qPrintable(err));
        QCOMPARE(decoded.entry, k.entry);
        QCOMPARE(decoded.host, k.host);
        QCOMPARE(decoded.port, k.port);
        QCOMPARE(decoded.hostId, k.hostId);
        QCOMPARE(decoded.fingerprint, k.fingerprint);
        QCOMPARE(decoded.token, k.token);
        QCOMPARE(decoded.expiresAt, k.expiresAt);

        // URI round-trip with IPv6
        ConnectKey ipv6 = k;
        ipv6.entry = QStringLiteral("[2001:db8::8]:55001");
        ipv6.host = QStringLiteral("2001:db8::8");
        ipv6.port = 55001;
        const QString uri = encodeConnectUri(ipv6);
        QVERIFY(looksLikeConnectKey(uri));
        const ConnectKey fromUri = parseConnectKey(uri, &err, true, now);
        QVERIFY2(fromUri.valid(), qPrintable(err));
        QCOMPARE(fromUri.host, QStringLiteral("2001:db8::8"));
        QCOMPARE(fromUri.port, quint16(55001));

        // Expiry & clock skew boundaries
        QVERIFY(!parseConnectKey(compact, &err, true, now + 300).valid());
        QVERIFY(!parseConnectKey(compact, &err, true, now - 31).valid());
        QVERIFY(parseConnectKey(compact, &err, true, now - 30).valid());
        QVERIFY(!parseConnectKey(QString(2049, QLatin1Char('a')), &err, true, now).valid());
        QVERIFY(!parseConnectKey(QStringLiteral("dpk1.not!valid"), &err, true, now).valid());
        QVERIFY(!parseConnectKey(uri + QStringLiteral("&extra=1"), &err, true, now).valid());

        // SSH_CONNECTION parsing
        QCOMPARE(parseSshConnectionServerAddress(QStringLiteral("10.0.0.5 52000 10.0.0.99 22")), QStringLiteral("10.0.0.99"));
        QCOMPARE(parseSshConnectionServerAddress(QStringLiteral("::ffff:192.168.1.5 52000 ::ffff:192.168.1.20 22")), QStringLiteral("192.168.1.20"));
        QCOMPARE(parseSshConnectionServerAddress(QStringLiteral("2001:db8::1 52000 2001:db8::9%eth0 22")), QStringLiteral("[2001:db8::9]"));
        QVERIFY(parseSshConnectionServerAddress(QStringLiteral("127.0.0.1 1111 127.0.0.1 22")).isEmpty());
        QVERIFY(parseSshConnectionServerAddress(QStringLiteral("fe80::1 1111 fe80::2 22")).isEmpty());
    }

    void testProbeParsingAndBackendSelection() {
        const QByteArray kittyReply =
            "\x1b_Gi=31;OK\x1b\\\x1b_Gi=32;OK\x1b\\\x1b[?1u\x1b[4;1080;1920t\x1b[?62;4;22c";
        const TerminalCapabilities caps = parseProbeResponses(kittyReply, true);
        QVERIFY(caps.kittyGraphics);
        QVERIFY(caps.kittyShm);
        QVERIFY(caps.kittyKeyboard);
        QVERIFY(caps.sixel);
        QCOMPARE(caps.probedPixelWidth, 1920);
        QCOMPARE(caps.probedPixelHeight, 1080);
        QCOMPARE(selectRenderBackend(RenderBackend::Auto, caps), RenderBackend::KittyShm);

        const QByteArray wtReply = "\x1b[4;720;1280t\x1b[?1016;0$y\x1b[?61;4;6;7;14;21;22;23;24;28;32;42c";
        const TerminalCapabilities wtCaps = parseProbeResponses(wtReply, false);
        QVERIFY(!wtCaps.kittyGraphics);
        QVERIFY(wtCaps.sixel);
        QVERIFY(!wtCaps.sgrPixelMouse);
        QCOMPARE(selectRenderBackend(RenderBackend::Auto, wtCaps), RenderBackend::Sixel);

        // DECRPM 1016;0$y must override Kitty keyboard presence (e.g. Alacritty / iTerm2).
        const QByteArray alacrittyReply = "\x1b[?0u\x1b[?1016;0$y\x1b[?6c";
        const TerminalCapabilities alacrittyCaps = parseProbeResponses(alacrittyReply, false);
        QVERIFY(alacrittyCaps.kittyKeyboard);
        QVERIFY(!alacrittyCaps.sgrPixelMouse);

        // Authoritative DECRPM 1016;1$y enables SGR-pixel mouse even without Kitty graphics.
        const QByteArray footReply = "\x1b[?1016;1$y\x1b[?62;4c";
        const TerminalCapabilities footCaps = parseProbeResponses(footReply, false);
        QVERIFY(footCaps.sgrPixelMouse);

        const TerminalCapabilities plainCaps = parseProbeResponses("\x1b[?1;2c", false);
        QCOMPARE(selectRenderBackend(RenderBackend::Auto, plainCaps), RenderBackend::HalfBlock);
    }

    void testRenderBackends() {
        const int w = 8, h = 6;
        std::vector<uint8_t> rgb(size_t(w * h * 3));
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t((y * w + x) * 3);
                rgb[i + 0] = uint8_t(x * 32);
                rgb[i + 1] = uint8_t(y * 40);
                rgb[i + 2] = 128;
            }
        }

        // Kitty Direct zlib roundtrip verification
        const QByteArray kd = encodeKittyDirectFrame(rgb.data(), w, h, 40, 12);
        QVERIFY(kd.startsWith("\x1b[?2026h\x1b[H\x1b_Ga=T,f=24,s=8,v=6,o=z,i=1,p=1,c=40,r=12,C=1,q=2,m="));
        QVERIFY(kd.endsWith("\x1b[?2026l"));
        const int semi = kd.indexOf(';');
        const int st = kd.indexOf("\x1b\\", semi);
        QVERIFY(semi > 0 && st > semi);
        const QByteArray zlibRaw = QByteArray::fromBase64(kd.mid(semi + 1, st - semi - 1));
        QByteArray qtWrapped(4, '\0');
        qToBigEndian<quint32>(quint32(rgb.size()), reinterpret_cast<uchar*>(qtWrapped.data()));
        qtWrapped.append(zlibRaw);
        const QByteArray inflated = qUncompress(qtWrapped);
        QCOMPARE(inflated.size(), int(rgb.size()));
        QCOMPARE(std::memcmp(inflated.constData(), rgb.data(), rgb.size()), 0);

#ifndef Q_OS_WIN
        // Kitty SHM verification
        QString shmName;
        const QByteArray ks = encodeKittyShmFrame(rgb.data(), w, h, 40, 12, 7, &shmName);
        QVERIFY(!ks.isEmpty() && !shmName.isEmpty());
        QVERIFY(ks.contains(",t=s,"));
        const int fd = ::shm_open(shmName.toLatin1().constData(), O_RDONLY, 0);
        QVERIFY(fd >= 0);
        void* mapped = ::mmap(nullptr, rgb.size(), PROT_READ, MAP_SHARED, fd, 0);
        ::close(fd);
        QVERIFY(mapped != MAP_FAILED);
        std::vector<uint8_t> readBack(rgb.size());
        std::memcpy(readBack.data(), mapped, rgb.size());
        ::munmap(mapped, rgb.size());
        cleanupKittyShmName(shmName);
        QCOMPARE(readBack, rgb);
#endif

        // Sixel verification
        const QByteArray sx = encodeSixelFrame(rgb.data(), w, h);
        QVERIFY(sx.contains("\x1bPq\"1;1;8;6"));
        QVERIFY(sx.endsWith("\x1b\\\x1b[?2026l"));

        // Half-block verification
        const QByteArray hb = encodeHalfBlockFrame(rgb.data(), w, h, 8, 3);
        QVERIFY(hb.contains("\x1b[38;2;"));
        QVERIFY(hb.contains("\xe2\x96\x80"));
        QVERIFY(hb.endsWith("\x1b[0m\x1b[?2026l"));

        const QByteArray bar = encodeStatusBar(24, 20, QStringLiteral("DeskPort"), true);
        QVERIFY(bar.startsWith("\x1b[24;1H"));
    }

    void testInputParser() {
        MockInputSink sink;
        TerminalInputParser parser(&sink);
        parser.setViewport(1000, 500, 100, 24, 25, true);

        // SGR-pixel mouse move + left press + release; status-bar click ignored
        parser.feed("\x1b[<0;101;51M\x1b[<0;101;51m\x1b[<0;101;495M");
        QCOMPARE(sink.events.size(), 4);
        QCOMPARE(sink.events[0].kind, QStringLiteral("move"));
        QCOMPARE(sink.events[0].a, 100);
        QCOMPARE(sink.events[0].b, 50);
        QCOMPARE(sink.events[0].c, 1000);
        QCOMPARE(sink.events[0].d, 480);
        QCOMPARE(sink.events[1].kind, QStringLiteral("btn"));
        QCOMPARE(sink.events[1].a, BUTTON_LEFT);
        QCOMPARE(sink.events[1].b, 1);
        QCOMPARE(sink.events[3].b, 0);

        // KDE Konsole ?1016h release emits `ESC [ < 3 ; x ; y m` (code == 3 on release)
        // followed by unheld hover `ESC [ < 35 ; x ; y M`. Must release BUTTON_LEFT cleanly!
        sink.events.clear();
        parser.feed("\x1b[<0;200;150M\x1b[<32;240;170M\x1b[<3;240;170m\x1b[<35;400;300M");
        int leftDownCount = 0, leftUpCount = 0;
        for (const auto& ev : sink.events) {
            if (ev.kind == QStringLiteral("btn") && ev.a == BUTTON_LEFT) {
                if (ev.b == 1) ++leftDownCount;
                else if (ev.b == 0) ++leftUpCount;
            }
        }
        QCOMPARE(leftDownCount, 1);
        QCOMPARE(leftUpCount, 1);

        // Konsole right-button & side-button release (`<3;x;ym` / `<131;x;ym`)
        sink.events.clear();
        parser.feed("\x1b[<2;200;150M\x1b[<3;200;150m\x1b[<128;210;160M\x1b[<131;210;160m");
        int rightUp = 0, x1Up = 0;
        for (const auto& ev : sink.events) {
            if (ev.kind == QStringLiteral("btn") && ev.a == BUTTON_RIGHT && ev.b == 0) ++rightUp;
            if (ev.kind == QStringLiteral("btn") && ev.a == BUTTON_X1 && ev.b == 0) ++x1Up;
        }
        QCOMPARE(rightUp, 1);
        QCOMPARE(x1Up, 1);

        // Dropped release safety net: unheld ?1003h motion (`cb == 35`) releases stale buttons
        sink.events.clear();
        parser.feed("\x1b[<0;120;80M\x1b[<35;300;200M");
        int autoReleased = 0;
        for (const auto& ev : sink.events) {
            if (ev.kind == QStringLiteral("btn") && ev.a == BUTTON_LEFT && ev.b == 0) ++autoReleased;
        }
        QCOMPARE(autoReleased, 1);

        // Dragging onto bottom status bar and releasing there must still release the button
        sink.events.clear();
        parser.feed("\x1b[<0;101;51M\x1b[<32;101;495M\x1b[<0;101;495m");
        int statusBarReleased = 0;
        for (const auto& ev : sink.events) {
            if (ev.kind == QStringLiteral("btn") && ev.a == BUTTON_LEFT && ev.b == 0) ++statusBarReleased;
        }
        QCOMPARE(statusBarReleased, 1);

        // Cell-mode SGR mouse auto-upgrades to pixel mode if coordinates exceed cell grid
        sink.events.clear();
        parser.setViewport(1000, 500, 100, 24, 25, false);
        parser.feed("\x1b[<0;250;150M\x1b[<3;250;150m");
        QVERIFY(sink.events.size() >= 4);
        QCOMPARE(sink.events[0].kind, QStringLiteral("move"));
        QCOMPARE(sink.events[0].a, 249);
        QCOMPARE(sink.events[0].b, 149);
        QCOMPARE(sink.events[1].kind, QStringLiteral("btn"));
        QCOMPARE(sink.events[1].a, BUTTON_LEFT);
        QCOMPARE(sink.events[1].b, 1);
        QCOMPARE(sink.events[3].kind, QStringLiteral("btn"));
        QCOMPARE(sink.events[3].a, BUTTON_LEFT);
        QCOMPARE(sink.events[3].b, 0);
        parser.setViewport(1000, 500, 100, 24, 25, true);

        // Scroll up
        sink.events.clear();
        parser.feed("\x1b[<64;20;20M");
        QCOMPARE(sink.events.last().kind, QStringLiteral("scroll"));
        QCOMPARE(sink.events.last().a, 120);

        // Kitty keyboard down + hold + FocusOut releases held keys and buttons
        sink.events.clear();
        parser.feed("\x1b[97;1u\x1b[<2;50;50M\x1b[O");
        bool sawKeyUp = false, sawBtnUp = false, sawFocusLost = false;
        for (const auto& ev : sink.events) {
            if (ev.kind == QStringLiteral("key") && ev.a == 0x41 && ev.b == 0) sawKeyUp = true;
            if (ev.kind == QStringLiteral("btn") && ev.a == BUTTON_RIGHT && ev.b == 0) sawBtnUp = true;
            if (ev.kind == QStringLiteral("action") && ev.a == int(LocalAction::FocusLost)) sawFocusLost = true;
        }
        QVERIFY(sawKeyUp && sawBtnUp && sawFocusLost);

        // UTF-8 CJK text
        sink.events.clear();
        const QByteArray cjk = QStringLiteral("你好").toUtf8();
        parser.feed(cjk);
        QCOMPARE(sink.events.size(), 2);
        QCOMPARE(sink.events[0].text + sink.events[1].text, cjk);

        // Escape prefix Ctrl+] m (mute), Ctrl+] s (data saver), Ctrl+] Ctrl+] (quit)
        sink.events.clear();
        parser.feed("\x1dm");
        QVERIFY(!parser.prefixArmed());
        QCOMPARE(sink.events.size(), 1);
        QCOMPARE(sink.events[0].a, int(LocalAction::ToggleMute));

        sink.events.clear();
        parser.feed("\x1ds");
        QVERIFY(!parser.prefixArmed());
        QCOMPARE(sink.events.size(), 1);
        QCOMPARE(sink.events[0].a, int(LocalAction::ToggleDataSaver));

        sink.events.clear();
        parser.feed("\x1b[93;5u\x1b[93;5:3u\x1b[93;5u");
        bool sawQuit = false;
        for (const auto& ev : sink.events) {
            if (ev.kind == QStringLiteral("action") && ev.a == int(LocalAction::Quit)) sawQuit = true;
        }
        QVERIFY(sawQuit);

        // Pixel size report CSI 4;900;1600t
        sink.events.clear();
        parser.feed("\x1b[4;900;1600t");
        QCOMPARE(sink.events.size(), 1);
        QCOMPARE(sink.events[0].kind, QStringLiteral("px"));
        QCOMPARE(sink.events[0].a, 1600);
        QCOMPARE(sink.events[0].b, 900);
    }

    void testInviteClientLoopback() {
        auto readBytes = [](const char* envName) {
            QFile f(qEnvironmentVariable(envName));
            const bool opened = f.open(QIODevice::ReadOnly);
            Q_ASSERT(opened);
            return f.readAll();
        };
        const QByteArray hostCertPem = readBytes("TEST_HOST_CERT");
        const QByteArray hostKeyPem = readBytes("TEST_HOST_KEY");
        const QByteArray clientCertPem = readBytes("TEST_CLIENT_CERT");
        const QByteArray clientKeyPem = readBytes("TEST_CLIENT_KEY");

        const QSslCertificate hostCert(hostCertPem);
        const QSslKey hostKey(hostKeyPem, QSsl::Rsa);
        QVERIFY(!hostCert.isNull() && !hostKey.isNull());

        const QByteArray rawTok(32, 'Z');
        const QString token = QString::fromLatin1(rawTok.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));

        LoopbackInviteServer server;
        server.serverCert = hostCert;
        server.serverKey = hostKey;
        server.streamCertPem = hostCertPem;
        server.expectedToken = token;
        server.startAndWait();
        QVERIFY(server.listenPort > 0);

        QTemporaryDir tempDir;
        const QString peersPath = tempDir.path() + QStringLiteral("/peers.json");
        const QString hostFp = QString::fromLatin1(hostCert.digest(QCryptographicHash::Sha256).toHex());

        ConnectKey key;
        key.version = 1;
        key.entry = QStringLiteral("127.0.0.1:%1").arg(server.listenPort);
        key.host = QStringLiteral("127.0.0.1");
        key.port = server.listenPort;
        key.hostId = server.hostId;
        key.fingerprint = hostFp;
        key.token = token;
        key.expiresAt = QDateTime::currentSecsSinceEpoch() + 240;

        // 1. Wrong fingerprint must fail closed during preview
        ConnectKey wrongFpKey = key;
        wrongFpKey.fingerprint = QString(64, QLatin1Char('0'));
        InvitePreview preview;
        QString err;
        QVERIFY(!previewInvite(wrongFpKey, clientCertPem, clientKeyPem, peersPath, &preview, &err, 3000));
        QCOMPARE(server.requestCount.load(), 0);

        // 2. Valid preview sends no request
        QVERIFY2(previewInvite(key, clientCertPem, clientKeyPem, peersPath, &preview, &err, 3000), qPrintable(err));
        QCOMPARE(preview.hostName, server.hostName);
        QCOMPARE(server.requestCount.load(), 0);

        // 3. Rejected token fails closed
        server.rejectToken = true;
        ResolvedHost resolved;
        QVERIFY(!redeemInvite(key, clientCertPem, clientKeyPem, QStringLiteral("TestCLI"), peersPath, &resolved, &err, 3000));
        server.rejectToken = false;

        // 4. Valid redemption succeeds and persists
        QVERIFY2(redeemInvite(key, clientCertPem, clientKeyPem, QStringLiteral("TestCLI"), peersPath, &resolved, &err, 3000), qPrintable(err));
        QCOMPARE(resolved.hostId, server.hostId);
        QCOMPARE(resolved.hostPort, quint16(server.hostPort));
        QVERIFY2(persistResolvedPeer(resolved, peersPath, tempDir.path() + QStringLiteral("/no-ctrl"), &err), qPrintable(err));

        // 5. Saved host resolves by name and refreshes port via endpoint-query
        ResolvedHost saved;
        QVERIFY2(resolveSavedHost(QStringLiteral("Test Host"), clientCertPem, clientKeyPem, peersPath, &saved, &err, true, 3000), qPrintable(err));
        QCOMPARE(saved.hostPort, quint16(server.refreshedPort));
        QCOMPARE(saved.bindingFingerprint, hostFp);

        server.stopAndWait();
    }
};

QTEST_GUILESS_MAIN(TerminalConnectTests)
#include "terminal-connect.moc"
