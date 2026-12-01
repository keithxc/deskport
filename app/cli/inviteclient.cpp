#include "inviteclient.h"
#include "controlclient.h"
#include "backend/inputtestprofile.h"
#include "backend/peerstore.h"
#include "backend/smalltcp.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QStandardPaths>
#include <QUuid>

namespace DeskPortCli {
namespace {

constexpr int kMaxControlFrame = 32768;

bool fail(QString* error, const QString& message) {
    if (error) *error = message;
    return false;
}

QString certFingerprint(const QSslCertificate& cert) {
    return QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex());
}

QSslConfiguration buildClientSsl(const QByteArray& certPem, const QByteArray& keyPem, QString* error) {
    const QSslCertificate cert(certPem);
    const QSslKey key(keyPem, QSsl::Rsa);
    if (cert.isNull() || key.isNull()) {
        fail(error, QStringLiteral("Local DeskPort TLS credentials are invalid."));
        return {};
    }
    QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
    cfg.setProtocol(QSsl::TlsV1_2OrLater);
    cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
    cfg.setLocalCertificate(cert);
    cfg.setPrivateKey(key);
    return cfg;
}

bool connectPinnedTls(QSslSocket& socket, const QString& host, quint16 port,
                      const QString& expectedFp, const QSslConfiguration& sslConfig,
                      int timeoutMs, QSslCertificate* peerCertOut, QString* error) {
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.setSslConfiguration(sslConfig);
    if (!SmallTcp::connectBlocking(socket, host, port, timeoutMs)) {
        return fail(error, QStringLiteral("TLS connection to %1:%2 failed: %3")
                               .arg(host).arg(port).arg(socket.errorString()));
    }
    const QSslCertificate leaf = socket.peerCertificate();
    if (leaf.isNull()) {
        socket.abort();
        return fail(error, QStringLiteral("Remote host presented no TLS certificate."));
    }
    const QString actualFp = certFingerprint(leaf);
    if (actualFp.compare(expectedFp, Qt::CaseInsensitive) != 0) {
        socket.abort();
        return fail(error, QStringLiteral("Host certificate fingerprint mismatch (expected %1, got %2).")
                               .arg(shortFingerprint(expectedFp), shortFingerprint(actualFp)));
    }
    SmallTcp::accepted(socket, host, port);
    if (peerCertOut) *peerCertOut = leaf;
    return true;
}

bool readJsonLine(QSslSocket& socket, QByteArray& buffer, QJsonObject* out, int timeoutMs, QString* error) {
    QElapsedTimer timer;
    timer.start();
    while (true) {
        const int nl = buffer.indexOf('\n');
        if (nl >= 0) {
            if (nl > kMaxControlFrame) return fail(error, QStringLiteral("Control frame exceeded size limit."));
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(buffer.left(nl), &parseError);
            buffer.remove(0, nl + 1);
            if (parseError.error != QJsonParseError::NoError || !doc.isObject())
                return fail(error, QStringLiteral("Host sent malformed control JSON."));
            *out = doc.object();
            return true;
        }
        if (buffer.size() > kMaxControlFrame)
            return fail(error, QStringLiteral("Control frame exceeded size limit."));
        const int remaining = timeoutMs - int(timer.elapsed());
        if (remaining <= 0) return fail(error, QStringLiteral("Timed out waiting for host response."));
        if (socket.bytesAvailable() == 0 && !socket.waitForReadyRead(qMin(500, remaining))) {
            if (socket.state() != QAbstractSocket::ConnectedState)
                return fail(error, QStringLiteral("Host closed the control connection."));
            continue;
        }
        buffer.append(socket.read(kMaxControlFrame - buffer.size() + 1));
    }
}

bool writeJsonLine(QSslSocket& socket, const QJsonObject& obj, int timeoutMs, QString* error) {
    const QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
    if (socket.write(line) != line.size())
        return fail(error, QStringLiteral("Could not send control message to host."));
    if (socket.bytesToWrite() > 0 && !socket.waitForBytesWritten(timeoutMs))
        return fail(error, QStringLiteral("Timed out sending control message to host."));
    return true;
}

bool checkSavedPinConflict(const QString& peersPath, const QString& hostId,
                           const QString& expectedFp, bool* alreadyBoundOut, QString* error) {
    if (alreadyBoundOut) *alreadyBoundOut = false;
    if (peersPath.isEmpty()) return true;
    bool ok = false;
    const QJsonObject root = PeerStore::read(peersPath, &ok);
    if (!ok) return fail(error, QStringLiteral("Saved peers file is unreadable."));
    const QJsonObject peers = root.value(QStringLiteral("peers")).toObject();
    for (auto it = peers.constBegin(); it != peers.constEnd(); ++it) {
        const QJsonObject rec = it.value().toObject();
        const QString savedId = rec.value(QStringLiteral("hostId")).toString();
        const bool sameFp = it.key().compare(expectedFp, Qt::CaseInsensitive) == 0;
        const bool sameId = !savedId.isEmpty() && savedId.compare(hostId, Qt::CaseInsensitive) == 0;
        if (sameId && !sameFp)
            return fail(error, QStringLiteral("Saved host pin conflict: this host ID is already bound to a different certificate."));
        if (sameFp && !savedId.isEmpty() && !sameId)
            return fail(error, QStringLiteral("Saved host pin conflict: this certificate is already bound to a different host ID."));
        if (sameFp && sameId && rec.value(QStringLiteral("ready")).toBool() && rec.value(QStringLiteral("granted")).toBool()) {
            if (alreadyBoundOut) *alreadyBoundOut = true;
        }
    }
    return true;
}

bool validateHostHello(const QJsonObject& hello, const ConnectKey& key, QJsonObject* metaOut, QString* error) {
    if (hello.value(QStringLiteral("type")).toString() != QStringLiteral("hello"))
        return fail(error, QStringLiteral("Expected host hello message."));
    const QJsonObject meta = hello.value(QStringLiteral("meta")).toObject();
    if (meta.value(QStringLiteral("version")).toInt() != 1)
        return fail(error, QStringLiteral("Unsupported host protocol version."));
    if (meta.value(QStringLiteral("clientBinding")).toInt() != 1 ||
        meta.value(QStringLiteral("pairingInvite")).toInt() != 1)
        return fail(error, QStringLiteral("Host does not advertise pairing invitation support."));
    const QString id = meta.value(QStringLiteral("hostId")).toString();
    if (id.compare(key.hostId, Qt::CaseInsensitive) != 0)
        return fail(error, QStringLiteral("Host ID mismatch during handshake."));
    const QString name = meta.value(QStringLiteral("name")).toString();
    if (name.trimmed().isEmpty() || name.size() > 64 ||
        name.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]"))))
        return fail(error, QStringLiteral("Host advertised an invalid device name."));
    const QSslCertificate streamCert(meta.value(QStringLiteral("hostCert")).toString().toUtf8());
    const int hostPort = meta.value(QStringLiteral("hostPort")).toInt();
    if (streamCert.isNull() || hostPort < 1024 || hostPort > 65514)
        return fail(error, QStringLiteral("Host advertised invalid streaming credentials or port."));
    if (metaOut) *metaOut = meta;
    return true;
}

QString sanitizeClientName(QString name) {
    name = name.trimmed();
    QString clean;
    clean.reserve(qMin(64, name.size()));
    for (const QChar ch : name) {
        if (ch.unicode() >= 0x20 && ch.unicode() != 0x7f) clean.append(ch);
        if (clean.size() >= 64) break;
    }
    return clean.trimmed().isEmpty() ? QStringLiteral("DeskPort CLI") : clean.trimmed();
}

QStringList collectPeerAddresses(const QJsonObject& peer) {
    QStringList list;
    const QString primary = peer.value(QStringLiteral("address")).toString().trimmed();
    if (!primary.isEmpty()) list.append(primary);
    for (const QJsonValue& val : peer.value(QStringLiteral("addresses")).toArray()) {
        const QString addr = val.toString().trimmed();
        if (!addr.isEmpty() && !list.contains(addr, Qt::CaseInsensitive)) list.append(addr);
    }
    return list;
}

} // namespace

