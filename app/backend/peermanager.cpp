#include "sessionfailure.h"
#include "diagnostics.h"
#include "smalltcp.h"
#include "../../shared/deskport-core/include/deskport/protocol.h"
#include "peermanager.h"
#include "peermanager-link.h"
#include "sessiongraph.h"
#include <QSysInfo>
#include <QJsonArray>
#include <QPointer>
#include "peerstore.h"
#include "pairinginvite.h"
#include "clipboardprotocol.h"
#include "clipboard/process.h"
#ifdef Q_OS_MACOS
#include "macclipboard.h"
#endif
#include <QGuiApplication>
#include <QClipboard>
#include <QMimeData>
#include <QSettings>
#include "nvaddress.h"
#include "localhostfilter.h"
#include <QSslSocket>
#include <QUrl>
#include <QSslError>
#include <QNetworkProxy>
#include <QStandardPaths>
#include <QHostInfo>
#include <QDir>
#include <QTimer>
#include <QDateTime>
#include <functional>
#include <QDebug>
#include <QRegularExpression>
#include <QRandomGenerator>

using namespace PeerManagerDetail;

namespace {
constexpr int MaxFrame = 32768;
class Listener : public QTcpServer {
public:
    std::function<void(qintptr)> incoming;
    using QTcpServer::QTcpServer;
    void incomingConnection(qintptr fd) override { incoming(fd); }
};
}
qint64 PeerManager::nativeClipboardRevision() const {
#ifdef Q_OS_MACOS
    // Offscreen tests must never touch the user's native clipboard.
    if (QGuiApplication::platformName() == QStringLiteral("cocoa"))
        return deskPortClipboardChangeCount();
#endif
    return -1;
}

