#include "browsergateway-internal.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <algorithm>
#include <memory>

namespace BrowserGatewayDetail {

bool localAddress(const QHostAddress& address) {
    if (address.isLoopback()) return true;
    if (address.protocol() != QAbstractSocket::IPv4Protocol) return false;
    const quint32 value = address.toIPv4Address();
    return (value & 0xff000000u) == 0x0a000000u || (value & 0xfff00000u) == 0xac100000u ||
        (value & 0xffff0000u) == 0xc0a80000u || (value & 0xffff0000u) == 0xa9fe0000u;
}
bool sharedAddressSpace(const QHostAddress& address) {
    // RFC 6598 100.64.0.0/10, used by Tailscale/Headscale tailnets and by carrier NAT.
    return address.protocol() == QAbstractSocket::IPv4Protocol && (address.toIPv4Address() & 0xffc00000u) == 0x64400000u;
}

} // namespace BrowserGatewayDetail

using namespace BrowserGatewayDetail;

namespace {
QList<QHostAddress> lanAddresses() {
    QList<QHostAddress> addresses{QHostAddress::LocalHost};
    auto interfaces = QNetworkInterface::allInterfaces();
    // Prefer the ordinary Wi-Fi/Ethernet entry for the QR, ahead of VPN and
    // container bridges that a tablet on the LAN usually cannot reach.
    const auto physical = [](const QNetworkInterface& interface) {
        return interface.type() == QNetworkInterface::Wifi || interface.type() == QNetworkInterface::Ethernet;
    };
    std::stable_sort(interfaces.begin(), interfaces.end(), [&](const auto& a, const auto& b) {
        return physical(a) > physical(b);
    });
    for (const auto& interface : interfaces) {
        if (!(interface.flags() & QNetworkInterface::IsUp) || !(interface.flags() & QNetworkInterface::IsRunning)) continue;
        const bool pointToPoint = interface.flags().testFlag(QNetworkInterface::IsPointToPoint);
        const bool virtualInterface = interface.type() == QNetworkInterface::Virtual;
        for (const auto& entry : interface.addressEntries()) {
            const auto address = entry.ip();
            const bool overlay = BrowserGateway::overlayAddress(address, interface.name(), pointToPoint,
                physical(interface), interface.humanReadableName(), virtualInterface);
            if (address.protocol() == QAbstractSocket::IPv4Protocol && (localAddress(address) || overlay) &&
                !addresses.contains(address))
                addresses.append(address);
        }
    }
    return addresses;
}
QString tailscaleProgram(const QString& configured) {
    if (!configured.isEmpty()) return QFileInfo(configured).isExecutable() ? configured : QString();
    const auto found = QStandardPaths::findExecutable("tailscale");
    if (!found.isEmpty()) return found;
    // GUI and service sessions often lack the shell PATH.
#ifdef Q_OS_WIN
    QStringList candidates;
    for (const char* env : {"ProgramFiles", "ProgramFiles(x86)"}) {
        const auto root = qEnvironmentVariable(env);
        if (!root.isEmpty()) candidates.append(QDir::fromNativeSeparators(root) + QStringLiteral("/Tailscale/tailscale.exe"));
    }
    candidates.append(QStringLiteral("C:/Program Files/Tailscale/tailscale.exe"));
    for (const auto& path : candidates)
        if (QFileInfo(path).isExecutable()) return path;
#else
    for (const char* path : {"/run/current-system/sw/bin/tailscale", "/usr/local/bin/tailscale", "/opt/homebrew/bin/tailscale",
                             "/usr/bin/tailscale", "/Applications/Tailscale.app/Contents/MacOS/Tailscale"})
        if (QFileInfo(QString::fromLatin1(path)).isExecutable()) return QString::fromLatin1(path);
#endif
    return {};
}
// Runs one bounded local Tailscale query; any failure yields an empty object.
void tailscaleJson(QObject* context, const QString& program, const QStringList& arguments,
                   std::function<void(QJsonObject)> done) {
    auto process = new QProcess(context);
    auto finished = std::make_shared<bool>(false);
    auto complete = [process, done, finished](const QJsonObject& result) {
        if (*finished) return;
        *finished = true; process->deleteLater(); done(result);
    };
    QObject::connect(process, &QProcess::finished, context, [process, complete](int code, QProcess::ExitStatus status) {
        const auto output = process->readAllStandardOutput();
        complete(status == QProcess::NormalExit && code == 0 && output.size() < 4 * 1024 * 1024
            ? QJsonDocument::fromJson(output).object() : QJsonObject());
    });
    QObject::connect(process, &QProcess::errorOccurred, context, [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) complete({});
    });
    QTimer::singleShot(4000, process, [process, complete] { process->kill(); complete({}); });
    process->start(program, arguments);
}
QString listenerUrl(const QHostAddress& address, int port) {
    QUrl url; url.setScheme("https"); url.setHost(address.toString()); url.setPort(port); url.setPath("/");
    return url.toString();
}
class Listener : public QTcpServer {
public:
    explicit Listener(QObject* parent) : QTcpServer(parent) {}
    std::function<void(qintptr)> incoming;
protected:
    void incomingConnection(qintptr descriptor) override { incoming(descriptor); }
};
} // namespace

