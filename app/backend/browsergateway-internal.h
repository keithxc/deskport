#pragma once

#include "browsergateway.h"
#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QStringList>

class QSslSocket;

struct BrowserGateway::Connection : QObject {
    explicit Connection(QObject* parent) : QObject(parent) {}
    QSslSocket* socket = nullptr;
    QByteArray buffer, method, path, body;
    QHash<QByteArray, QByteArray> headers;
    int contentLength = -1;
    bool tlsStarted = false, dispatched = false, replied = false;
};

namespace BrowserGatewayDetail {

constexpr int MaxHeaders = 16384;
constexpr int MaxBody = 262144;
inline const QByteArray CookieName("__Host-deskport-session");
inline const QByteArray PairingCookieName("__Host-deskport-pairing");
constexpr qint64 PairingLifetimeSeconds = BrowserGateway::RememberSeconds;
// Pairings saved before the time-based code (version 1, one year) are dropped.
constexpr int PairingFileVersion = 2;
constexpr int CodeStepSeconds = 30;
constexpr qint64 CodeFailureWindowMs = 15 * 60 * 1000;
constexpr qint64 CodeLockMs = 15 * 60 * 1000;
constexpr int MaxPairings = 32;
constexpr int MaxPairingFile = 32768;

QByteArray cookie(const QByteArray& name, const QByteArray& token, qint64 age = -1);
bool validDeviceName(const QString& name);
qint64 now();
QByteArray randomToken();
QString base32(const QByteArray& data);
QByteArray fromBase32(const QString& text);
QByteArray newSecret();
QString tokenKey(const QByteArray& token);
QByteArray cookieToken(const QByteArray& cookies, const QByteArray& name = CookieName);
QString cookieKey(const QByteArray& cookies, const QByteArray& name = CookieName);
bool equal(const QByteArray& a, const QByteArray& b);
bool localAddress(const QHostAddress& address);
bool sharedAddressSpace(const QHostAddress& address);
QByteArray readBounded(const QString& path);
QByteArray gzipCompress(const QByteArray& input);
bool acceptsGzip(const QByteArray& header);
bool privateWrite(const QString& path, const QByteArray& bytes);
bool createCertificate(const QString& certPath, const QString& keyPath, const QStringList& hosts);
bool matchingKey(const QByteArray& certBytes, const QByteArray& keyBytes);

} // namespace BrowserGatewayDetail
