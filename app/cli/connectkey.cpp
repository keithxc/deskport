#include "connectkey.h"
#include "backend/pairinginvite.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUuid>

namespace DeskPortCli {
namespace {

bool fail(QString* error, const QString& message) {
    if (error) *error = message;
    return false;
}

bool hasControlOrSpace(const QString& text) {
    for (const QChar ch : text) {
        if (ch.unicode() <= 0x20 || ch.unicode() == 0x7f) return true;
    }
    return false;
}

bool isValidCanonicalUuid(const QString& value) {
    static const QRegularExpression re(QStringLiteral(
        "^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"));
    if (!re.match(value).hasMatch()) return false;
    const QUuid uuid(value);
    return !uuid.isNull();
}

bool isValidFingerprint(const QString& value) {
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(value).hasMatch();
}

bool isValidToken(const QString& value) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{43}$"));
    if (!re.match(value).hasMatch()) return false;
    const QByteArray raw = value.toLatin1();
    const QByteArray decoded = QByteArray::fromBase64(raw, QByteArray::Base64UrlEncoding);
    if (decoded.size() != 32) return false;
    return decoded.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals) == raw;
}

bool parsePositiveDecimalNoLeadingZero(const QString& text, qint64* out) {
    static const QRegularExpression re(QStringLiteral("^[1-9][0-9]{0,17}$"));
    if (!re.match(text).hasMatch()) return false;
    bool ok = false;
    const qint64 value = text.toLongLong(&ok);
    if (!ok || value <= 0) return false;
    if (out) *out = value;
    return true;
}

bool validateExplicitEntry(const QString& rawEntry, QString* canonicalOut, QString* hostOut, quint16* portOut) {
    if (rawEntry.isEmpty() || rawEntry.size() > 320 || hasControlOrSpace(rawEntry)) return false;
    static const QRegularExpression re(QStringLiteral(
        "^(?:\\[([^\\]]+)\\]|([^:\\s/?#@%]+)):([1-9][0-9]{0,4})$"));
    const auto match = re.match(rawEntry);
    if (!match.hasMatch()) return false;
    bool portOk = false;
    const int port = match.captured(3).toInt(&portOk);
    if (!portOk || port < 1 || port > 65535) return false;

    const QString canonical = PairingInvite::entry(rawEntry, 0);
    if (canonical.isEmpty()) return false;
    QString bareHost;
    quint16 parsedPort = 0;
    if (!splitHostPortEntry(canonical, &bareHost, &parsedPort) || parsedPort != quint16(port)) return false;
    if (canonicalOut) *canonicalOut = canonical;
    if (hostOut) *hostOut = bareHost;
    if (portOut) *portOut = parsedPort;
    return true;
}

bool decodePercentStrict(const QByteArray& encoded, QString* out) {
    QByteArray decoded;
    decoded.reserve(encoded.size());
    for (int i = 0; i < encoded.size(); ++i) {
        const char c = encoded.at(i);
        if (c == '%') {
            if (i + 2 >= encoded.size()) return false;
            auto hexVal = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            const int hi = hexVal(encoded.at(i + 1));
            const int lo = hexVal(encoded.at(i + 2));
            if (hi < 0 || lo < 0) return false;
            decoded.append(char((hi << 4) | lo));
            i += 2;
        } else {
            decoded.append(c);
        }
    }
    const QString text = QString::fromUtf8(decoded);
    if (text.toUtf8() != decoded) return false;
    if (out) *out = text;
    return true;
}

bool finalizeFields(const QString& versionStr, const QString& entryStr, const QString& idStr,
                    const QString& fpStr, const QString& tokenStr, qint64 exp,
                    bool checkExpiry, qint64 nowSeconds, ConnectKey* out, QString* error) {
    if (versionStr != QStringLiteral("1"))
        return fail(error, QStringLiteral("Unsupported connect key version."));
    QString canonicalEntry, bareHost;
    quint16 port = 0;
    if (!validateExplicitEntry(entryStr, &canonicalEntry, &bareHost, &port))
        return fail(error, QStringLiteral("Connect key contains an invalid host or port."));
    if (!isValidCanonicalUuid(idStr))
        return fail(error, QStringLiteral("Connect key contains an invalid host ID."));
    if (!isValidFingerprint(fpStr))
        return fail(error, QStringLiteral("Connect key contains an invalid certificate fingerprint."));
    if (!isValidToken(tokenStr))
        return fail(error, QStringLiteral("Connect key contains an invalid invitation token."));
    if (exp <= 0)
        return fail(error, QStringLiteral("Connect key contains an invalid expiry timestamp."));
    if (checkExpiry) {
        const qint64 now = nowSeconds >= 0 ? nowSeconds : QDateTime::currentSecsSinceEpoch();
        if (exp <= now)
            return fail(error, QStringLiteral("Connect key has expired. Run `deskport key` on the host for a fresh key."));
        if (exp > now + kConnectKeyMaxLifetimeSeconds + kConnectKeyClockSkewSeconds)
            return fail(error, QStringLiteral("Connect key expiry is too far in the future. Check system clocks."));
    }
    out->version = 1;
    out->entry = canonicalEntry;
    out->host = bareHost;
    out->port = port;
    out->hostId = idStr;
    out->fingerprint = fpStr;
    out->token = tokenStr;
    out->expiresAt = exp;
    return true;
}