QString defaultPeersPath() {
    if (!InputTestProfile::root().isEmpty())
        return InputTestProfile::root() + QStringLiteral("/data/binding/peers.json");
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
           QStringLiteral("/binding/peers.json");
}

bool previewInvite(const ConnectKey& key, const QByteArray& clientCertPem,
                   const QByteArray& clientKeyPem, const QString& peersPath,
                   InvitePreview* out, QString* error, int timeoutMs) {
    if (!key.valid()) return fail(error, QStringLiteral("Invalid connect key."));
    bool alreadyBound = false;
    if (!checkSavedPinConflict(peersPath, key.hostId, key.fingerprint, &alreadyBound, error)) return false;

    const QSslConfiguration ssl = buildClientSsl(clientCertPem, clientKeyPem, error);
    if (ssl.localCertificate().isNull()) return false;

    QSslSocket socket;
    if (!connectPinnedTls(socket, key.host, key.port, key.fingerprint, ssl, timeoutMs, nullptr, error))
        return false;

    QByteArray buffer;
    QJsonObject hello, meta;
    if (!readJsonLine(socket, buffer, &hello, timeoutMs, error)) return false;
    socket.disconnectFromHost();
    if (!validateHostHello(hello, key, &meta, error)) return false;

    if (out) {
        out->hostName = meta.value(QStringLiteral("name")).toString();
        out->hostOs = meta.value(QStringLiteral("os")).toString();
        out->hostId = meta.value(QStringLiteral("hostId")).toString();
        out->entry = key.entry;
        out->fingerprint = key.fingerprint;
        out->hostPort = quint16(meta.value(QStringLiteral("hostPort")).toInt());
        out->alreadyBound = alreadyBound;
    }
    return true;
}

