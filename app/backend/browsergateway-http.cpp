#include "browsergateway-internal.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>

using namespace BrowserGatewayDetail;

void BrowserGateway::accept(qintptr descriptor) {
    auto socket = new QSslSocket;
    if (!socket->setSocketDescriptor(descriptor)) { delete socket; return; }
    int sameAddress = 0;
    for (auto connection : m_Connections)
        if (connection->socket->peerAddress() == socket->peerAddress()) ++sameAddress;
    // A tailnet peer is accepted only on a tailnet listener; the same RFC 6598
    // range arriving on a LAN listener could be carrier NAT and stays refused.
    const bool tailnetPeer = sharedAddressSpace(socket->peerAddress()) && sharedAddressSpace(socket->localAddress());
    if (m_Connections.size() >= 32 || sameAddress >= 8 || (!localAddress(socket->peerAddress()) && !tailnetPeer)) {
        socket->abort(); delete socket; return;
    }
    auto connection = new Connection(this);
    connection->socket = socket; socket->setParent(connection);
    m_Connections.insert(connection);
    connect(connection, &QObject::destroyed, this, [this, connection] { m_Connections.remove(connection); });
    auto configuration = QSslConfiguration::defaultConfiguration();
    configuration.setLocalCertificateChain(m_Certificates);
    configuration.setPrivateKey(m_PrivateKey);
    configuration.setProtocol(QSsl::TlsV1_2OrLater);
    configuration.setPeerVerifyMode(QSslSocket::VerifyNone);
    socket->setSslConfiguration(configuration);
    socket->setReadBufferSize(MaxBody + MaxHeaders + 1);
    connect(socket, &QSslSocket::readyRead, connection, [this, connection] { receive(connection); });
    connect(socket, &QSslSocket::disconnected, connection, &QObject::deleteLater);
    connect(socket, qOverload<QAbstractSocket::SocketError>(&QSslSocket::errorOccurred), connection,
        [connection](QAbstractSocket::SocketError) { connection->deleteLater(); });
    QTimer::singleShot(10000, connection, [connection] {
        if (!connection->dispatched) { connection->socket->abort(); connection->deleteLater(); }
    });
    QTimer::singleShot(45000, connection, [this, connection] {
        if (!connection->replied) error(connection, 504, "timeout", tr("The browser operation timed out."));
    });
    // Wait for the first byte so plain http:// visits to this port get a safe
    // redirect to https:// while TLS handshakes start transparently.
}