bool BrowserGateway::tailnetListening() const {
    return std::any_of(m_Listeners.cbegin(), m_Listeners.cend(),
        [](const QTcpServer* listener) { return sharedAddressSpace(listener->serverAddress()); });
}
bool BrowserGateway::tailnetEligible(Connection* connection) const {
    if (!m_Options.tailnetIdentity) return false;
    const auto peer = connection->socket->peerAddress();
    return (sharedAddressSpace(peer) && sharedAddressSpace(connection->socket->localAddress())) ||
        (m_Options.testLoopbackTailnet && peer.isLoopback());
}
void BrowserGateway::tailnetOwner(const QHostAddress& peer, std::function<void(bool)> done) {
    if (m_Hooks.tailnetOwner) { m_Hooks.tailnetOwner(peer, std::move(done)); return; }
    const auto program = tailscaleProgram(m_Options.tailscaleProgram);
    if (program.isEmpty()) { done(false); return; }
    // tailscaled authenticated the WireGuard peer, so its address identifies a
    // node. Allow only an untagged node owned by the same user as this untagged host.
    const QString address = peer.toString();
    tailscaleJson(this, program, {"status", "--json", "--peers=false"}, [this, program, address, done](QJsonObject status) {
        const auto self = status.value("Self").toObject();
        const auto user = self.value("UserID").toVariant().toLongLong();
        if (user <= 0 || !self.value("Tags").toArray().isEmpty()) { done(false); return; }
        tailscaleJson(this, program, {"whois", "--json", address}, [user, address, done](QJsonObject whois) {
            const auto node = whois.value("Node").toObject();
            bool listed = false;
            for (const auto& value : node.value("Addresses").toArray())
                if (value.toString().section('/', 0, 0) == address) listed = true;
            done(listed && node.value("Tags").toArray().isEmpty() && node.value("User").toVariant().toLongLong() == user);
        });
    });
}
bool BrowserGateway::overlayAddress(const QHostAddress& address, const QString& interfaceName,
                                    bool pointToPoint, bool physical,
                                    const QString& humanReadableName, bool virtualInterface) {
    if (physical || !sharedAddressSpace(address)) return false;
    const auto matchesTunnelName = [](const QString& name) {
        return name.startsWith(QLatin1String("tailscale"), Qt::CaseInsensitive) ||
               name.startsWith(QLatin1String("utun"), Qt::CaseInsensitive);
    };
    return pointToPoint || virtualInterface || matchesTunnelName(interfaceName) ||
           matchesTunnelName(humanReadableName);
}
BrowserGateway::BrowserGateway(const Hooks& hooks, QObject* parent) : BrowserGateway(hooks, Options(), parent) {}
BrowserGateway::BrowserGateway(const Hooks& hooks, const Options& options, QObject* parent)
    : QObject(parent), m_Hooks(hooks), m_Options(options) {
    m_Directory = options.stateDirectory.isEmpty() ?
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/browser" : options.stateDirectory;
    m_GlobalRate.credits = 12;
    m_Cleanup.setSingleShot(true);
    m_Cleanup.setTimerType(Qt::PreciseTimer);
    m_AddressRefresh.setInterval(10000);
    connect(&m_AddressRefresh, &QTimer::timeout, this, &BrowserGateway::refreshAddresses);
    connect(&m_Cleanup, &QTimer::timeout, this, &BrowserGateway::cleanup);
    m_CodeTick.setSingleShot(true);
    connect(&m_CodeTick, &QTimer::timeout, this, [this] {
        if (m_LockedUntil && m_LockedUntil <= now()) m_LockedUntil = 0;
        updateCleanupTimer();
        if (active()) scheduleCodeTick();
        emit changed();
    });
}
BrowserGateway::~BrowserGateway() { stop(); }