PeerManager::PeerManager(HostManager* host, const QByteArray& cert, const QByteArray& key,
                         const QString& directory, quint16 port, const QHostAddress& listenAddress, Mode mode)
    : m_Host(host), m_Server(nullptr), m_ListenAddress(listenAddress), m_Persistent(directory.isEmpty()),
      m_ClientOnly(mode == Mode::ClientOnly), m_SeamlessHost(mode == Mode::SeamlessHost),
      m_Certificate(cert), m_Key(key, QSsl::Rsa) {
    const QString path = directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/binding" : directory;
    m_Path = path + "/peers.json";
    QDir().mkpath(path);
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    bool ok;
    const auto saved = PeerStore::read(m_Path, &ok);
    m_Peers = saved["peers"].toObject();
    // Older versions saved the resolved socket IP, including temporary DNS IPs.
    // Recover the locally entered endpoint without changing the pinned identity.
    for (auto it = m_Peers.begin(); it != m_Peers.end(); ++it) {
        auto peer = it.value().toObject();
        const auto requested = requestedHost(peer["requestedAddress"].toString());
        const auto storedName = dnsName(peer["address"].toString());
        const auto hostName = m_ClientOnly && !requested.isEmpty() ? requested :
                              !storedName.isEmpty() ? storedName : requested;
        if (!hostName.isEmpty()) {
            if (!peer.contains("resolvedAddress")) peer["resolvedAddress"] = peer["address"];
            peer["address"] = hostName;
        }
        // An older version may have changed "address" without the list.
        if (peer.contains("addresses")) setPeerAddresses(peer, peerAddresses(peer));
        it.value() = peer;
    }
    m_Healthy = ok && (saved.isEmpty() || (saved["version"].toInt() == 1 && saved["peers"].isObject())) && !m_Certificate.isNull() && !m_Key.isNull() &&
        (m_ClientOnly || ((m_SeamlessHost || m_Host->available()) && m_Host->prepareIdentity(cert, key)));
    connect(host, &HostManager::trustUpdated, this, &PeerManager::granted);
    connect(host, &HostManager::sessionHostStopping, this, [this](bool recoverable) {
        // A restarted media process cannot retain its reservation. Close the
        // authenticated transport before media EOF; a retry must acquire the
        // idle replacement normally, never inherit a stale lease or take over.
        for (auto link : {m_SessionLink, m_DisplayLink, m_ClipboardLink}) {
            if (!link || link->ended) continue;
            if (recoverable && link->lifecycle && link->sessionAdmitted)
                link->recovering = true; // No terminal session-ended message.
            fail(link, tr("Control connection closed"));
        }
    });
    connect(host, &HostManager::caretChanged, this, [this](const QJsonObject& caret) {
        if (!m_DisplayLink || !m_DisplayLink->displayControl || !m_DisplayLink->caretUpdates) return;
        const bool valid = caret["valid"].toBool();
        // Suppress repeated idle {"valid":false} samples so stationary/saver
        // sessions do not wake the TLS channel 5 times per second when no text
        // caret is active. Active carets keep the 200 ms heartbeat for client
        // 1 s expiry timers, and a valid -> false transition is sent once.
        if (!valid && !m_DisplayLink->caretWasValid) return;
        m_DisplayLink->caretWasValid = valid;
        send(m_DisplayLink, {{"type", DP_MESSAGE_TEXT_CARET}, {"caret", caret}});
    });
    connect(host, &HostManager::displayResized, this, [this](int seq, int width, int height, const QString& error) {
        auto link = m_DisplayLink;
        if (!link || link->ended || seq != link->displaySequence) return;
        link->displaySequence = 0;
        QJsonObject response{{"type", DP_MESSAGE_DISPLAY_RESULT}, {"seq", seq}, {"width", width}, {"height", height}};
        if (!error.isEmpty()) response["error"] = error;
        if (!m_Host->displayWarning().isEmpty()) response["warning"] = m_Host->displayWarning();
        send(link, response);
    });
    m_Watchdog.setParent(this);
    m_EndpointRefresh.setParent(this);
    m_Watchdog.setInterval(2000);
    connect(&m_Watchdog, &QTimer::timeout, this, [this] {
        if (m_SessionLink && QDateTime::currentMSecsSinceEpoch() - m_SessionLink->lastDisplayRequest > 20000)
            fail(m_SessionLink, tr("Session controller disconnected"));
        if (m_DisplayLink && (!m_Host->adaptiveDisplayAvailable() ||
            QDateTime::currentMSecsSinceEpoch() - m_DisplayLink->lastDisplayRequest > 20000))
            fail(m_DisplayLink, tr("Display controller disconnected"));
    });
    connect(&m_Watchdog, &QTimer::timeout, this, [this] {
        if (m_ClipboardLink && (!m_Host->running() ||
            QDateTime::currentMSecsSinceEpoch() - m_ClipboardLink->lastClipboardRequest > 150000))
            fail(m_ClipboardLink, tr("Clipboard session ended"));
    });
    m_EndpointRefresh.setInterval(10000);
    connect(&m_EndpointRefresh, &QTimer::timeout, this, [this] {
        if (m_EndpointRefresh.interval() != 10000) m_EndpointRefresh.setInterval(10000);
        refreshEndpoints();
    });
    // All admitted/replaced/released controllers and saved-peer mutations emit
    // changed synchronously, including the session and device adapters.
    connect(this, &PeerManager::changed, this, &PeerManager::updateTimers);
    m_IdentityHealthy = m_Healthy;
    auto server = createListener();
    m_Server = server;
    if (m_Persistent) {
        const int configured = QSettings().value("binding/port", int(port)).toInt();
        if (configured >= 1024 && configured <= 65535) port = quint16(configured);
    }
    if (!m_Healthy) m_Status = m_ClientOnly ? tr("Binding identity or saved devices could not be loaded.") :
        tr("Binding identity could not be loaded. Check host state and close other DeskPort instances.");
    else if (m_ClientOnly) {
        // Outbound TLS uses the viewer identity. There is no local host to
        // advertise, provision or accept connections for (including aliases).
        m_Status = tr("Ready to request access to another computer");
    } else if (!server->listen(listenAddress, port)) {
        m_Healthy = false; m_Status = tr("Binding port is occupied. Existing services were left unchanged.");
    } else {
        m_Status = tr("Ready for binding requests");
        if (m_Persistent) {
            const auto previous = QSettings().value("binding/previousPorts").toStringList();
            for (const auto& value : previous.mid(0, 8)) {
                const int oldPort = value.toInt();
                if (oldPort < 1024 || oldPort > 65535 || oldPort == port) continue;
                auto alias = createListener();
                if (alias->listen(m_ListenAddress, quint16(oldPort))) m_PreviousServers.append(alias);
                else { qWarning() << "Previous connection port could not be restored:" << oldPort; alias->deleteLater(); }
            }
        }
    }
    updateTimers();
    if (m_EndpointRefresh.isActive()) m_EndpointRefresh.start(1000);
}
void PeerManager::updateTimers() {
    if (m_SessionLink || m_DisplayLink || m_ClipboardLink) {
        if (!m_Watchdog.isActive()) m_Watchdog.start();
    } else m_Watchdog.stop();
    // Remembered endpoints need active discovery even without a media session.
    // Isolated managers are driven explicitly by tests, as before.
    bool discover = false;
    if (m_Persistent && m_Healthy) {
        for (const auto& value : m_Peers) {
            if (!refreshableAddresses(value.toObject()).isEmpty()) {
                discover = true;
                break;
            }
        }
    }
    if (discover) {
        if (!m_EndpointRefresh.isActive()) m_EndpointRefresh.start();
    } else m_EndpointRefresh.stop();
}
QTcpServer* PeerManager::createListener() {
    auto server = new Listener(this);
    server->setProxy(QNetworkProxy::NoProxy);
    server->incoming = [this](qintptr fd) {
        auto socket = new QSslSocket;
        socket->setSocketDescriptor(fd);
        // TLS/control traffic must not occupy the interactive binding slot.
        // Bound all accepted sockets, including slow unclassified handshakes.
        if (!m_Healthy || m_IncomingLinks.size() >= 64) { socket->abort(); socket->deleteLater(); return; }
        auto link = new Link(this); link->socket = socket; socket->setParent(link);
        link->incoming = true;
        m_IncomingLinks.insert(link);
        connect(link, &QObject::destroyed, this, [this, link] { m_IncomingLinks.remove(link); });
        attach(link);
        qInfo() << "Binding: incoming TCP connection";
        socket->startServerEncryption();
        emit changed();
    };
    return server;
}
bool PeerManager::setConnectionPort(int value) {
    if (!m_IdentityHealthy || m_ClientOnly) return false;
    if (value < 1024 || value > 65535) {
        m_Status = tr("Enter a connection port between 1024 and 65535."); emit changed(); return false;
    }
    if (value == port()) return true;
    QTcpServer* replacement = nullptr;
    for (auto server : m_PreviousServers) {
        if (server->serverPort() == value) { replacement = server; break; }
    }
    const bool reused = replacement != nullptr;
    if (!reused) {
        // Keep a bounded durable set of old rendezvous ports for offline peers.
        if (m_PreviousServers.size() >= 8) {
            m_Status = tr("Previous connection ports are still reserved. Reuse an earlier port."); emit changed(); return false;
        }
        replacement = createListener();
        if (!replacement->listen(m_ListenAddress, quint16(value))) {
            replacement->deleteLater();
            m_Status = tr("Connection port is unavailable. The current port is unchanged."); emit changed(); return false;
        }
    }
    QStringList previous;
    for (auto server : m_PreviousServers)
        if (server != replacement) previous.append(QString::number(server->serverPort()));
    if (m_Server->isListening()) previous.append(QString::number(port()));
    if (m_Persistent) {
        QSettings settings;
        const auto oldPort = settings.value("binding/port", 48991);
        const auto oldPrevious = settings.value("binding/previousPorts");
        settings.setValue("binding/port", value); settings.setValue("binding/previousPorts", previous);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            settings.setValue("binding/port", oldPort); settings.setValue("binding/previousPorts", oldPrevious);
            if (!reused) { replacement->close(); replacement->deleteLater(); }
            m_Status = tr("Could not save the connection port. The current port is unchanged."); emit changed(); return false;
        }
    }
    m_PreviousServers.removeAll(replacement);
    if (m_Server->isListening()) m_PreviousServers.append(m_Server);
    else m_Server->deleteLater();
    m_Server = replacement;
    m_Healthy = m_IdentityHealthy;
    m_Status = tr("Connection port saved. Existing connections and previous entry ports remain available.");
    emit changed(); return true;
}
PeerManager::~PeerManager() {
    m_Watchdog.stop(); m_EndpointRefresh.stop();
    m_Server->close();
    // QObject destroys children after derived members have gone away.
    for (auto link : m_IncomingLinks) disconnect(link, &QObject::destroyed, this, nullptr);
}
bool PeerManager::busy() const { return m_Link || m_TrustInFlight || !m_Revoking.isEmpty() || !m_RemovingDevice.isEmpty(); }
QString PeerManager::requestId() const {
    return m_Link && m_Link->incoming && m_Link->requested && !m_Link->accepted ? m_Link->transaction : QString();
}
bool PeerManager::pendingClientOnly() const {
    return m_Link && m_Link->peer.value("role").toString() == "client";
}
QString PeerManager::pendingName() const {
    if (requestId().isEmpty()) return {};
    return tr("%1 (%2)\nDevice key: %3")
        .arg(m_Link->peer["name"].toString(), m_Link->socket->peerAddress().toString(), m_Link->fingerprint.left(16));
}
QJsonObject PeerManager::sessionPeer(const QString& hostId) const {
    for (const auto& value : m_Peers) {
        const auto peer = value.toObject();
        if (peer.value("hostId").toString().compare(hostId, Qt::CaseInsensitive) == 0) return peer;
    }
    return {};
}
QVariantList PeerManager::peers() const {
    QVariantList result;
    for (auto it = m_Peers.begin(); it != m_Peers.end(); ++it) {
        auto peer = it.value().toObject(); peer["fingerprint"] = it.key(); result.append(peer.toVariantMap());
    }
    return result;
}
bool PeerManager::canReleaseClientFullscreen() const {
    return m_DisplayLink && !m_DisplayLink->ended && !m_DisplayLink->recovering && m_DisplayLink->clientWindow &&
        m_DisplayLink->clientFullScreen;
}
void PeerManager::releaseClientFullscreen() {
    if (canReleaseClientFullscreen())
        send(m_DisplayLink, {{"type", DP_MESSAGE_CLIENT_WINDOW}, {"action", "leave-fullscreen"}});
}
bool PeerManager::save() { return PeerStore::write(m_Path, {{"version", 1}, {"peers", m_Peers}}); }
void PeerManager::attach(Link* link) {
    auto socket = link->socket;
    socket->setProxy(QNetworkProxy::NoProxy);
    socket->setLocalCertificate(m_Certificate); socket->setPrivateKey(m_Key);
    socket->setProtocol(QSsl::TlsV1_2OrLater);
    socket->setReadBufferSize(MaxFrame + 1);
    socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
    connect(socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), link,
        [socket](const QList<QSslError>& errors) {
            // This is an explicitly approved TOFU protocol, not a web/CA identity.
            // Only self-signed and hostname errors are expected. Expired/invalid
            // certificates are rejected, and known endpoint keys are checked below.
            for (const auto& error : errors) {
                if (error.error() != QSslError::SelfSignedCertificate &&
                    error.error() != QSslError::HostNameMismatch) return;
            }
            socket->ignoreSslErrors(errors);
        });
    connect(socket, &QSslSocket::encrypted, link, [this, link] {
        qInfo() << "Binding: TLS established, incoming:" << link->incoming;
        const auto cert = link->socket->peerCertificate();
        if (cert.isNull() || cert == m_Certificate) { fail(link, tr("Invalid or local device identity")); return; }
        link->fingerprint = fingerprint(cert);
        if (link->endpointRefresh && link->fingerprint != link->expectedFingerprint) {
            fail(link, tr("Endpoint refresh identity mismatch")); return;
        }
        const auto address = link->socket->peerAddress().toString();
        for (auto it = m_Peers.begin(); it != m_Peers.end(); ++it) {
            const auto peer = it.value().toObject();
            const auto addresses = peerAddresses(peer);
            if (!link->incoming && (((addresses.contains(address) || peer["resolvedAddress"].toString() == address ||
                 addresses.contains(requestedHost(link->requestedAddress), Qt::CaseInsensitive)) && peer["bindingPort"].toInt(48991) == link->socket->peerPort()) ||
                 (!link->requestedAddress.isEmpty() && peer["requestedAddress"].toString() == link->requestedAddress)) &&
                    it.key() != link->fingerprint) {
                fail(link, tr("This address has a different device key. Remove the old binding before replacing it.")); return;
            }
        }
        if (!link->incoming) SmallTcp::accepted(*link->socket,
            link->endpointRefresh ? link->refreshAddress : requestedHost(link->requestedAddress), link->socket->peerPort());
        if (link->incoming) {
            const auto meta = metadata();
            link->seamlessVersionAdvertised = meta[DP_SEAMLESS_CAPABILITY].toInt();
            send(link, {{"type", "hello"}, {"meta", meta}});
        }
        else if (!link->endpointRefresh && !m_ClientOnly) send(link, {{"type", "request"}, {"tx", link->transaction}, {"meta", metadata()}});
        drain(link);
    });
    connect(socket, &QSslSocket::readyRead, link, [this, link] {
        drain(link);
    });
    connect(socket, &QSslSocket::disconnected, link, [this, link] {
        if (!link->ended) transportLost(link);
        // One-shot path/endpoint probes should release their budget promptly.
        // Recovering admitted sessions deliberately retain their lease instead.
        if (link->ended) link->deleteLater();
    });
    connect(socket, &QSslSocket::errorOccurred, link, [this, link](QAbstractSocket::SocketError) {
        if (!link->ended) transportLost(link);
    });
    QTimer::singleShot(10000, link, [this, link] {
        if (!link->ended && !link->sessionOptIn && !link->displayControl && !link->clipboardControl && link->peer.isEmpty()) fail(link, tr("Binding handshake timed out"));
    });
    QTimer::singleShot(120000, link, [this, link] {
        if (!link->ended && !link->sessionAdmitted && !link->displayControl && !link->clipboardControl) fail(link, tr("Binding request expired. No new request will be accepted automatically."));
    });
}
void PeerManager::drain(Link* link) {
        if (link->ended || !link->socket->isEncrypted()) return;
        const int previousSize = link->buffer.size();
        link->buffer += link->socket->readAll();
        if (link->buffer.size() > (link->clipboardControl ? DeskPortClipboard::MaxFrame : MaxFrame)) { fail(link, tr("Binding message too large")); return; }
        int end = link->buffer.indexOf('\n', previousSize);
        while (!link->ended && end >= 0) {
            QJsonParseError error;
            const auto doc = QJsonDocument::fromJson(link->buffer.left(end), &error);
            link->buffer.remove(0, end + 1);
            if (error.error != QJsonParseError::NoError || !doc.isObject()) { fail(link, tr("Invalid binding message")); return; }
            receive(link, doc.object());
            end = link->buffer.indexOf('\n');
        }
}
void PeerManager::request(const QString& value) {
    if (!m_Healthy || busy()) return;
    // This dialog uses the binding endpoint, not the video port.
    const auto url = QUrl::fromUserInput("https://" + value.trimmed());
    const int remotePort = url.port(m_ClientOnly ? 48991 : port());
    if (url.host().isEmpty() || !url.userInfo().isEmpty() || url.path().size() > 1 || url.hasQuery() || url.hasFragment() ||
            remotePort <= 0 || remotePort > 65535) {
        m_Status = tr("Enter an IP address or domain, optionally followed by the binding port."); emit changed(); return;
    }
    auto link = new Link(this); link->socket = new QSslSocket(link); m_Link = link;
    link->transaction = QUuid::createUuid().toString(QUuid::WithoutBraces);
    link->requestedAddress = value.trimmed();
    m_Status = tr("Connecting to the other computer…");
    attach(link);
    SmallTcp::connectAsync(link->socket, url.host(), quint16(remotePort));
    emit changed();
}
void PeerManager::approve(const QString& transaction) {
    if (transaction.isEmpty() || requestId() != transaction) return;
    auto link = m_Link; link->accepted = true;
    send(link, {{"type", "accept"}, {"tx", link->transaction}});
    grant(link); emit changed();
}
void PeerManager::reject(const QString& transaction) {
    if (transaction.isEmpty() || requestId() != transaction) return;
    send(m_Link, {{"type", "reject"}});
    fail(m_Link, tr("Binding declined"));
}
void PeerManager::grant(Link* link) {
    if (!m_ClientOnly && !m_SeamlessHost && !m_Host->available()) {
        const auto message = tr("The bundled DeskPort host is missing. Repair the installation to enable sharing.");
        m_Status = message; emit changed();
        fail(link, message);
        return;
    }
    m_Status = pendingClientOnly() ? tr("Saving client access…") : tr("Saving mutual access…");
    link->peer["ready"] = false;
    m_Peers[link->fingerprint] = link->peer;
    if (!save()) { fail(link, tr("Cannot save binding. No host access was added.")); return; }
    m_TrustInFlight = true;
    m_Host->updatePeerTrust(trustId(link->fingerprint), link->peer["name"].toString(), link->socket->peerCertificate());
    emit changed();
}
void PeerManager::granted(bool success) {
    if (!m_TrustInFlight) return;
    m_TrustInFlight = false;
    if (!m_Revoking.isEmpty()) {
        if (success) {
            const auto old = m_Peers;
            m_Peers.remove(m_Revoking);
            if (!save()) { m_Peers = old; success = false; }
        }
        m_Revoking.clear(); m_Status = success ? tr("This device's access to this computer was removed") : tr("Could not remove access; retry");
        emit changed(); continueDeviceRemoval(success); return;
    }
    auto link = m_Link;
    if (!link || link->ended) { m_Status = tr("Binding interrupted. Review saved device access before retrying."); emit changed(); return; }
    if (!success) { fail(link, tr("Host authorization could not be saved. Binding is incomplete.")); return; }
    link->localReady = true;
    link->peer["granted"] = true;
    m_Peers[link->fingerprint] = mergedPeerEntry(link->fingerprint, link->peer);
    if (!save()) { fail(link, tr("Access was approved but device metadata could not be saved. Binding is incomplete.")); return; }
    if (!m_SeamlessHost && !m_Host->running()) m_Host->start(2560, 1440);
    link->hostReadyRequired = !m_ClientOnly && !m_SeamlessHost &&
        link->peer.value("role").toString() != "client";
    const auto sendReady = [this, link] {
        if (link->ended || link->hostReadySent ||
            (link->hostReadyRequired && !m_Host->canPair())) return;
        link->hostReadySent = true;
        send(link, {{"type", "ready"}, {"tx", link->transaction}, {"hostPort", m_Host->basePort()}});
        finish(link);
    };
    if (link->hostReadyRequired && !m_Host->canPair()) {
        connect(m_Host, &HostManager::changed, link, [sendReady] { sendReady(); });
        QTimer::singleShot(60000, link, [this, link] {
            if (!link->ended && !link->hostReadySent)
                fail(link, QCoreApplication::translate("HostManager", "Host startup timed out; see logs"));
        });
    } else sendReady();
}
void PeerManager::finish(Link* link) {
    if (!link->localReady || !link->remoteReady ||
        (link->hostReadyRequired && !link->hostReadySent)) return;
    link->peer["ready"] = true; link->peer["granted"] = true;
    const auto previous = m_Peers;
    m_Peers[link->fingerprint] = mergedPeerEntry(link->fingerprint, link->peer);
    if (!save()) {
        m_Peers = previous;
        fail(link, tr("Could not persist completed binding")); return;
    }
    const bool clientOnly = link->peer.value("role").toString() == "client";
    if (clientOnly) send(link, {{"type","bound"},{"tx",link->transaction}});
    else emit peerBound(link->peer.toVariantMap(), true);
    m_Status = m_ClientOnly ? tr("Host access saved. This computer can connect to the approved host.") :
        clientOnly ? tr("Client access approved. This device can connect to this computer.") : tr("Bound in both directions. Desktop availability depends on sharing and system permissions.");
    link->ended = true; m_Link = nullptr;
    connect(link->socket, &QSslSocket::disconnected, link, &QObject::deleteLater);
    link->socket->disconnectFromHost();
    QTimer::singleShot(2000, link, &QObject::deleteLater); emit changed();
    emit bindingFinished(link->transaction, true);
}
void PeerManager::transportLost(Link* link) {
    if (link->recovering) return;
    if (link == m_SessionLink && link->lifecycle && link->sessionAdmitted && !m_SessionOperation &&
        m_Revoking != link->fingerprint) {
        link->recovering = true;
        // Preserve the original display snapshot and reservation for this identity.
        if (m_ClipboardLink && m_ClipboardLink->fingerprint == link->fingerprint)
            fail(m_ClipboardLink, tr("Clipboard transport interrupted"));
        QTimer::singleShot(15000, link, [this, link] {
            if (!link->ended && link->recovering) fail(link, tr("Session recovery timed out"));
        });
        emit changed();
        return;
    }
    fail(link, tr("Control connection closed"));
}
void PeerManager::fail(Link* link, const QString& message) {
    if (link->ended) return;
    const bool binding = m_Link == link;
    const bool wasSessionLink = m_SessionLink == link;
    const bool wasDisplayLink = m_DisplayLink == link;
    const bool wasClipboardLink = m_ClipboardLink == link;
    if (!link->endpointRefresh) qWarning() << "Binding:" << message;
    if (link->lifecycle && link->sessionAdmitted && !link->recovering &&
        link->socket->state() == QAbstractSocket::ConnectedState && link->socket->bytesToWrite() <= DeskPortClipboard::MaxFrame)
        send(link, {{"type", DP_MESSAGE_SESSION_ENDED}, {"reason", "ended"}});
    link->ended = true;
    if (m_RefreshLink == link) {
        m_RefreshLink = nullptr;
        link->socket->abort(); link->deleteLater();
        return; // Background reachability failures must not replace UI status.
    }
    if (wasSessionLink) {
        m_SessionLink = nullptr; ++m_SessionEpoch;
        const auto lease = link->sessionLease;
        m_Host->sessionControl({{"action", "release"}, {"lease", lease}}, this, [](QJsonObject) {});
    }
    if (wasClipboardLink) { m_ClipboardLink = nullptr; ++m_SessionEpoch; }
    if (link->clipboardHelper) link->clipboardHelper->closeWriteChannel();
    if (wasDisplayLink) {
        m_DisplayLink = nullptr; ++m_SessionEpoch;
        if (link->parkDisplayOnFail)
            m_Host->parkDisplay(link->fingerprint, link->displayPolicy);
        else m_Host->restoreDisplay();
    } else if (wasSessionLink && !link->parkDisplayOnFail &&
               m_Host->displayParked() && m_Host->parkedDisplayOwner() == link->fingerprint) {
        ++m_SessionEpoch;
        m_Host->restoreDisplay();
    }
    if (m_Link == link) m_Link = nullptr;
    if (binding) m_Status = message;
    else if (!m_Link && m_Healthy && !m_SessionLink && !m_DisplayLink && !m_ClipboardLink &&
             (wasSessionLink || wasDisplayLink || wasClipboardLink)) {
        m_Status = m_ClientOnly ? tr("Ready to request access to another computer")
                                : tr("Ready for binding requests");
    }
    connect(link->socket, &QSslSocket::disconnected, link, &QObject::deleteLater);
    link->socket->disconnectFromHost();
    QTimer::singleShot(2000, link, &QObject::deleteLater); emit changed();
    if (binding) emit bindingFinished(link->transaction, false);
}

void PeerManager::cancel() { if (m_Link) fail(m_Link, tr("Binding cancelled. Review saved access if approval had already completed.")); }
