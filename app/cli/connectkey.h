#pragma once

#include <QJsonObject>
#include <QString>
#include <QtGlobal>

namespace DeskPortCli {

struct ConnectKey {
    int version = 0;
    QString entry;       // Canonical "host:port" or "[ipv6]:port"
    QString host;        // Unbracketed hostname or IP address
    quint16 port = 0;    // Explicit TCP binding port (1..65535)
    QString hostId;      // Canonical lowercase hyphenated non-zero UUID
    QString fingerprint; // 64 lowercase hex chars (SHA-256 of binding TLS leaf DER)
    QString token;       // 43-char canonical base64url (32 random bytes)
    qint64 expiresAt = 0;

    bool valid() const {
        return version == 1 && port > 0 && !entry.isEmpty() && !host.isEmpty() &&
               !hostId.isEmpty() && !fingerprint.isEmpty() && !token.isEmpty() && expiresAt > 0;
    }
};

// Shell-safe compact key prefix ("dpk1.<base64url>"). Contains only [A-Za-z0-9._-].
inline constexpr const char* kConnectKeyPrefix = "dpk1.";
inline constexpr int kMaxConnectKeyBytes = 2048;
inline constexpr qint64 kConnectKeyClockSkewSeconds = 30;
inline constexpr qint64 kConnectKeyMaxLifetimeSeconds = 300;

// Encode a validated ConnectKey into a shell-safe "dpk1.<base64url>" token.
QString encodeConnectKey(const ConnectKey& key);

// Encode a validated ConnectKey into the standard "deskport://bind?..." URI.
QString encodeConnectUri(const ConnectKey& key);

// Parse either a "dpk1.<base64url>" key or a "deskport://bind?..." URI.
// When checkExpiry is true, verifies now < exp <= now + 330 using nowSeconds
// (or current UTC epoch seconds if nowSeconds < 0).
ConnectKey parseConnectKey(const QString& input, QString* error = nullptr,
                           bool checkExpiry = true, qint64 nowSeconds = -1);

// Convert a PeerManager::createInvitation() JSON object into a ConnectKey.
ConnectKey connectKeyFromInvitation(const QJsonObject& invitation, QString* error = nullptr);

// Extract the host (unbracketed) and explicit port from a validated entry string.
bool splitHostPortEntry(const QString& entry, QString* hostOut, quint16* portOut);

// Format a human-readable short fingerprint preview ("ab12 cd34 ef56 7890").
QString shortFingerprint(const QString& hex64);

// Parse the server IP from an SSH_CONNECTION environment string ("cli cp srv sp").
QString parseSshConnectionServerAddress(const QString& sshConnection);

// Auto-detect a reachable non-loopback address for `deskport key` when --address
// is omitted: SSH_CONNECTION server IP -> Tailscale/Headscale IPv4 -> private LAN IPv4.
// Never guesses public/NAT addresses; returns empty string when none is available.
QString detectDefaultConnectAddress(const QString& sshConnectionEnv = QString());

// Check whether a string looks like a DeskPort connect key or invite URI.
bool looksLikeConnectKey(const QString& input);

} // namespace DeskPortCli