ConnectKey parseUri(const QString& trimmed, QString* error, bool checkExpiry, qint64 nowSeconds) {
    const QString prefix = QStringLiteral("deskport://bind?");
    if (!trimmed.startsWith(prefix) || trimmed.contains('#')) {
        fail(error, QStringLiteral("Invalid deskport://bind invitation URI."));
        return {};
    }
    const QByteArray query = trimmed.mid(prefix.size()).toUtf8();
    if (query.isEmpty() || query.contains('?')) {
        fail(error, QStringLiteral("Malformed invitation URI query."));
        return {};
    }
    const QList<QByteArray> pairs = query.split('&');
    if (pairs.size() != 6) {
        fail(error, QStringLiteral("Invitation URI must contain exactly six fields."));
        return {};
    }
    static const QSet<QString> allowed = {
        QStringLiteral("v"), QStringLiteral("entry"), QStringLiteral("id"),
        QStringLiteral("fp"), QStringLiteral("token"), QStringLiteral("exp")
    };
    QHash<QString, QString> fields;
    for (const QByteArray& pair : pairs) {
        const int eq = pair.indexOf('=');
        if (eq <= 0) {
            fail(error, QStringLiteral("Malformed query parameter in invitation URI."));
            return {};
        }
        const QString name = QString::fromUtf8(pair.left(eq));
        if (!allowed.contains(name) || fields.contains(name)) {
            fail(error, QStringLiteral("Unknown or duplicate field in invitation URI."));
            return {};
        }
        QString value;
        if (!decodePercentStrict(pair.mid(eq + 1), &value)) {
            fail(error, QStringLiteral("Malformed percent-encoding in invitation URI."));
            return {};
        }
        fields.insert(name, value);
    }
    qint64 exp = 0;
    if (!parsePositiveDecimalNoLeadingZero(fields.value(QStringLiteral("exp")), &exp)) {
        fail(error, QStringLiteral("Invalid expiry timestamp in invitation URI."));
        return {};
    }
    ConnectKey key;
    if (!finalizeFields(fields.value(QStringLiteral("v")), fields.value(QStringLiteral("entry")),
                        fields.value(QStringLiteral("id")), fields.value(QStringLiteral("fp")),
                        fields.value(QStringLiteral("token")), exp, checkExpiry, nowSeconds, &key, error)) {
        return {};
    }
    return key;
}