void BrowserGateway::receive(Connection* connection) {
    if (connection->replied || connection->dispatched) return;
    if (!connection->tlsStarted) {
        char first = 0;
        if (connection->socket->peek(&first, 1) != 1) return;
        if (static_cast<unsigned char>(first) == 0x16) {
            connection->tlsStarted = true;
            connection->socket->startServerEncryption();
            return;
        }
        if (first != 'G' && first != 'H') {
            connection->socket->abort();
            connection->deleteLater();
            return;
        }
        connection->buffer += connection->socket->readAll();
        const int end = connection->buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            if (connection->buffer.size() > MaxHeaders) { connection->socket->abort(); connection->deleteLater(); }
            return;
        }
        connection->dispatched = true;
        connection->replied = true;
        const auto lines = connection->buffer.left(end).split('\n');
        const auto request = lines.first().trimmed().split(' ');
        QByteArray host;
        if (request.size() == 3 && (request[0] == "GET" || request[0] == "HEAD") &&
            (request[2] == "HTTP/1.1" || request[2] == "HTTP/1.0")) {
            for (int i = 1; i < lines.size(); ++i) {
                const auto line = lines[i].trimmed();
                const int colon = line.indexOf(':');
                if (colon > 0 && line.left(colon).toLower() == "host") {
                    if (!host.isEmpty()) { host.clear(); break; }
                    host = line.mid(colon + 1).trimmed();
                }
            }
        }
        if (!host.isEmpty() && permittedHost(host)) {
            const QByteArray response =
                "HTTP/1.1 308 Permanent Redirect\r\n"
                "Location: https://" + host + "/\r\n"
                "Connection: close\r\n"
                "Content-Length: 0\r\n"
                "Cache-Control: no-store\r\n\r\n";
            connection->socket->write(response);
        } else {
            connection->socket->write(
                "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
        }
        connection->socket->disconnectFromHost();
        return;
    }
    if (!connection->socket->isEncrypted()) return;
    connection->buffer += connection->socket->readAll();
    if (connection->buffer.size() > MaxHeaders + MaxBody) {
        error(connection, 413, "too-large", "Request exceeded the browser limit."); return;
    }
    if (connection->contentLength < 0) {
        const int end = connection->buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            if (connection->buffer.size() > MaxHeaders) error(connection, 431, "too-large", "HTTP headers are too large.");
            return;
        }
        if (end > MaxHeaders) { error(connection, 431, "too-large", "HTTP headers are too large."); return; }
        const auto lines = connection->buffer.left(end).split('\n');
        const auto request = lines.first().trimmed().split(' ');
        if (request.size() != 3 || request[2] != "HTTP/1.1" || (request[0] != "GET" && request[0] != "POST")) {
            error(connection, 400, "invalid-request", "Unsupported HTTP request."); return;
        }
        connection->method = request[0]; connection->path = request[1];
        for (int i = 1; i < lines.size(); ++i) {
            const auto line = lines[i].trimmed();
            const int colon = line.indexOf(':');
            if (colon <= 0 || lines[i].startsWith(' ') || lines[i].startsWith('\t')) {
                error(connection, 400, "invalid-request", "Invalid HTTP header."); return;
            }
            const auto name = line.left(colon).toLower(), value = line.mid(colon + 1).trimmed();
            bool validValue = true;
            for (char byte : value) if ((static_cast<unsigned char>(byte) < 32 && byte != '\t') || byte == 127) validValue = false;
            if (connection->headers.contains(name) || !validValue ||
                !QRegularExpression("^[!#$%&'*+.^_`|~0-9a-z-]+$").match(QString::fromLatin1(name)).hasMatch()) {
                error(connection, 400, "invalid-request", "Duplicate or invalid HTTP header."); return;
            }
            connection->headers.insert(name, value);
        }
        if (!permittedHost(connection->headers.value("host")) || connection->headers.contains("transfer-encoding")) {
            error(connection, 400, "invalid-request", "Invalid HTTP authority or transfer encoding."); return;
        }
        bool numeric = false;
        const auto length = connection->headers.value("content-length", "0");
        const auto parsed = length.toLongLong(&numeric);
        if (!numeric || parsed < 0 || parsed > MaxBody || !QRegularExpression("^[0-9]+$").match(QString::fromLatin1(length)).hasMatch()) {
            error(connection, 413, "too-large", "Invalid request length."); return;
        }
        connection->contentLength = int(parsed);
        connection->buffer.remove(0, end + 4);
    }
    if (connection->buffer.size() < connection->contentLength) return;
    if (connection->buffer.size() != connection->contentLength) {
        error(connection, 400, "invalid-request", "HTTP pipelining is not supported."); return;
    }
    connection->body = connection->buffer;
    connection->buffer.clear(); connection->dispatched = true;
    dispatch(connection);
}

bool BrowserGateway::permittedHost(const QByteArray& host) const {
    const QUrl url(QString::fromLatin1("https://" + host));
    return url.isValid() && url.userInfo().isEmpty() && url.path().isEmpty() && url.query().isEmpty() &&
        url.fragment().isEmpty() && url.port(443) == m_Port && m_Hosts.contains(url.host().toLower());
}

QString BrowserGateway::authenticated(Connection* connection) const {
    const auto key = cookieKey(connection->headers.value("cookie"));
    const auto found = m_Sessions.constFind(key);
    if (found == m_Sessions.constEnd() || now() - found->lastSeen > m_Options.sessionIdleSeconds * 1000LL ||
        now() - found->created > 8 * 60 * 60 * 1000LL ||
        !equal(found->csrf.toLatin1(), connection->headers.value("x-deskport-session"))) return {};
    if (!found->pairingId.isEmpty() && (!m_Pairings.contains(found->pairingId) ||
        m_Pairings.value(found->pairingId).expiresAt <= QDateTime::currentMSecsSinceEpoch())) return {};
    return key;
}