bool redeemInvite(const ConnectKey& key, const QByteArray& clientCertPem,
                  const QByteArray& clientKeyPem, const QString& clientName,
                  const QString& peersPath, ResolvedHost* out, QString* error,
                  int timeoutMs) {
    if (!key.valid()) return fail(error, QStringLiteral("Invalid connect key."));
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (key.expiresAt <= now)
        return fail(error, QStringLiteral("Connect key expired before confirmation."));
    if (key.expiresAt > now + kConnectKeyMaxLifetimeSeconds + kConnectKeyClockSkewSeconds)
        return fail(error, QStringLiteral("Connect key expiry exceeds allowed clock skew."));

    bool alreadyBound = false;
    if (!checkSavedPinConflict(peersPath, key.hostId, key.fingerprint, &alreadyBound, error)) return false;

    const QSslConfiguration ssl = buildClientSsl(clientCertPem, clientKeyPem, error);
    if (ssl.localCertificate().isNull()) return false;

    QSslSocket socket;
    QSslCertificate peerLeaf;
    if (!connectPinnedTls(socket, key.host, key.port, key.fingerprint, ssl, timeoutMs, &peerLeaf, error))
        return false;

    QByteArray buffer;
    QJsonObject hello, meta;
    if (!readJsonLine(socket, buffer, &hello, timeoutMs, error)) return false;
    if (!validateHostHello(hello, key, &meta, error)) return false;

    const QString tx = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject request{
        {QStringLiteral("type"), QStringLiteral("request")},
        {QStringLiteral("tx"), tx},
        {QStringLiteral("inviteToken"), key.token},
        {QStringLiteral("meta"), QJsonObject{
            {QStringLiteral("version"), 1},
            {QStringLiteral("clientBinding"), 1},
            {QStringLiteral("role"), QStringLiteral("client")},
            {QStringLiteral("name"), sanitizeClientName(clientName)}
        }}
    };
    if (!writeJsonLine(socket, request, timeoutMs, error)) return false;

    enum Stage { WaitPending, WaitAccept, WaitReady, WaitBound };
    Stage stage = WaitPending;
    quint16 grantedHostPort = 0;
    QElapsedTimer deadline;
    deadline.start();

    while (true) {
        const int remaining = timeoutMs - int(deadline.elapsed());
        if (remaining <= 0) return fail(error, QStringLiteral("Timed out completing invitation handshake."));
        QJsonObject msg;
        if (!readJsonLine(socket, buffer, &msg, remaining, error)) return false;
        const QString type = msg.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("error") || type == QStringLiteral("reject")) {
            const QString detail = msg.value(QStringLiteral("message")).toString();
            return fail(error, detail.isEmpty() ? QStringLiteral("Host rejected the connect key.") : detail);
        }
        if (msg.value(QStringLiteral("tx")).toString() != tx)
            return fail(error, QStringLiteral("Transaction ID mismatch during invitation handshake."));

        if (stage == WaitPending && type == QStringLiteral("pending")) {
            stage = WaitAccept;
        } else if (stage == WaitAccept && type == QStringLiteral("accept")) {
            stage = WaitReady;
        } else if (stage == WaitReady && type == QStringLiteral("ready")) {
            const int hp = msg.value(QStringLiteral("hostPort")).toInt();
            if (hp < 1024 || hp > 65514)
                return fail(error, QStringLiteral("Host returned an invalid streaming port."));
            grantedHostPort = quint16(hp);
            if (!writeJsonLine(socket, {{QStringLiteral("type"), QStringLiteral("client-ready")},
                                        {QStringLiteral("tx"), tx}}, remaining, error)) {
                return false;
            }
            stage = WaitBound;
        } else if (stage == WaitBound && type == QStringLiteral("bound")) {
            break;
        } else {
            return fail(error, QStringLiteral("Unexpected handshake message '%1'.").arg(type));
        }
    }
    socket.disconnectFromHost();

    QJsonObject peerRecord = meta;
    peerRecord.remove(QStringLiteral("ready"));
    peerRecord.remove(QStringLiteral("granted"));
    peerRecord[QStringLiteral("outboundOnly")] = true;
    peerRecord[QStringLiteral("address")] = key.host;
    peerRecord[QStringLiteral("requestedAddress")] = key.entry;
    peerRecord[QStringLiteral("resolvedAddress")] = socket.peerAddress().toString();
    peerRecord[QStringLiteral("bindingPort")] = int(key.port);
    peerRecord[QStringLiteral("hostPort")] = int(grantedHostPort);
    peerRecord[QStringLiteral("clientCert")] = QString::fromUtf8(peerLeaf.toPem());
    peerRecord[QStringLiteral("ready")] = true;
    peerRecord[QStringLiteral("granted")] = true;

    if (out) {
        out->name = meta.value(QStringLiteral("name")).toString();
        out->hostId = meta.value(QStringLiteral("hostId")).toString();
        out->address = key.host;
        out->requestedAddress = key.entry;
        out->bindingPort = key.port;
        out->hostPort = grantedHostPort;
        out->bindingFingerprint = key.fingerprint;
        out->bindingCertPem = peerLeaf.toPem();
        out->streamCertPem = meta.value(QStringLiteral("hostCert")).toString().toUtf8();
        out->peerRecord = peerRecord;
        out->alreadyBound = alreadyBound;
    }
    return true;
}