ConnectKey parseCompact(const QString& trimmed, QString* error, bool checkExpiry, qint64 nowSeconds) {
    const QByteArray encoded = trimmed.mid(int(strlen(kConnectKeyPrefix))).toLatin1();
    static const QRegularExpression b64Re(QStringLiteral("^[A-Za-z0-9_-]+$"));
    if (encoded.isEmpty() || !b64Re.match(QString::fromLatin1(encoded)).hasMatch()) {
        fail(error, QStringLiteral("Connect key has invalid base64url characters."));
        return {};
    }
    const QByteArray rawJson = QByteArray::fromBase64(encoded, QByteArray::Base64UrlEncoding);
    if (rawJson.isEmpty() ||
        rawJson.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals) != encoded) {
        fail(error, QStringLiteral("Connect key encoding is not canonical base64url."));
        return {};
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        fail(error, QStringLiteral("Connect key payload is malformed."));
        return {};
    }
    const QJsonObject obj = doc.object();
    if (obj.size() != 6 ||
        !obj.contains(QStringLiteral("v")) || !obj.contains(QStringLiteral("e")) ||
        !obj.contains(QStringLiteral("i")) || !obj.contains(QStringLiteral("f")) ||
        !obj.contains(QStringLiteral("t")) || !obj.contains(QStringLiteral("x"))) {
        fail(error, QStringLiteral("Connect key payload must contain exact required fields."));
        return {};
    }
    const QJsonValue vVal = obj.value(QStringLiteral("v"));
    const QJsonValue xVal = obj.value(QStringLiteral("x"));
    if (!vVal.isDouble() || vVal.toInt(-1) != 1 || double(vVal.toInt()) != vVal.toDouble()) {
        fail(error, QStringLiteral("Unsupported connect key version."));
        return {};
    }
    if (!xVal.isDouble() || xVal.toDouble() <= 0 || double(qint64(xVal.toDouble())) != xVal.toDouble()) {
        fail(error, QStringLiteral("Invalid expiry timestamp in connect key."));
        return {};
    }
    if (!obj.value(QStringLiteral("e")).isString() || !obj.value(QStringLiteral("i")).isString() ||
        !obj.value(QStringLiteral("f")).isString() || !obj.value(QStringLiteral("t")).isString()) {
        fail(error, QStringLiteral("Connect key field types are invalid."));
        return {};
    }
    ConnectKey key;
    if (!finalizeFields(QStringLiteral("1"), obj.value(QStringLiteral("e")).toString(),
                        obj.value(QStringLiteral("i")).toString(), obj.value(QStringLiteral("f")).toString(),
                        obj.value(QStringLiteral("t")).toString(), qint64(xVal.toDouble()),
                        checkExpiry, nowSeconds, &key, error)) {
        return {};
    }
    return key;
}

bool isOverlayTunnelAddress(const QHostAddress& ip, const QString& ifaceName,
                            bool pointToPoint, bool physical) {
    if (physical || ip.protocol() != QAbstractSocket::IPv4Protocol) return false;
    const quint32 v4 = ip.toIPv4Address();
    // Tailscale / Headscale RFC 6598 CGNAT space (100.64.0.0/10) on tunnel interfaces only.
    if ((v4 & 0xFFC00000u) != 0x64400000u) return false;
    const QString low = ifaceName.toLower();
    return pointToPoint || low.contains(QStringLiteral("tailscale")) ||
           low.startsWith(QStringLiteral("utun")) || low.startsWith(QStringLiteral("tun")) ||
           low.startsWith(QStringLiteral("wg")) || low.contains(QStringLiteral("wintun"));
}

bool isPrivateLanIpv4(const QHostAddress& address) {
    if (address.protocol() != QAbstractSocket::IPv4Protocol) return false;
    const quint32 ip = address.toIPv4Address();
    // 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16
    return ((ip & 0xFF000000u) == 0x0A000000u) ||
           ((ip & 0xFFF00000u) == 0xAC100000u) ||
           ((ip & 0xFFFF0000u) == 0xC0A80000u);
}

QString formatHostToken(const QHostAddress& address) {
    if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        QHostAddress clean = address;
        clean.setScopeId(QString());
        return QStringLiteral("[") + clean.toString() + QStringLiteral("]");
    }
    return address.toString();
}

} // namespace

bool splitHostPortEntry(const QString& entry, QString* hostOut, quint16* portOut) {
    if (entry.isEmpty()) return false;
    if (entry.startsWith('[')) {
        const int close = entry.indexOf(']');
        if (close <= 1 || close + 2 >= entry.size() || entry.at(close + 1) != ':') return false;
        bool ok = false;
        const int port = entry.mid(close + 2).toInt(&ok);
        if (!ok || port < 1 || port > 65535) return false;
        if (hostOut) *hostOut = entry.mid(1, close - 1);
        if (portOut) *portOut = quint16(port);
        return true;
    }
    const int colon = entry.lastIndexOf(':');
    if (colon <= 0 || colon + 1 >= entry.size()) return false;
    bool ok = false;
    const int port = entry.mid(colon + 1).toInt(&ok);
    if (!ok || port < 1 || port > 65535) return false;
    if (hostOut) *hostOut = entry.left(colon);
    if (portOut) *portOut = quint16(port);
    return true;
}