void BrowserGateway::dispatch(Connection* connection) {
    const auto origin = connection->headers.value("origin");
    if ((!origin.isEmpty() && origin != "https://" + connection->headers.value("host")) ||
        (connection->method == "POST" && origin.isEmpty()) ||
        connection->headers.value("sec-fetch-site") == "cross-site") {
        error(connection, 403, "origin", "Use the browser page on this HTTPS origin."); return;
    }
    if (connection->method == "GET" && !connection->path.startsWith("/api/")) {
        if (connection->path == "/favicon.ico") {
            respond(connection, 204, {}, "image/x-icon"); return;
        }
        QString resource;
        QByteArray contentType;
        if (connection->path == "/" || connection->path == "/index.html") { resource = ":/browser/index.html"; contentType = "text/html; charset=utf-8"; }
        else if (connection->path == "/controls.js") { resource = ":/browser/controls.js"; contentType = "application/javascript; charset=utf-8"; }
        else if (connection->path == "/input.js") { resource = ":/browser/input.js"; contentType = "application/javascript; charset=utf-8"; }
        else if (connection->path == "/session.js") { resource = ":/browser/session.js"; contentType = "application/javascript; charset=utf-8"; }
        else if (connection->path == "/app.js") { resource = ":/browser/app.js"; contentType = "application/javascript; charset=utf-8"; }
        else if (connection->path == "/i18n.js") { resource = ":/browser/i18n.js"; contentType = "application/javascript; charset=utf-8"; }
        else if (connection->path == "/i18n-data.js") { resource = ":/browser/i18n-data.js"; contentType = "application/javascript; charset=utf-8"; }
        else if (connection->path == "/style.css") { resource = ":/browser/style.css"; contentType = "text/css; charset=utf-8"; }
        else if (connection->path == "/icon.svg") { resource = ":/browser/icon.svg"; contentType = "image/svg+xml"; }
        else if (connection->path == "/manifest.webmanifest") { resource = ":/browser/manifest.webmanifest"; contentType = "application/manifest+json; charset=utf-8"; }
        else { error(connection, 404, "not-found", "Resource not found."); return; }
        QFile file(resource);
        if (!file.open(QIODevice::ReadOnly)) { error(connection, 503, "unavailable", "The browser client is not included in this build."); return; }
        auto content = file.readAll();
        if (resource == ":/browser/index.html") content.replace("@DESKPORT_VERSION@", QCoreApplication::applicationVersion().toHtmlEscaped().toUtf8());
        bool gzipped = false;
        if (content.size() >= 1024 && acceptsGzip(connection->headers.value("accept-encoding"))) {
            const auto compressed = gzipCompress(content);
            if (!compressed.isEmpty() && compressed.size() < content.size()) { content = compressed; gzipped = true; }
        }
        respond(connection, 200, content, contentType, {}, gzipped); return;
    }
    QJsonObject body;
    if (connection->method == "POST") {
        if (connection->headers.value("content-type").split(';').first().trimmed() != "application/json") {
            error(connection, 415, "invalid-request", "Expected application/json."); return;
        }
        QJsonParseError parse;
        const auto json = QJsonDocument::fromJson(connection->body, &parse);
        if (parse.error != QJsonParseError::NoError || !json.isObject()) {
            error(connection, 400, "invalid-request", "Expected a JSON object."); return;
        }
        body = json.object();
    } else if (!connection->body.isEmpty()) { error(connection, 400, "invalid-request", "Unexpected request body."); return; }
    if (connection->path == "/api/login/tailnet" && connection->method == "POST") {
        if (body.contains("probe") && !body.value("probe").isBool()) {
            error(connection, 400, "invalid-request", "Expected a probe flag."); return;
        }
        // Every page load probes once; a LAN page must not spend code sign-in attempts.
        if (!tailnetEligible(connection)) {
            error(connection, 403, "tailnet-unavailable", "Enter the computer's access code on this network."); return;
        }
        if (!loginAllowed(connection->socket->peerAddress().toString())) {
            error(connection, 429, "rate-limited", "Too many attempts. Wait before trying again."); return;
        }
        const bool probe = body.value("probe").toBool();
        const QPointer<Connection> guarded(connection);
        const QPointer<BrowserGateway> self(this);
        tailnetOwner(connection->socket->peerAddress(), [self, guarded, probe](bool owner) {
            if (!self || !guarded || guarded->replied) return;
            if (!owner) {
                self->error(guarded, 401, "tailnet-denied", "This Tailscale device does not belong to this computer's user."); return;
            }
            // A probe only lets the page hide the code field; it never creates a session.
            if (probe) { self->respond(guarded, 200, "{\"ok\":true,\"tailnet\":true}"); return; }
            if (!self->sessionAvailable(guarded)) return;
            self->createSession(guarded, {});
        });
        return;
    }
    if (connection->path == "/api/login" && connection->method == "POST") {
        if (!loginAllowed(connection->socket->peerAddress().toString())) {
            error(connection, 429, "rate-limited", "Too many attempts. Wait before trying again."); return;
        }
        if (m_LockedUntil > now()) {
            error(connection, 429, "code-locked", "Too many wrong codes. Code sign-in is paused for 15 minutes."); return;
        }
        if (!acceptCode(body.value("code").toString().trimmed().toLatin1())) {
            error(connection, 401, "unauthorized", "The access code is incorrect or has expired."); return;
        }
        if ((body.contains("remember") && !body.value("remember").isBool()) ||
            (body.contains("deviceName") && (!body.value("deviceName").isString() ||
                !validDeviceName(body.value("deviceName").toString().trimmed())))) {
            error(connection, 400, "invalid-request", "Expected a remember flag and a device name of 1 to 64 characters."); return;
        }
        if (!sessionAvailable(connection)) return;
        if (!body.value("remember").toBool()) { createSession(connection, {}); return; }
        auto updated = m_Pairings;
        const auto current = QDateTime::currentMSecsSinceEpoch();
        for (auto it = updated.begin(); it != updated.end();) {
            if (it->expiresAt <= current) it = updated.erase(it); else ++it;
        }
        QString id = pairingFor(connection);
        QByteArray token = cookieToken(connection->headers.value("cookie"), PairingCookieName);
        if (id.isEmpty()) {
            if (updated.size() >= MaxPairings) { error(connection, 409, "pairing-limit", "Remove an existing browser pairing before adding another."); return; }
            do { id = tokenKey(randomToken()).left(32); } while (updated.contains(id));
            token = randomToken();
            updated.insert(id, Pairing{id, "Browser", tokenKey(token), current, current, current + PairingLifetimeSeconds * 1000});
        }
        auto& entry = updated[id];
        if (body.contains("deviceName")) entry.name = body.value("deviceName").toString().trimmed();
        // Entering a code (re)starts the seven days; using the browser does not extend them.
        entry.createdAt = entry.lastSeenAt = qMax(current, entry.lastSeenAt);
        entry.expiresAt = entry.createdAt + PairingLifetimeSeconds * 1000;
        if (!savePairings(updated)) { error(connection, 503, "storage-unavailable", "The browser pairing could not be saved."); return; }
        m_Pairings = updated;
        createSession(connection, id, {cookie(PairingCookieName, token, (entry.expiresAt - current) / 1000)});
        emit changed(); return;
    }
    if (connection->path == "/api/resume" && connection->method == "POST") {
        const auto id = pairingFor(connection);
        if (id.isEmpty()) {
            // Cookies are shared by tabs. A delayed failed resume must not
            // delete a credential that another tab has just enrolled. Invalid
            // credentials cannot authorize; login replaces them and forget
            // explicitly removes them after an authenticated request.
            error(connection, 401, "unpaired", "Pair this browser with the computer's access code.");
            return;
        }
        if (!sessionAvailable(connection)) return;
        auto updated = m_Pairings;
        auto& entry = updated[id];
        const auto current = QDateTime::currentMSecsSinceEpoch();
        entry.lastSeenAt = qMin(entry.expiresAt, qMax(current, entry.lastSeenAt));
        if (!savePairings(updated)) { error(connection, 503, "storage-unavailable", "The browser pairing could not be refreshed."); return; }
        m_Pairings = updated;
        createSession(connection, id, {cookie(PairingCookieName,
            cookieToken(connection->headers.value("cookie"), PairingCookieName), qMax<qint64>(1, (entry.expiresAt - current) / 1000))}, true);
        emit changed(); return;
    }
    const auto key = authenticated(connection);
    if (key.isEmpty()) { error(connection, 401, "unauthorized", "Enter the computer's access code to start a browser session."); return; }
    m_Sessions[key].lastSeen = now();
    if (connection->path == "/api/forget" && connection->method == "POST") {
        const auto id = m_Sessions.value(key).pairingId;
        if (!id.isEmpty() && !revokeBrowser(id)) {
            error(connection, 503, "storage-unavailable", "The browser pairing could not be removed."); return;
        }
        release(key); m_Sessions.remove(key);
        updateCleanupTimer();
        respond(connection, 200, "{\"ok\":true}", "application/json",
            {cookie(CookieName, {}, 0), cookie(PairingCookieName, {}, 0)}); return;
    }
    if (connection->path == "/api/logout" && connection->method == "POST") {
        release(key); m_Sessions.remove(key);
        updateCleanupTimer();
        respond(connection, 200, "{\"ok\":true}", "application/json", {cookie(CookieName, {}, 0)}); return;
    }
    if (connection->path == "/api/status" && connection->method == "GET") {
        auto state = m_Hooks.state ? m_Hooks.state() : QJsonObject();
        // Explicit allowlist prevents a host adapter from accidentally exposing
        // internal credentials or configuration through this public response.
        QJsonObject result{{"ok", true}, {"authenticated", true}};
        for (const auto& field : {"sharing", "busy", "hostName", "mediaAvailable", "capabilities"})
            if (state.contains(field)) result[field] = state[field];
        respond(connection, 200, QJsonDocument(result).toJson(QJsonDocument::Compact)); return;
    }
    const QByteArray prefix("/api/session/");
    if (!connection->path.startsWith(prefix)) { error(connection, 404, "not-found", "API not found."); return; }
    const auto action = QString::fromLatin1(connection->path.mid(prefix.size()));
    if (!QStringList{"start", "answer", "status", "heartbeat", "input", "resize", "quality", "clipboard", "stop"}.contains(action) ||
        (connection->method != "POST" && action != "status" && action != "clipboard")) {
        error(connection, 404, "not-found", "Session API not found."); return;
    }
    if (body.contains("id") || body.contains("clientId") || body.contains("action")) {
        error(connection, 400, "invalid-request", "Session identity is assigned by the host."); return;
    }
    const auto state = m_Hooks.state ? m_Hooks.state() : QJsonObject();
    if (action != "stop" && !state.value("sharing").toBool()) {
        release(key); error(connection, 409, "sharing-disabled", "Desktop sharing is disabled on this computer."); return;
    }
    const QString routedAction = action == "clipboard"
        ? (connection->method == "GET" ? QStringLiteral("clipboard-read") : QStringLiteral("clipboard-write"))
        : action;
    forward(connection, key, routedAction, body);
}