bool persistResolvedPeer(const ResolvedHost& host, const QString& peersPath,
                         const QString& controlDirectory, QString* error) {
    if (host.bindingFingerprint.size() != 64 || host.peerRecord.isEmpty())
        return fail(error, QStringLiteral("Resolved host record is incomplete."));

    const QByteArray payload = QJsonDocument(QJsonObject{
        {QStringLiteral("fingerprint"), host.bindingFingerprint},
        {QStringLiteral("peer"), host.peerRecord}
    }).toJson(QJsonDocument::Compact);

    QJsonObject response;
    if (sendControlRequest({QStringLiteral("import-peer"), QString::fromUtf8(payload)}, &response, controlDirectory)) {
        return true;
    }
    // If a local DeskPort instance is running and explicitly rejected import, do not race peers.json.
    const QString code = response.value(QStringLiteral("code")).toString();
    if (!code.isEmpty() && code != QStringLiteral("unavailable")) {
        return fail(error, response.value(QStringLiteral("error")).toString());
    }

    if (peersPath.isEmpty()) return true;
    QDir().mkpath(QFileInfo(peersPath).absolutePath());
    bool ok = false;
    QJsonObject root = PeerStore::read(peersPath, &ok);
    if (!ok) return fail(error, QStringLiteral("Could not read saved peers store."));
    QJsonObject peers = root.value(QStringLiteral("peers")).toObject();
    const QJsonObject previous = peers.value(host.bindingFingerprint).toObject();
    QJsonObject merged = host.peerRecord;
    if (!previous.isEmpty()) {
        const QString prevHostId = previous.value(QStringLiteral("hostId")).toString();
        if (!prevHostId.isEmpty() && prevHostId.compare(host.hostId, Qt::CaseInsensitive) != 0)
            return fail(error, QStringLiteral("Saved host pin conflict while persisting binding."));
        if (previous.value(QStringLiteral("customName")).toBool()) {
            merged[QStringLiteral("name")] = previous.value(QStringLiteral("name"));
            merged[QStringLiteral("customName")] = true;
        }
        QStringList addrs = collectPeerAddresses(host.peerRecord);
        for (const QString& oldAddr : collectPeerAddresses(previous)) {
            if (!addrs.contains(oldAddr, Qt::CaseInsensitive)) addrs.append(oldAddr);
        }
        merged[QStringLiteral("address")] = addrs.value(0);
        if (addrs.size() > 1) merged[QStringLiteral("addresses")] = QJsonArray::fromStringList(addrs);
    }
    peers[host.bindingFingerprint] = merged;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("peers")] = peers;
    if (!PeerStore::write(peersPath, root))
        return fail(error, QStringLiteral("Could not write saved peers store."));
    return true;
}