QString encodeConnectKey(const ConnectKey& key) {
    if (!key.valid()) return {};
    const QJsonObject payload{
        {QStringLiteral("e"), key.entry},
        {QStringLiteral("f"), key.fingerprint},
        {QStringLiteral("i"), key.hostId},
        {QStringLiteral("t"), key.token},
        {QStringLiteral("v"), key.version},
        {QStringLiteral("x"), double(key.expiresAt)}
    };
    const QByteArray compact = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(kConnectKeyPrefix) +
           QString::fromLatin1(compact.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString encodeConnectUri(const ConnectKey& key) {
    if (!key.valid()) return {};
    return QStringLiteral("deskport://bind?v=1&entry=%1&id=%2&fp=%3&token=%4&exp=%5")
        .arg(QString::fromLatin1(QUrl::toPercentEncoding(key.entry)),
             key.hostId, key.fingerprint, key.token, QString::number(key.expiresAt));
}

ConnectKey parseConnectKey(const QString& input, QString* error, bool checkExpiry, qint64 nowSeconds) {
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        fail(error, QStringLiteral("Connect key is empty."));
        return {};
    }
    if (trimmed.toUtf8().size() > kMaxConnectKeyBytes) {
        fail(error, QStringLiteral("Connect key exceeds the maximum allowed size."));
        return {};
    }
    if (hasControlOrSpace(trimmed)) {
        fail(error, QStringLiteral("Connect key must not contain whitespace or control characters."));
        return {};
    }
    if (trimmed.startsWith(QLatin1String(kConnectKeyPrefix))) {
        return parseCompact(trimmed, error, checkExpiry, nowSeconds);
    }
    if (trimmed.startsWith(QStringLiteral("deskport://bind?"))) {
        return parseUri(trimmed, error, checkExpiry, nowSeconds);
    }
    fail(error, QStringLiteral("Unrecognized connect key format. Expected a dpk1.* key or deskport://bind URI."));
    return {};
}

ConnectKey connectKeyFromInvitation(const QJsonObject& invitation, QString* error) {
    const QString uri = invitation.value(QStringLiteral("uri")).toString();
    return parseConnectKey(uri, error, false);
}

QString shortFingerprint(const QString& hex64) {
    const QString clean = hex64.trimmed().toLower();
    if (clean.size() < 16) return clean;
    return clean.mid(0, 4) + ' ' + clean.mid(4, 4) + ' ' + clean.mid(8, 4) + ' ' + clean.mid(12, 4);
}

QString parseSshConnectionServerAddress(const QString& sshConnection) {
    const QStringList parts = sshConnection.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (parts.size() < 4) return {};
    QString raw = parts.at(2);
    const int percent = raw.indexOf('%');
    if (percent > 0) raw = raw.left(percent);
    QHostAddress addr(raw);
    if (addr.isNull() || addr.isLoopback() || addr.isLinkLocal()) return {};
    if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
        bool converted = false;
        const quint32 ipv4 = addr.toIPv4Address(&converted);
        if (converted) {
            addr = QHostAddress(ipv4);
            if (addr.isLoopback() || addr.isLinkLocal()) return {};
        }
    }
    return formatHostToken(addr);
}

QString detectDefaultConnectAddress(const QString& sshConnectionEnv) {
    const QString sshEnv = sshConnectionEnv.isEmpty() ? qEnvironmentVariable("SSH_CONNECTION") : sshConnectionEnv;
    const QString fromSsh = parseSshConnectionServerAddress(sshEnv);
    if (!fromSsh.isEmpty()) return fromSsh;

    QString overlayCandidate;
    QString lanCandidate;
    const auto interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : interfaces) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning) ||
            (flags & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        const auto type = iface.type();
        const bool pointToPoint = (flags & QNetworkInterface::IsPointToPoint);
        const bool physical = type == QNetworkInterface::Ethernet || type == QNetworkInterface::Wifi ||
                              type == QNetworkInterface::Ieee80211 || type == QNetworkInterface::Ieee80216;
        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (ip.isNull() || ip.isLoopback() || ip.isLinkLocal()) continue;
            if (overlayCandidate.isEmpty() &&
                isOverlayTunnelAddress(ip, iface.name(), pointToPoint, physical)) {
                overlayCandidate = formatHostToken(ip);
            } else if (lanCandidate.isEmpty() && isPrivateLanIpv4(ip)) {
                lanCandidate = formatHostToken(ip);
            }
        }
    }
    return !overlayCandidate.isEmpty() ? overlayCandidate : lanCandidate;
}

bool looksLikeConnectKey(const QString& input) {
    const QString trimmed = input.trimmed();
    return trimmed.startsWith(QLatin1String(kConnectKeyPrefix)) ||
           trimmed.startsWith(QStringLiteral("deskport://bind?"));
}

} // namespace DeskPortCli