void BrowserGateway::error(Connection* connection, int status, const QString& code, const QString& message, const QList<QByteArray>& cookies) {
    respond(connection, status, QJsonDocument(QJsonObject{{"ok", false}, {"code", code}, {"message", message}}).toJson(QJsonDocument::Compact), "application/json", cookies);
}

void BrowserGateway::respond(Connection* connection, int status, const QByteArray& body,
                             const QByteArray& contentType, const QList<QByteArray>& cookies, bool gzipped) {
    if (connection->replied) return;
    connection->replied = true;
    QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " Response\r\nConnection: close\r\n";
    response += "Content-Type: " + contentType + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    if (gzipped) response += "Content-Encoding: gzip\r\nVary: Accept-Encoding\r\n";
    response += "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n";
    response += "X-Frame-Options: DENY\r\nPermissions-Policy: camera=(), microphone=(), geolocation=()\r\n";
    response += "Content-Security-Policy: default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; "
                "img-src 'self' data:; media-src 'self' blob:; object-src 'none'; base-uri 'none'; frame-ancestors 'none'; form-action 'self'\r\n";
    for (const auto& value : cookies) response += "Set-Cookie: " + value + "\r\n";
    if (status == 429) response += "Retry-After: 15\r\n";
    connection->socket->write(response + "\r\n" + body);
    connection->socket->disconnectFromHost();
}