bool resolveSavedHost(const QString& target, const QByteArray& clientCertPem,
                      const QByteArray& clientKeyPem, const QString& peersPath,
                      ResolvedHost* out, QString* error, bool refreshEndpoint,
                      int timeoutMs) {
    const QString needle = target.trimmed();
    if (needle.isEmpty()) return fail(error, QStringLiteral("Host name, ID, or address is required."));
    bool ok = false;
    const QJsonObject root = PeerStore::read(peersPath, &ok);
    if (!ok) return fail(error, QStringLiteral("Could not read saved DeskPort devices."));
    const QJsonObject peers = root.value(QStringLiteral("peers")).toObject();

    QString matchedFp;
    QJsonObject matchedPeer;
    int matches = 0;
    for (auto it = peers.constBegin(); it != peers.constEnd(); ++it) {
        const QJsonObject rec = it.value().toObject();
        if (rec.value(QStringLiteral("role")).toString() == QStringLiteral("client")) continue;
        if (!rec.value(QStringLiteral("ready")).toBool() || !rec.value(QStringLiteral("granted")).toBool()) continue;
        const QString id = rec.value(QStringLiteral("hostId")).toString();
        const QString name = rec.value(QStringLiteral("name")).toString();
        const QStringList addrs = collectPeerAddresses(rec);
        const bool hit = id.compare(needle, Qt::CaseInsensitive) == 0 ||
                         name.compare(needle, Qt::CaseInsensitive) == 0 ||
                         addrs.contains(needle, Qt::CaseInsensitive);
        if (hit) {
            matchedFp = it.key();
            matchedPeer = rec;
            ++matches;
        }
    }
    if (matches == 0)
        return fail(error, QStringLiteral("No saved DeskPort host matches '%1'. Run `deskport key` on the host to get a connect key.").arg(needle));
    if (matches > 1)
        return fail(error, QStringLiteral("Multiple saved hosts match '%1'. Specify the host UUID or address.").arg(needle));

    const QStringList addrs = collectPeerAddresses(matchedPeer);
    if (addrs.isEmpty()) return fail(error, QStringLiteral("Saved host '%1' has no address.").arg(needle));

    const quint16 bindingPort = quint16(matchedPeer.value(QStringLiteral("bindingPort")).toInt(48991));
    quint16 hostPort = quint16(matchedPeer.value(QStringLiteral("hostPort")).toInt());
    QString selectedAddress = addrs.first();
    const QByteArray streamCertPem = matchedPeer.value(QStringLiteral("hostCert")).toString().toUtf8();
    const QByteArray bindingCertPem = matchedPeer.value(QStringLiteral("clientCert")).toString().toUtf8();
    const QString hostId = matchedPeer.value(QStringLiteral("hostId")).toString();

    if (refreshEndpoint && !clientCertPem.isEmpty() && !clientKeyPem.isEmpty()) {
        const QSslConfiguration ssl = buildClientSsl(clientCertPem, clientKeyPem, nullptr);
        if (!ssl.localCertificate().isNull()) {
            for (const QString& candidate : addrs) {
                QSslSocket socket;
                QString dummyErr;
                if (!connectPinnedTls(socket, candidate, bindingPort, matchedFp, ssl, timeoutMs, nullptr, &dummyErr))
                    continue;
                QByteArray buf;
                QJsonObject hello;
                if (!readJsonLine(socket, buf, &hello, timeoutMs, &dummyErr)) continue;
                selectedAddress = candidate;
                if (hello.value(QStringLiteral("meta")).toObject().value(QStringLiteral("endpointRefresh")).toInt() == 1 &&
                    writeJsonLine(socket, {{QStringLiteral("type"), QStringLiteral("endpoint-query")}}, timeoutMs, &dummyErr)) {
                    QJsonObject reply;
                    if (readJsonLine(socket, buf, &reply, timeoutMs, &dummyErr) &&
                        reply.value(QStringLiteral("type")).toString() == QStringLiteral("endpoint-result")) {
                        const QJsonObject meta = reply.value(QStringLiteral("meta")).toObject();
                        const int freshPort = meta.value(QStringLiteral("hostPort")).toInt();
                        if (freshPort >= 1024 && freshPort <= 65514 &&
                            meta.value(QStringLiteral("hostId")).toString().compare(hostId, Qt::CaseInsensitive) == 0 &&
                            QSslCertificate(meta.value(QStringLiteral("hostCert")).toString().toUtf8()) == QSslCertificate(streamCertPem)) {
                            hostPort = quint16(freshPort);
                        }
                    }
                }
                socket.disconnectFromHost();
                break;
            }
        }
    }

    if (hostPort < 1024 || hostPort > 65514)
        return fail(error, QStringLiteral("Saved host '%1' has an invalid streaming port.").arg(needle));

    if (out) {
        out->name = matchedPeer.value(QStringLiteral("name")).toString();
        out->hostId = hostId;
        out->address = selectedAddress;
        out->requestedAddress = matchedPeer.value(QStringLiteral("requestedAddress")).toString();
        out->bindingPort = bindingPort;
        out->hostPort = hostPort;
        out->bindingFingerprint = matchedFp;
        out->bindingCertPem = bindingCertPem;
        out->streamCertPem = streamCertPem;
        out->peerRecord = matchedPeer;
        out->alreadyBound = true;
    }
    return true;
}