bool BrowserGateway::sessionAvailable(Connection* connection) {
    const auto previous = cookieKey(connection->headers.value("cookie"));
    if (m_Sessions.size() - int(m_Sessions.contains(previous)) < 32) return true;
    error(connection, 503, "busy", "Too many browser sessions are open."); return false;
}
void BrowserGateway::createSession(Connection* connection, const QString& pairingId, const QList<QByteArray>& cookies, bool reuse) {
    const auto previous = cookieKey(connection->headers.value("cookie"));
    const auto existing = m_Sessions.constFind(previous);
    const bool retain = reuse && existing != m_Sessions.constEnd() && existing->pairingId == pairingId &&
        now() - existing->lastSeen <= m_Options.sessionIdleSeconds * 1000LL && now() - existing->created <= 8 * 60 * 60 * 1000LL;
    QByteArray token;
    Session session;
    if (retain) {
        // Tabs share cookies. Merely opening another paired tab must not stop
        // the current controller or invalidate its in-memory CSRF token.
        session = *existing; token = cookieToken(connection->headers.value("cookie"));
        session.lastSeen = now();
    } else {
        if (!previous.isEmpty()) { release(previous); m_Sessions.remove(previous); }
        token = randomToken();
        session.id = "browser-" + tokenKey(randomToken()).left(32);
        session.csrf = QString::fromLatin1(randomToken()); session.pairingId = pairingId;
        session.created = session.lastSeen = now();
    }
    m_Sessions.insert(tokenKey(token), session);
    updateCleanupTimer();
    QJsonValue pairing(QJsonValue::Null);
    if (!pairingId.isEmpty()) {
        const auto entry = m_Pairings.value(pairingId);
        pairing = QJsonObject{{"id", entry.id}, {"name", entry.name}};
    }
    auto responseCookies = cookies;
    responseCookies.append(cookie(CookieName, token));
    respond(connection, 200, QJsonDocument(QJsonObject{{"ok", true}, {"csrfToken", session.csrf},
        {"paired", !pairingId.isEmpty()}, {"pairing", pairing}}).toJson(QJsonDocument::Compact),
        "application/json", responseCookies);
}
bool BrowserGateway::start() {
    if (active()) return true;
    m_Error.clear();
    const auto addresses = m_Options.listenAddresses.isEmpty() ? lanAddresses() : m_Options.listenAddresses;
    m_Hosts = {"localhost"};
    const QString hostname = QHostInfo::localHostName().toLower();
    if (QRegularExpression("^[a-z0-9][a-z0-9.-]{0,252}$").match(hostname).hasMatch()) {
        m_Hosts.append(hostname);
        if (!hostname.contains('.')) m_Hosts.append(hostname + ".local");
    }
    for (const auto& address : addresses) {
        if ((!localAddress(address) && !sharedAddressSpace(address)) || address.isNull()) {
            m_Error = tr("The browser listener requires an explicit LAN, Tailscale or loopback address."); emit changed(); return false;
        }
        m_Hosts.append(address.toString().toLower());
    }
    for (const auto& host : m_Options.allowedHosts) {
        if (!QRegularExpression("^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$").match(host).hasMatch()) {
            m_Error = tr("Invalid browser HTTPS hostname."); emit changed(); return false;
        }
        m_Hosts.append(host.toLower());
    }
    m_Hosts.removeDuplicates();
    if (!loadCredentials(addresses) || !loadPairings()) { emit changed(); return false; }
    m_Port = m_Options.port;
    for (const auto& address : addresses) {
        if (!addListener(address)) { stop(); emit changed(); return false; }
    }
    if (!m_Options.certificatePath.isEmpty() && !m_Options.privateKeyPath.isEmpty()) {
        QStringList preferred;
        for (const auto& host : m_Options.allowedHosts) {
            if (!QHostAddress(host).isNull()) continue;
            QUrl url; url.setScheme("https"); url.setHost(host.toLower()); url.setPort(m_Port); url.setPath("/");
            if (!preferred.contains(url.toString())) preferred.append(url.toString());
        }
        m_Urls = preferred + m_Urls;
    }
    // Automatic listeners must discover interfaces even without browser traffic.
    if (m_Options.listenAddresses.isEmpty()) m_AddressRefresh.start();
    updateCleanupTimer(); scheduleCodeTick(); emit changed(); return true;
}
bool BrowserGateway::addListener(const QHostAddress& address) {
    auto listener = new Listener(this);
    listener->setProxy(QNetworkProxy::NoProxy);
    listener->incoming = [this](qintptr descriptor) { accept(descriptor); };
    if (!listener->listen(address, quint16(m_Port))) {
        m_Error = tr("Browser HTTPS could not listen on %1:%2: %3. Existing services were left unchanged.")
            .arg(address.toString()).arg(m_Port).arg(listener->errorString());
        delete listener; return false;
    }
    m_Port = listener->serverPort();
    m_Listeners.append(listener);
    const auto url = listenerUrl(address, m_Port);
    // Preserve interface preference; loopback stays last in the UI.
    if (address.isLoopback()) m_Urls.append(url);
    else {
        auto beforeLoopback = std::find_if(m_Urls.begin(), m_Urls.end(), [](const QString& entry) {
            return QHostAddress(QUrl(entry).host()).isLoopback();
        });
        m_Urls.insert(beforeLoopback, url);
    }
    return true;
}
void BrowserGateway::refreshAddresses() {
    // Automatic listeners follow interface changes, such as Tailscale starting
    // after DeskPort at login. Existing connections and sessions are untouched.
    if (!active() || !m_Options.listenAddresses.isEmpty()) return;
    const auto current = lanAddresses();
    bool updated = false;
    for (int i = m_Listeners.size() - 1; i >= 0; --i) {
        const auto address = m_Listeners[i]->serverAddress();
        if (current.contains(address)) continue;
        m_Listeners[i]->close(); delete m_Listeners[i]; m_Listeners.removeAt(i);
        m_Urls.removeAll(listenerUrl(address, m_Port));
        m_Hosts.removeAll(address.toString().toLower());
        updated = true;
    }
    QList<QHostAddress> added;
    for (const auto& address : current) {
        const bool bound = std::any_of(m_Listeners.cbegin(), m_Listeners.cend(),
            [&](const QTcpServer* listener) { return listener->serverAddress() == address; });
        if (!bound) added.append(address);
    }
    if (!added.isEmpty()) {
        const auto previousHosts = m_Hosts;
        for (const auto& address : added) m_Hosts.append(address.toString().toLower());
        m_Hosts.removeDuplicates();
        if (!loadCertificate()) m_Hosts = previousHosts;
        else for (const auto& address : added) {
            if (addListener(address)) updated = true;
            else m_Hosts.removeAll(address.toString().toLower());
        }
    }
    if (updated) emit changed();
}
void BrowserGateway::stop() {
    m_Cleanup.stop(); m_AddressRefresh.stop(); m_CodeTick.stop();
    const auto sessions = m_Sessions.keys();
    for (const auto& key : sessions) release(key);
    m_Sessions.clear();
    for (auto listener : m_Listeners) { listener->close(); delete listener; }
    m_Listeners.clear(); m_Urls.clear();
    const auto connections = m_Connections;
    for (auto connection : connections) { connection->socket->abort(); delete connection; }
    m_Connections.clear(); m_Port = 0;
    emit changed();
}
void BrowserGateway::hostStateChanged() {
    if (!m_Hooks.state || m_Hooks.state().value("sharing").toBool()) return;
    const auto keys = m_Sessions.keys();
    for (const auto& key : keys) release(key);
}
void BrowserGateway::forward(Connection* connection, const QString& key, const QString& action, QJsonObject body) {
    if (!m_Hooks.request) { error(connection, 503, "unsupported", "Browser media is unavailable."); return; }
    auto& session = m_Sessions[key];
    if (action == "start" && (session.pending || session.media)) {
        error(connection, 409, "busy", "This browser already owns a desktop session."); return;
    }
    if (action != "start" && action != "stop" && !session.media) {
        error(connection, 409, "no-session", "Start a desktop session first."); return;
    }
    if (action == "start") { session.pending = true; session.lastHeartbeat = now(); ++session.generation; }
    if (action == "heartbeat") session.lastHeartbeat = now();
    if (action == "stop") { session.media = session.pending = false; ++session.generation; }
    body["action"] = action; body["id"] = session.id;
    const auto generation = session.generation;
    const auto id = session.id;
    const QPointer<Connection> guarded(connection);
    const QPointer<BrowserGateway> self(this);
    // The gateway is the callback context so a closed HTTP request still rolls
    // back a media start. No detached request may leave a live input session.
    m_Hooks.request(body, this, [self, guarded, key, action, generation, id](QJsonObject result) {
        if (!self) return;
        const bool success = result.contains("ok") ? result.value("ok").toBool() : result.value("status").toBool();
        auto found = self->m_Sessions.find(key);
        if (found == self->m_Sessions.end() || found->generation != generation) {
            if (action == "start" && success && self->m_Hooks.request)
                self->m_Hooks.request(QJsonObject{{"action", "stop"}, {"id", id}}, self, [](QJsonObject) {});
            if (guarded && !guarded->replied) self->error(guarded, 409, "cancelled", "This browser session has ended.");
            return;
        }
        if (action == "start") {
            found->pending = false; found->media = success; found->lastHeartbeat = now();
            if (!guarded || guarded->replied) { self->release(key); return; }
        } else if (action == "stop") { found->media = false; found->pending = false; }
        if (!guarded || guarded->replied) return;
        result["ok"] = success;
        result.remove("id"); result.remove("lease");
        if (!success && result.value("code").toString().isEmpty()) result["code"] = "unavailable";
        const auto code = result.value("code").toString();
        const int status = success ? 200
            : (code == "busy" || code == "sharing-disabled" || code == "no-session" ||
               code == "clipboard-empty" || code == "clipboard-not-text") ? 409
            : (code == "too-large") ? 413
            : (code == "invalid-session" || code == "policy-unavailable" || code == "invalid-request") ? 400 : 503;
        self->respond(guarded, status, QJsonDocument(result).toJson(QJsonDocument::Compact));
    });
}
void BrowserGateway::release(const QString& key) {
    auto found = m_Sessions.find(key);
    if (found == m_Sessions.end() || (!found->media && !found->pending)) return;
    const auto id = found->id;
    found->media = found->pending = false;
    ++found->generation;
    if (m_Hooks.request) m_Hooks.request(QJsonObject{{"action", "stop"}, {"id", id}}, this, [](QJsonObject) {});
}
void BrowserGateway::cleanup() {
    const qint64 current = now();
    const auto keys = m_Sessions.keys();
    for (const auto& key : keys) {
        const auto session = m_Sessions.value(key);
        const bool idle = current - session.lastSeen > m_Options.sessionIdleSeconds * 1000LL;
        const bool expired = current - session.created > 8 * 60 * 60 * 1000LL;
        const bool unpaired = !session.pairingId.isEmpty() && (!m_Pairings.contains(session.pairingId) ||
            m_Pairings.value(session.pairingId).expiresAt <= QDateTime::currentMSecsSinceEpoch());
        if (idle || expired || unpaired || ((session.media || session.pending) && current - session.lastHeartbeat > m_Options.mediaIdleSeconds * 1000LL)) {
            release(key); m_Sessions.remove(key);
        }
    }
    for (auto it = m_Rates.begin(); it != m_Rates.end();) {
        if (current - it->updated > 60 * 60 * 1000LL) it = m_Rates.erase(it); else ++it;
    }
    while (!m_CodeFailures.isEmpty() && current - m_CodeFailures.first() > CodeFailureWindowMs)
        m_CodeFailures.removeFirst();
    const bool unlocked = m_LockedUntil && m_LockedUntil <= current;
    if (unlocked) m_LockedUntil = 0;
    updateCleanupTimer();
    if (unlocked) emit changed();
}
void BrowserGateway::updateCleanupTimer() {
    if (!active()) { m_Cleanup.stop(); return; }
    const auto current = now();
    qint64 wait = -1;
    const auto due = [&wait, current](qint64 deadline) {
        const auto remaining = qMax<qint64>(1, deadline - current);
        if (wait < 0 || remaining < wait) wait = remaining;
    };
    // Retain the existing one-second bound for media, session and pairing
    // expiry, including wall-clock changes to persistent pairing credentials.
    if (!m_Sessions.isEmpty()) due(current + 1000);
    for (const auto& rate : m_Rates) due(rate.updated + 60 * 60 * 1000LL + 1);
    if (!m_CodeFailures.isEmpty()) due(m_CodeFailures.first() + CodeFailureWindowMs + 1);
    if (m_LockedUntil) due(m_LockedUntil);
    if (wait < 0) m_Cleanup.stop();
    // Do not postpone already scheduled work when another request arrives.
    else if (!m_Cleanup.isActive() || m_Cleanup.remainingTime() > wait)
        m_Cleanup.start(int(wait));
}
