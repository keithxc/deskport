#include "browsergateway.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <QTextStream>
#include <unistd.h>

static void report(const QJsonObject& object) {
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
    (void)!::write(STDOUT_FILENO, bytes.constData(), size_t(bytes.size()));
}
int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName("DeskPort Browser Isolated Test");
    QCoreApplication::setApplicationVersion("0.7.0-test");
    if (qEnvironmentVariableIsSet("DESKPORT_TEST_CLASSIFY")) {
        // name, point-to-point, physical, address, humanReadableName, virtualInterface
        const QList<std::tuple<QString, bool, bool, QString, QString, bool>> cases{
            {"tailscale0", true, false, "100.64.0.1", "tailscale0", false},
            {"utun4", true, false, "100.101.2.3", "utun4", false},
            {"wg0", true, false, "100.127.255.254", "wg0", false},
            {"en0", false, true, "100.64.0.1", "en0", false},
            {"wwan0", false, false, "100.64.0.1", "wwan0", false},
            {"tailscale0", true, false, "100.128.0.1", "tailscale0", false},
            {"tailscale0", true, false, "203.0.113.4", "tailscale0", false},
            {"{37217669-42DA-4657-A55B-0D995D328250}", false, false, "100.64.0.2", "Tailscale", true},
            {"{37217669-42DA-4657-A55B-0D995D328250}", false, false, "100.64.0.2", "Tailscale", false},
            {"{37217669-42DA-4657-A55B-0D995D328250}", false, false, "100.64.0.2", "Headscale", true},
            {"{11111111-2222-3333-4444-555555555555}", false, false, "100.64.0.2", "Cellular", false},
            {"{11111111-2222-3333-4444-555555555555}", false, true, "100.64.0.2", "Tailscale", false}};
        QJsonArray results;
        for (const auto& [name, pointToPoint, physical, address, humanName, virtualIf] : cases)
            results.append(BrowserGateway::overlayAddress(QHostAddress(address), name, pointToPoint, physical, humanName, virtualIf));
        report({{"overlay", results}});
        return 0;
    }
    if (qEnvironmentVariableIsSet("DESKPORT_TEST_TOTP_VECTOR")) {
        // RFC 6238 appendix B, SHA-1 secret, truncated to six digits.
        QJsonArray results;
        for (const qint64 time : {59LL, 1111111109LL, 1111111111LL, 1234567890LL, 2000000000LL, 20000000000LL})
            results.append(BrowserGateway::totp("12345678901234567890", time / 30));
        report({{"vectors", results}});
        return 0;
    }
    bool sharing = true;
    QString owner;
    int starts = 0, stops = 0;
    bool deferStart = false;
    std::function<void(QJsonObject)> deferred;
    QJsonObject last;
    BrowserGateway::Options options;
    options.stateDirectory = QString::fromLocal8Bit(argv[1]);
    // Automatic interface selection is opt-in so the default suite never leaves loopback.
    if (!qEnvironmentVariableIsSet("DESKPORT_TEST_AUTO_ADDRESSES")) options.listenAddresses = {QHostAddress::LocalHost};
    if (qEnvironmentVariableIsSet("DESKPORT_TEST_PARTIAL_BIND")) options.listenAddresses.append(QHostAddress::LocalHost);
    if (qEnvironmentVariableIsSet("DESKPORT_TEST_ALLOWED_HOSTS"))
        options.allowedHosts = qEnvironmentVariable("DESKPORT_TEST_ALLOWED_HOSTS").split(',');
    options.port = argc > 2 ? quint16(QString::fromLocal8Bit(argv[2]).toInt()) : 0;
    options.mediaIdleSeconds = 2;
    // A shared clock file lets the suite step the 30-second code deterministically.
    const auto clockFile = qEnvironmentVariable("DESKPORT_TEST_CLOCK_FILE");
    if (!clockFile.isEmpty()) options.clock = [clockFile] {
        QFile file(clockFile);
        return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toLongLong() : 0LL;
    };
    if (qEnvironmentVariableIsSet("DESKPORT_TEST_CODE_FAILURES"))
        options.codeFailureLimit = qEnvironmentVariableIntValue("DESKPORT_TEST_CODE_FAILURES");
    if (argc > 4) { options.certificatePath = QString::fromLocal8Bit(argv[3]); options.privateKeyPath = QString::fromLocal8Bit(argv[4]); }
    BrowserGateway::Hooks hooks;
    hooks.state = [&] { return QJsonObject{{"sharing", sharing}, {"hostName", "Isolated host"},
        {"mediaAvailable", true}, {"busy", !owner.isEmpty()}, {"privateSecret", "must-never-be-served"}}; };
    hooks.request = [&](const QJsonObject& body, QObject*, std::function<void(QJsonObject)> completion) {
        const auto action = body.value("action").toString(), id = body.value("id").toString();
        last = body;
        if (action == "start") {
            if (!owner.isEmpty()) { completion({{"status", false}, {"code", "busy"}}); return; }
            owner = id; ++starts;
            if (deferStart) deferred = completion;
            else completion({{"status", true}, {"type", "offer"}, {"sdp", "v=0\r\n"}, {"id", id}, {"lease", "internal"}});
        } else if (action == "stop") {
            if (owner == id) { owner.clear(); ++stops; }
            completion({{"status", true}});
        } else if (owner != id) completion({{"status", false}, {"code", "no-session"}});
        else completion({{"status", true}, {"state", "connected"}});
    };
    // DESKPORT_TEST_TAILNET=owner|other simulates the local Tailscale ownership
    // answer for loopback peers; DESKPORT_TEST_REAL_TAILSCALE uses the real CLI.
    const auto tailnet = qEnvironmentVariable("DESKPORT_TEST_TAILNET");
    if (!tailnet.isEmpty()) {
        options.testLoopbackTailnet = true;
        hooks.tailnetOwner = [tailnet](const QHostAddress&, std::function<void(bool)> done) { done(tailnet == "owner"); };
    }
    if (qEnvironmentVariableIsSet("DESKPORT_TEST_NO_TAILNET")) options.tailnetIdentity = false;
    BrowserGateway gateway(hooks, options);
    if (!gateway.start()) { report({{"error", gateway.errorString()}, {"active", gateway.active()},
        {"port", gateway.port()}, {"urlCount", gateway.urls().size()}}); return 2; }
    report({{"port", gateway.port()}, {"code", gateway.accessCode()}, {"authenticator", gateway.authenticatorUri("Isolated host")},
        {"urls", QJsonArray::fromStringList(gateway.urls())}});
    QByteArray input;
    QSocketNotifier notifier(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &application, [&] {
        char bytes[4096]; const auto size = ::read(STDIN_FILENO, bytes, sizeof(bytes));
        if (size <= 0) { application.quit(); return; }
        input.append(bytes, int(size));
        int end;
        while ((end = input.indexOf('\n')) >= 0) {
            const auto command = input.left(end); input.remove(0, end + 1);
            if (command == "quit") { application.quit(); return; }
            if (command == "off") { sharing = false; gateway.hostStateChanged(); }
            if (command == "on") sharing = true;
            if (command == "reset") gateway.resetAccessCode();
            bool revoked = false;
            if (command.startsWith("revoke ")) revoked = gateway.revokeBrowser(QString::fromUtf8(command.mid(7)));
            if (command == "defer") deferStart = true;
            if (command == "complete" && deferred) {
                auto completion = deferred; deferred = {}; deferStart = false;
                completion({{"status", true}, {"type", "offer"}, {"sdp", "v=0\r\n"}});
            }
            report({{"starts", starts}, {"stops", stops}, {"active", !owner.isEmpty()},
                {"code", gateway.accessCode()}, {"authenticator", gateway.authenticatorUri("Isolated host")},
                {"locked", gateway.codeLockedUntil() > 0}, {"last", last}, {"pairings", gateway.pairedBrowsers()},
                {"revoked", revoked}, {"error", gateway.errorString()}});
        }
    });
    return application.exec();
}
