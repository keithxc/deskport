#include "browsergateway-internal.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509v3.h>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace BrowserGatewayDetail {
namespace {
const char Base32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

quint32 crc32(const QByteArray& input) {
    quint32 crc = 0xffffffffu;
    for (const char byte : input) {
        crc ^= quint8(byte);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
} // namespace

QByteArray cookie(const QByteArray& name, const QByteArray& token, qint64 age) {
    auto value = name + '=' + token + "; Secure; HttpOnly; SameSite=Strict; Path=/";
    if (age >= 0) value += "; Max-Age=" + QByteArray::number(age);
    return value;
}
bool validDeviceName(const QString& name) {
    if (name.isEmpty() || name.size() > 64 || name != name.trimmed()) return false;
    return std::none_of(name.begin(), name.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
}
qint64 now() {
    // Wall-clock corrections must not extend credentials or replenish retries.
    static QElapsedTimer clock;
    if (!clock.isValid()) clock.start();
    return clock.elapsed() + 1;
}
QByteArray randomToken() {
    quint32 words[8];
    QRandomGenerator::system()->generate(words, words + 8);
    return QByteArray(reinterpret_cast<const char*>(words), sizeof(words))
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}
QString base32(const QByteArray& data) {
    QString out; quint32 buffer = 0; int bits = 0;
    for (const char byte : data) {
        buffer = (buffer << 8) | quint8(byte); bits += 8;
        while (bits >= 5) { out += QLatin1Char(Base32[(buffer >> (bits - 5)) & 31]); bits -= 5; }
    }
    if (bits > 0) out += QLatin1Char(Base32[(buffer << (5 - bits)) & 31]);
    return out;
}
QByteArray fromBase32(const QString& text) {
    QByteArray out; quint32 buffer = 0; int bits = 0;
    for (const QChar c : text) {
        const char* found = std::strchr(Base32, c.toLatin1());
        if (!c.toLatin1() || !found) return {};
        buffer = (buffer << 5) | quint32(found - Base32); bits += 5;
        if (bits >= 8) { out += char((buffer >> (bits - 8)) & 0xff); bits -= 8; }
    }
    return out;
}
QByteArray newSecret() {
    QByteArray secret(20, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(secret.data()),
                                         reinterpret_cast<quint32*>(secret.data()) + 5);
    return secret;
}
QString tokenKey(const QByteArray& token) {
    return QString::fromLatin1(QCryptographicHash::hash(token, QCryptographicHash::Sha256).toHex());
}
QByteArray cookieToken(const QByteArray& cookies, const QByteArray& name) {
    QByteArray token;
    bool present = false;
    for (const auto& value : cookies.split(';')) {
        const auto entry = value.trimmed();
        if (entry.startsWith(name + '=')) {
            if (present) return {};
            present = true;
            token = entry.mid(name.size() + 1);
        }
    }
    return QRegularExpression("^[A-Za-z0-9_-]{43}$").match(QString::fromLatin1(token)).hasMatch() ? token : QByteArray();
}
QString cookieKey(const QByteArray& cookies, const QByteArray& name) {
    const auto token = cookieToken(cookies, name);
    return token.isEmpty() ? QString() : tokenKey(token);
}
bool equal(const QByteArray& a, const QByteArray& b) {
    return a.size() == b.size() && !a.isEmpty() && CRYPTO_memcmp(a.constData(), b.constData(), size_t(a.size())) == 0;
}
QByteArray readBounded(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && file.size() <= 1024 * 1024 ? file.readAll() : QByteArray();
}
QByteArray gzipCompress(const QByteArray& input) {
    // Wrap qCompress()'s raw DEFLATE stream (bytes [6 .. size-4)) in an RFC 1952 gzip envelope.
    const auto wrapped = qCompress(input, 6);
    if (wrapped.size() < 10 || (quint8(wrapped[4]) & 0x0fu) != 8u || (quint8(wrapped[5]) & 0x20u) != 0u) return {};
    QByteArray out;
    out.reserve(wrapped.size() + 8);
    static constexpr char Header[10] = {'\x1f', '\x8b', '\x08', '\x00', '\x00', '\x00', '\x00', '\x00', '\x00', '\xff'};
    out.append(Header, sizeof(Header));
    out.append(wrapped.constData() + 6, wrapped.size() - 10);
    const quint32 checksum = crc32(input);
    const quint32 size = quint32(input.size());
    for (int shift = 0; shift < 32; shift += 8) out.append(char((checksum >> shift) & 0xffu));
    for (int shift = 0; shift < 32; shift += 8) out.append(char((size >> shift) & 0xffu));
    return out;
}
bool acceptsGzip(const QByteArray& header) {
    for (const auto& raw : header.toLower().split(',')) {
        const auto parts = raw.split(';');
        if (parts.first().trimmed() != "gzip") continue;
        bool rejected = false;
        for (int i = 1; i < parts.size(); ++i) {
            const auto param = parts[i].trimmed();
            if (param.startsWith("q=")) {
                bool ok = false;
                const double q = param.mid(2).trimmed().toDouble(&ok);
                if (ok && q <= 0.0) rejected = true;
            }
        }
        if (!rejected) return true;
    }
    return false;
}
bool privateWrite(const QString& path, const QByteArray& bytes) {
    if (QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
        file.write(bytes) == bytes.size() && file.commit();
}
bool createCertificate(const QString& certPath, const QString& keyPath, const QStringList& hosts) {
    EVP_PKEY_CTX* context = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
    EVP_PKEY* key = nullptr;
    X509* certificate = X509_new();
    bool ok = context && certificate && EVP_PKEY_keygen_init(context) > 0 &&
        EVP_PKEY_CTX_set_rsa_keygen_bits(context, 2048) > 0 && EVP_PKEY_keygen(context, &key) > 0;
    if (context) EVP_PKEY_CTX_free(context);
    if (ok) {
        unsigned char serial[16] = {};
        ok = RAND_bytes(serial, sizeof(serial)) == 1;
        serial[0] &= 0x7f;
        BIGNUM* number = BN_bin2bn(serial, sizeof(serial), nullptr);
        ASN1_INTEGER* integer = number ? BN_to_ASN1_INTEGER(number, nullptr) : nullptr;
        ok = ok && integer && X509_set_serialNumber(certificate, integer) == 1;
        BN_free(number); ASN1_INTEGER_free(integer);
        ok = ok && X509_set_version(certificate, 2) == 1 && X509_set_pubkey(certificate, key) == 1 &&
            X509_gmtime_adj(X509_getm_notBefore(certificate), -300) &&
            X509_gmtime_adj(X509_getm_notAfter(certificate), 397L * 24 * 60 * 60);
        X509_NAME* subject = X509_NAME_new();
        const unsigned char commonName[] = "DeskPort Browser";
        ok = ok && subject &&
            X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC, commonName, -1, -1, 0) == 1 &&
            X509_set_subject_name(certificate, subject) == 1 &&
            X509_set_issuer_name(certificate, subject) == 1;
        X509_NAME_free(subject);
        QStringList names;
        for (const auto& host : hosts) {
            const QHostAddress address(host);
            names.append((address.isNull() ? QStringLiteral("DNS:") : QStringLiteral("IP:")) + host);
        }
        const auto san = names.join(',').toLatin1();
        X509V3_CTX extensionContext;
        X509V3_set_ctx(&extensionContext, certificate, certificate, nullptr, nullptr, 0);
        const QList<QPair<int, QByteArray>> extensions{
            {NID_subject_alt_name, san}, {NID_basic_constraints, "critical,CA:FALSE"},
            {NID_key_usage, "critical,digitalSignature,keyEncipherment"}, {NID_ext_key_usage, "serverAuth"}};
        for (const auto& value : extensions) {
            X509_EXTENSION* extension = X509V3_EXT_conf_nid(nullptr, &extensionContext, value.first,
                const_cast<char*>(value.second.constData()));
            ok = ok && extension && X509_add_ext(certificate, extension, -1) == 1;
            X509_EXTENSION_free(extension);
        }
        ok = ok && X509_sign(certificate, key, EVP_sha256()) > 0;
    }
    BIO* certBuffer = BIO_new(BIO_s_mem());
    BIO* keyBuffer = BIO_new(BIO_s_mem());
    ok = ok && certBuffer && keyBuffer && PEM_write_bio_X509(certBuffer, certificate) == 1 &&
        PEM_write_bio_PrivateKey(keyBuffer, key, nullptr, nullptr, 0, nullptr, nullptr) == 1;
    if (ok) {
        char *certData = nullptr, *keyData = nullptr;
        const long certSize = BIO_get_mem_data(certBuffer, &certData);
        const long keySize = BIO_get_mem_data(keyBuffer, &keyData);
        ok = privateWrite(keyPath, QByteArray(keyData, int(keySize))) && privateWrite(certPath, QByteArray(certData, int(certSize)));
    }
    BIO_free(certBuffer); BIO_free(keyBuffer); X509_free(certificate); EVP_PKEY_free(key);
    return ok;
}
bool matchingKey(const QByteArray& certBytes, const QByteArray& keyBytes) {
    BIO* certBuffer = BIO_new_mem_buf(certBytes.constData(), certBytes.size());
    BIO* keyBuffer = BIO_new_mem_buf(keyBytes.constData(), keyBytes.size());
    X509* certificate = certBuffer ? PEM_read_bio_X509(certBuffer, nullptr, nullptr, nullptr) : nullptr;
    EVP_PKEY* key = keyBuffer ? PEM_read_bio_PrivateKey(keyBuffer, nullptr, nullptr, nullptr) : nullptr;
    const bool ok = certificate && key && X509_check_private_key(certificate, key) == 1;
    X509_free(certificate); EVP_PKEY_free(key); BIO_free(certBuffer); BIO_free(keyBuffer);
    return ok;
}
} // namespace BrowserGatewayDetail

using namespace BrowserGatewayDetail;

bool BrowserGateway::saveSecret(const QByteArray& secret) {
    const QString path = m_Directory + "/browser.ini";
    if (QFileInfo(path).isSymLink()) return false;
    if (!QFileInfo::exists(path) && !privateWrite(path, {})) return false;
    if (!QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner)) return false;
    QSettings settings(path, QSettings::IniFormat);
    settings.remove("access/code"); // The fixed code is retired by the time-based code.
    settings.setValue("access/secret", base32(secret));
    settings.sync();
    return settings.status() == QSettings::NoError && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
}
bool BrowserGateway::savePairings(const QHash<QString, Pairing>& pairings) {
    const QFileInfo directory(m_Directory), file(m_Directory + "/pairings.json");
    bool permitted = directory.isDir() && !directory.isSymLink() && !file.isSymLink() &&
        (!file.exists() || file.isFile()) && pairings.size() <= MaxPairings;
#ifdef Q_OS_UNIX
    permitted = permitted && directory.ownerId() == ::getuid() &&
        (!file.exists() || file.ownerId() == ::getuid());
#endif
    QJsonArray entries;
    auto ids = pairings.keys(); std::sort(ids.begin(), ids.end());
    for (const auto& id : ids) {
        const auto& entry = pairings[id];
        entries.append(QJsonObject{{"id", entry.id}, {"name", entry.name}, {"hash", entry.hash},
            {"createdAt", entry.createdAt}, {"lastSeenAt", entry.lastSeenAt}, {"expiresAt", entry.expiresAt}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{"version", PairingFileVersion}, {"devices", entries}}).toJson(QJsonDocument::Compact);
    if (!permitted || bytes.size() > MaxPairingFile || !privateWrite(file.filePath(), bytes)) {
        m_Error = tr("Cannot save browser pairings. The requested change was not applied.");
        emit changed(); return false;
    }
    m_Error.clear();
    return true;
}
bool BrowserGateway::loadPairings() {
    m_Pairings.clear();
    const QFileInfo info(m_Directory + "/pairings.json");
    if (!info.exists() && !info.isSymLink()) return savePairings({});
    const auto invalid = [this] {
        m_Error = tr("Browser pairing settings are invalid or inaccessible; restore them before enabling browser access.");
        return false;
    };
    if (info.isSymLink() || !info.isFile() || info.size() > MaxPairingFile) return invalid();
#ifdef Q_OS_UNIX
    if (info.ownerId() != ::getuid()) return invalid();
#endif
    if (!QFile::setPermissions(info.filePath(), QFile::ReadOwner | QFile::WriteOwner)) return invalid();
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly)) return invalid();
    const auto bytes = file.read(MaxPairingFile + 1);
    if (bytes.size() > MaxPairingFile || !file.atEnd()) return invalid();
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    const auto object = document.object();
    // Upgrading from fixed-code pairings forgets every remembered browser once.
    if (error.error == QJsonParseError::NoError && document.isObject() && object.value("version") == QJsonValue(1))
        return savePairings({});
    if (error.error != QJsonParseError::NoError || !document.isObject() || object.size() != 2 ||
        object.value("version") != QJsonValue(PairingFileVersion) || !object.value("devices").isArray() ||
        object.value("devices").toArray().size() > MaxPairings) return invalid();
    QHash<QString, Pairing> loaded;
    QSet<QString> hashes;
    const auto timestamp = [](const QJsonValue& value) -> qint64 {
        const double number = value.toDouble(-1);
        return value.isDouble() && number > 0 && number <= 9007199254740991.0 && std::floor(number) == number
            ? qint64(number) : -1;
    };
    for (const auto& value : object.value("devices").toArray()) {
        const auto row = value.toObject();
        Pairing entry{row.value("id").toString(), row.value("name").toString(), row.value("hash").toString(),
            timestamp(row.value("createdAt")), timestamp(row.value("lastSeenAt")), timestamp(row.value("expiresAt"))};
        if (!value.isObject() || row.size() != 6 ||
            !QRegularExpression("^[a-f0-9]{32}$").match(entry.id).hasMatch() ||
            !QRegularExpression("^[a-f0-9]{64}$").match(entry.hash).hasMatch() ||
            !validDeviceName(entry.name) || entry.createdAt <= 0 || entry.lastSeenAt < entry.createdAt ||
            entry.lastSeenAt > entry.expiresAt || entry.expiresAt - entry.createdAt != PairingLifetimeSeconds * 1000 ||
            loaded.contains(entry.id) || hashes.contains(entry.hash)) return invalid();
        loaded.insert(entry.id, entry); hashes.insert(entry.hash);
    }
    m_Pairings = loaded;
    return true;
}
QJsonArray BrowserGateway::pairedBrowsers() const {
    QJsonArray entries;
    auto ids = m_Pairings.keys(); std::sort(ids.begin(), ids.end());
    const auto current = QDateTime::currentMSecsSinceEpoch();
    for (const auto& id : ids) {
        const auto& entry = m_Pairings[id];
        if (entry.expiresAt <= current) continue;
        entries.append(QJsonObject{{"id", entry.id}, {"name", entry.name},
            {"createdAt", entry.createdAt}, {"lastSeenAt", entry.lastSeenAt}});
    }
    return entries;
}
void BrowserGateway::releasePairing(const QString& id) {
    const auto keys = m_Sessions.keys();
    for (const auto& key : keys) if (m_Sessions.value(key).pairingId == id) {
        release(key); m_Sessions.remove(key);
    }
    updateCleanupTimer();
}
bool BrowserGateway::revokeBrowser(const QString& id) {
    if (!m_Pairings.contains(id)) {
        m_Error = tr("This browser pairing no longer exists."); emit changed(); return false;
    }
    auto updated = m_Pairings; updated.remove(id);
    // Durable revocation precedes disconnect. A failed write must not claim
    // success, then silently restore this credential on the next restart.
    if (!savePairings(updated)) return false;
    m_Pairings = updated;
    releasePairing(id);
    emit changed(); return true;
}
QString BrowserGateway::pairingFor(Connection* connection) const {
    const auto hash = cookieKey(connection->headers.value("cookie"), PairingCookieName);
    if (hash.isEmpty()) return {};
    const auto current = QDateTime::currentMSecsSinceEpoch();
    for (const auto& entry : m_Pairings)
        if (entry.expiresAt > current && equal(entry.hash.toLatin1(), hash.toLatin1())) return entry.id;
    return {};
}
bool BrowserGateway::loadCredentials(const QList<QHostAddress>& addresses) {
    Q_UNUSED(addresses);
    const QFileInfo directory(m_Directory);
    if (directory.isSymLink() || !QDir().mkpath(m_Directory) ||
        !QFile::setPermissions(m_Directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        m_Error = tr("Cannot create a private browser settings directory."); return false;
    }
#ifdef Q_OS_UNIX
    if (QFileInfo(m_Directory).ownerId() != ::getuid()) { m_Error = tr("Browser settings must belong to the current user."); return false; }
#endif
    const QString settingsPath = m_Directory + "/browser.ini";
    if (QFileInfo(settingsPath).isSymLink()) { m_Error = tr("Browser settings cannot be a symbolic link."); return false; }
    QSettings settings(settingsPath, QSettings::IniFormat);
    const auto stored = settings.value("access/secret").toString();
    if (settings.status() != QSettings::NoError || (!stored.isEmpty() &&
        (!QRegularExpression("^[A-Z2-7]{32}$").match(stored).hasMatch() || fromBase32(stored).size() != 20))) {
        m_Error = tr("Browser access settings are invalid; restore or explicitly reset them."); return false;
    }
    m_Secret = stored.isEmpty() ? newSecret() : fromBase32(stored);
    if (!saveSecret(m_Secret)) { m_Error = tr("Cannot save the browser access code."); return false; }
    return loadCertificate();
}
bool BrowserGateway::loadCertificate() {
    const bool custom = !m_Options.certificatePath.isEmpty() || !m_Options.privateKeyPath.isEmpty();
    if (custom && (m_Options.certificatePath.isEmpty() || m_Options.privateKeyPath.isEmpty())) {
        m_Error = tr("A custom HTTPS certificate requires both certificate and private key paths."); return false;
    }
    const QString certPath = custom ? m_Options.certificatePath : m_Directory + "/https-cert.pem";
    const QString keyPath = custom ? m_Options.privateKeyPath : m_Directory + "/https-key.pem";
    if (!custom && (QFileInfo(certPath).isSymLink() || QFileInfo(keyPath).isSymLink())) {
        m_Error = tr("Generated HTTPS credentials cannot be symbolic links."); return false;
    }
    if (!custom && !QFileInfo::exists(certPath) && !QFileInfo::exists(keyPath) &&
        !createCertificate(certPath, keyPath, m_Hosts)) {
        m_Error = tr("Cannot generate the browser HTTPS certificate."); return false;
    }
    if (!custom && QFileInfo::exists(certPath) && QFileInfo::exists(keyPath)) {
        // A generated identity must name every address it serves, including a
        // Tailscale address that appeared later. Keep earlier names so a
        // returning DHCP or tailnet address does not force another trust step.
        const auto existing = QSslCertificate::fromData(readBounded(certPath));
        if (!existing.isEmpty() && matchingKey(readBounded(certPath), readBounded(keyPath))) {
            QStringList covered;
            const auto names = existing.first().subjectAlternativeNames();
            for (auto it = names.cbegin(); it != names.cend(); ++it) covered.append(it.value().toLower());
            QStringList missing;
            for (const auto& host : m_Hosts) if (!covered.contains(host)) missing.append(host);
            if (!missing.isEmpty()) {
                QStringList hosts = m_Hosts;
                for (const auto& name : covered) if (!hosts.contains(name) && hosts.size() < MaxCertificateNames) hosts.append(name);
                if (!createCertificate(certPath, keyPath, hosts)) {
                    m_Error = tr("Cannot extend the browser HTTPS certificate to a new address."); return false;
                }
            }
        }
    }
    const auto certificate = readBounded(certPath), key = readBounded(keyPath);
    m_Certificates = QSslCertificate::fromData(certificate);
    m_PrivateKey = QSslKey(key, QSsl::Rsa);
    if (m_PrivateKey.isNull()) m_PrivateKey = QSslKey(key, QSsl::Ec);
    const auto current = QDateTime::currentDateTimeUtc();
    if (m_Certificates.isEmpty() || m_PrivateKey.isNull() || !matchingKey(certificate, key) ||
        m_Certificates.first().effectiveDate() > current || m_Certificates.first().expiryDate() <= current) {
        m_Error = tr("Browser HTTPS credentials are missing, expired, or do not match."); return false;
    }
    if (!custom && (!QFile::setPermissions(certPath, QFile::ReadOwner | QFile::WriteOwner) ||
                    !QFile::setPermissions(keyPath, QFile::ReadOwner | QFile::WriteOwner))) {
        m_Error = tr("Cannot protect browser HTTPS credentials."); return false;
    }
    return true;
}
bool BrowserGateway::resetAccessCode() {
    // A new secret also disconnects authenticator apps that held the old one.
    const auto secret = newSecret();
    if (!saveSecret(secret)) { m_Error = tr("Cannot save a new browser access code."); emit changed(); return false; }
    m_Secret = secret; m_LastStep = -1;
    const auto keys = m_Sessions.keys();
    for (const auto& key : keys) release(key);
    m_Sessions.clear(); updateCleanupTimer(); emit changed(); return true;
}
qint64 BrowserGateway::wallSeconds() const {
    return m_Options.clock ? m_Options.clock() : QDateTime::currentSecsSinceEpoch();
}
QString BrowserGateway::totp(const QByteArray& secret, qint64 step) {
    QByteArray counter(8, 0);
    for (int i = 7; i >= 0; --i) { counter[i] = char(step & 0xff); step >>= 8; }
    const auto digest = QMessageAuthenticationCode::hash(counter, secret, QCryptographicHash::Sha1);
    const int offset = digest.at(19) & 0x0f;
    const quint32 value = (quint32(quint8(digest.at(offset)) & 0x7f) << 24) | (quint32(quint8(digest.at(offset + 1))) << 16) |
        (quint32(quint8(digest.at(offset + 2))) << 8) | quint32(quint8(digest.at(offset + 3)));
    return QStringLiteral("%1").arg(value % 1000000, 6, 10, QLatin1Char('0'));
}
QString BrowserGateway::accessCode() const {
    return m_Secret.isEmpty() ? QString() : totp(m_Secret, wallSeconds() / CodeStepSeconds);
}
qint64 BrowserGateway::accessCodeExpiresAt() const {
    return (wallSeconds() / CodeStepSeconds + 1) * CodeStepSeconds * 1000LL;
}
QString BrowserGateway::authenticatorUri(const QString& account) const {
    if (m_Secret.isEmpty()) return {};
    const auto label = QString::fromLatin1(QUrl::toPercentEncoding("DeskPort:" + (account.isEmpty() ? QStringLiteral("computer") : account), ":"));
    return "otpauth://totp/" + label + "?secret=" + base32(m_Secret) +
        "&issuer=DeskPort&algorithm=SHA1&digits=6&period=" + QString::number(CodeStepSeconds);
}
qint64 BrowserGateway::codeLockedUntil() const {
    const auto left = m_LockedUntil - now();
    return left > 0 ? QDateTime::currentMSecsSinceEpoch() + left : 0;
}
void BrowserGateway::scheduleCodeTick() {
    // Refresh local displays when the code changes; never part of any response.
    const qint64 current = m_Options.clock ? wallSeconds() * 1000LL : QDateTime::currentMSecsSinceEpoch();
    const qint64 wait = accessCodeExpiresAt() - current + 50;
    m_CodeTick.start(int(std::clamp<qint64>(wait, 200, CodeStepSeconds * 1000LL + 50)));
}
// One step either side covers clock drift between this computer and an
// authenticator app. Each step is accepted once, and repeated wrong codes pause
// code sign-in so six digits cannot be guessed at the per-address rate.
bool BrowserGateway::acceptCode(const QByteArray& input) {
    QByteArray code; for (const char c : input) if (c != ' ' && c != '-') code += c;
    const qint64 step = wallSeconds() / CodeStepSeconds;
    if (QRegularExpression("^[0-9]{6}$").match(QString::fromLatin1(code)).hasMatch() && !m_Secret.isEmpty()) {
        for (qint64 candidate = step - 1; candidate <= step + 1; ++candidate) {
            if (candidate > m_LastStep && equal(code, totp(m_Secret, candidate).toLatin1())) {
                m_LastStep = candidate; m_CodeFailures.clear(); updateCleanupTimer(); return true;
            }
        }
    }
    const qint64 current = now();
    m_CodeFailures.append(current);
    while (!m_CodeFailures.isEmpty() && current - m_CodeFailures.first() > CodeFailureWindowMs) m_CodeFailures.removeFirst();
    if (m_CodeFailures.size() >= qMax(1, m_Options.codeFailureLimit)) {
        m_LockedUntil = current + CodeLockMs; m_CodeFailures.clear(); emit changed();
    }
    updateCleanupTimer();
    return false;
}
bool BrowserGateway::loginAllowed(const QString& address) {
    const qint64 current = now();
    const auto take = [current](Rate& rate, double maximum, double refill) {
        if (rate.updated) rate.credits = qMin(maximum, rate.credits + qMax(qint64(0), current - rate.updated) * refill / 1000.0);
        rate.updated = current;
        if (rate.credits < 1.0) return false;
        rate.credits -= 1.0; return true;
    };
    if (!m_Rates.contains(address) && m_Rates.size() >= 128) return false;
    const bool local = take(m_Rates[address], 5, 1.0 / 12.0);
    const bool global = take(m_GlobalRate, 12, 1.0 / 5.0);
    updateCleanupTimer();
    return local && global;
}
