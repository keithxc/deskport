#pragma once

#include "connectkey.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QtGlobal>

namespace DeskPortCli {

struct InvitePreview {
    QString hostName;
    QString hostOs;
    QString hostId;
    QString entry;
    QString fingerprint;
    quint16 hostPort = 0;
    bool alreadyBound = false;
};

struct ResolvedHost {
    QString name;
    QString hostId;
    QString address;
    QString requestedAddress;
    quint16 bindingPort = 48991;
    quint16 hostPort = 0;
    QString bindingFingerprint;
    QByteArray bindingCertPem;
    QByteArray streamCertPem;
    QJsonObject peerRecord;
    bool alreadyBound = false;
};

// Default path to DeskPort's peers.json for the active profile.
QString defaultPeersPath();

// Read-only preview of a connect key: verifies TLS leaf fingerprint, hostId,
// saved-pin consistency, and pairingInvite capability without sending a request
// or consuming the invitation.
bool previewInvite(const ConnectKey& key, const QByteArray& clientCertPem,
                   const QByteArray& clientKeyPem, const QString& peersPath,
                   InvitePreview* out, QString* error, int timeoutMs = 8000);

// Redeem a validated connect key using the client-only invitation handshake:
// hello -> request(inviteToken) -> pending -> accept -> ready -> client-ready -> bound.
bool redeemInvite(const ConnectKey& key, const QByteArray& clientCertPem,
                  const QByteArray& clientKeyPem, const QString& clientName,
                  const QString& peersPath, ResolvedHost* out, QString* error,
                  int timeoutMs = 15000);

// Save a bound host record: delegates to a running local ControlServer when
// available (single writer), otherwise persists directly to peersPath.
bool persistResolvedPeer(const ResolvedHost& host, const QString& peersPath,
                         const QString& controlDirectory = QString(), QString* error = nullptr);

// Resolve a previously bound host by exact hostId, case-insensitive name, or address,
// and optionally refresh its streaming hostPort via endpoint-query.
bool resolveSavedHost(const QString& target, const QByteArray& clientCertPem,
                      const QByteArray& clientKeyPem, const QString& peersPath,
                      ResolvedHost* out, QString* error, bool refreshEndpoint = true,
                      int timeoutMs = 4000);

// If peersPath already holds a ready, granted binding matching key.fingerprint,
// verify live trust via endpoint-query at key.entry and reuse it without re-binding.
bool tryReuseBoundHostForKey(const ConnectKey& key, const QByteArray& clientCertPem,
                             const QByteArray& clientKeyPem, const QString& peersPath,
                             ResolvedHost* out, int timeoutMs = 6000);

} // namespace DeskPortCli