bool tryReuseBoundHostForKey(const ConnectKey& key, const QByteArray& clientCertPem,
                             const QByteArray& clientKeyPem, const QString& peersPath,
                             ResolvedHost* out, int timeoutMs) {
    if (!key.valid() || peersPath.isEmpty() || !QFile::exists(peersPath)) return false;
    bool ok = false;
    const QJsonObject peers = PeerStore::read(peersPath, &ok).value(QStringLiteral("peers")).toObject();
    if (!ok) return false;
    const QJsonObject rec = peers.value(key.fingerprint).toObject();
    if (rec.isEmpty() || rec.value(QStringLiteral("role")).toString() == QStringLiteral("client") ||
        !rec.value(QStringLiteral("ready")).toBool() || !rec.value(QStringLiteral("granted")).toBool()) {
        return false;
    }
    const QString savedId = rec.value(QStringLiteral("hostId")).toString();
    if (!savedId.isEmpty() && savedId.compare(key.hostId, Qt::CaseInsensitive) != 0) return false;

    QString ignoredErr;
    const QSslConfiguration sslConfig = buildClientSsl(clientCertPem, clientKeyPem, &ignoredErr);
    if (sslConfig.localCertificate().isNull()) return false;

    QSslSocket socket;
    QSslCertificate peerLeaf;
    QByteArray readBuf;
    QJsonObject hello;
    QElapsedTimer deadline;
    deadline.start();
    if (!connectPinnedTls(socket, key.host, key.port, key.fingerprint, sslConfig,
                          timeoutMs, &peerLeaf, &ignoredErr) ||
        !readJsonLine(socket, readBuf, &hello, qMax(500, timeoutMs - int(deadline.elapsed())), &ignoredErr) ||
        hello.value(QStringLiteral("type")).toString() != QStringLiteral("hello")) {
        socket.abort();
        return false;
    }
    const int rem = qMax(500, timeoutMs - int(deadline.elapsed()));
    if (!writeJsonLine(socket, {{QStringLiteral("type"), QStringLiteral("endpoint-query")}}, rem, &ignoredErr)) {
        socket.abort();
        return false;
    }
    QJsonObject resp;
    if (!readJsonLine(socket, readBuf, &resp, qMax(500, timeoutMs - int(deadline.elapsed())), &ignoredErr) ||
        resp.value(QStringLiteral("type")).toString() != QStringLiteral("endpoint-result")) {
        socket.abort();
        return false;
    }
    socket.disconnectFromHost();

    const QJsonObject meta = resp.value(QStringLiteral("meta")).toObject();
    const int hp = meta.value(QStringLiteral("hostPort")).toInt(rec.value(QStringLiteral("hostPort")).toInt());
    const QByteArray streamCert = meta.value(QStringLiteral("hostCert")).toString().isEmpty()
        ? rec.value(QStringLiteral("hostCert")).toString().toUtf8()
        : meta.value(QStringLiteral("hostCert")).toString().toUtf8();
    if (hp < 1024 || hp > 65514 || streamCert.isEmpty()) return false;

    if (out) {
        out->name = rec.value(QStringLiteral("name")).toString(meta.value(QStringLiteral("name")).toString());
        out->hostId = savedId.isEmpty() ? key.hostId : savedId;
        out->address = key.host;
        out->requestedAddress = key.entry;
        out->bindingPort = key.port;
        out->hostPort = quint16(hp);
        out->bindingFingerprint = key.fingerprint;
        out->bindingCertPem = peerLeaf.toPem();
        out->streamCertPem = streamCert;
        out->peerRecord = rec;
        out->alreadyBound = true;
    }
    return true;
}

} // namespace DeskPortCli
