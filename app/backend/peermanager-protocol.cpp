// PeerManager protocol message dispatch, metadata negotiation and transport send.
// Moved unchanged from peermanager.cpp.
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

QJsonObject PeerManager::metadata() const {
    if (m_ClientOnly) return {{"version", 1}, {"clientBinding", 1}, {"role", "client"},
                              {"name", m_Host->deviceName().left(64)}};
    auto meta = m_Host->identity();
    meta["name"] = m_Host->deviceName().left(64);
    meta["dnsName"] = dnsName(QHostInfo::localHostName());
    meta["os"] = QSysInfo::prettyProductName();
    meta["version"] = 1;
    meta["clientBinding"] = 1;
    meta["pairingInvite"] = 1;
    meta["endpointRefresh"] = 1;
    meta["clipboard"] = 1;
    meta["sessionTakeover"] = DP_SESSION_TAKEOVER_VERSION;
    meta["sessionTopology"] = DP_SESSION_TOPOLOGY_VERSION;
    meta["clientWindow"] = DP_CLIENT_WINDOW_VERSION;
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    meta["videoPause"] = DP_VIDEO_PAUSE_VERSION;
    if (m_Host->liveRateAvailable()) meta["videoRate"] = DP_VIDEO_RATE_VERSION;
#endif
    meta["sessionLifecycle"] = DP_SESSION_LIFECYCLE_VERSION;
    if (m_SeamlessHost && m_SeamlessAvailable)
        meta[DP_SEAMLESS_CAPABILITY] = DP_SEAMLESS_PROTOCOL_VERSION;
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    meta["clipboardV2"] = 1;
#endif
    meta["adaptiveDisplay"] = m_Host->adaptiveDisplayAvailable() ? 1 : 0;
    if (!m_Host->displayModes().isEmpty()) meta["displayModes"] = m_Host->displayModes();
    if (m_Host->displayPoliciesAvailable()) meta["displayPolicy"] = DP_DISPLAY_POLICY_VERSION;
    if (m_Host->autoMaximizeAvailable()) meta["autoMaximize"] = DP_AUTO_MAXIMIZE_VERSION;
    meta["bindingPort"] = int(m_Server->serverPort());
    return meta;
}

bool PeerManager::acceptMetadata(Link* link, const QJsonObject& metadata) {
    const auto hostCert = QSslCertificate(metadata["hostCert"].toString().toUtf8());
    const QString id = metadata["hostId"].toString();
    const int port = metadata["hostPort"].toInt();
    const int bindingPort = metadata["bindingPort"].toInt();
    const bool clientOnly = metadata["role"].toString() == "client";
    if (metadata["version"].toInt() != 1 ||
        metadata["name"].toString().trimmed().isEmpty() || metadata["name"].toString().size() > 64 ||
        metadata["name"].toString().contains(QRegularExpression("[\\x00-\\x1f\\x7f]"))) return false;
    if (m_ClientOnly && metadata["clientBinding"].toInt() != 1) return false;
    if (clientOnly && (!link->incoming || metadata["clientBinding"].toInt() != 1 ||
        metadata.contains("hostId") || metadata.contains("hostCert") || metadata.contains("hostPort") ||
        metadata.contains("bindingPort"))) return false;
    if (!clientOnly && (bindingPort < 1 || bindingPort > 65535 || hostCert.isNull() || QUuid(id).isNull() ||
        id == m_Host->identity()["hostId"].toString() || port < 1024 || port > 65514 ||
        metadata["name"].toString().trimmed().isEmpty() || metadata["name"].toString().size() > 64)) return false;
    link->peer = clientOnly ? QJsonObject{{"version",1},{"role","client"},{"clientBinding",1},{"name",metadata["name"]}} : metadata;
    // Trust flags are local state, never remote capability advertisements.
    link->peer.remove("ready"); link->peer.remove("granted");
    link->peer.remove("outboundOnly");
    if (m_ClientOnly) link->peer["outboundOnly"] = true;
    link->peer["resolvedAddress"] = link->socket->peerAddress().toString();
    const auto previous = m_Peers.value(link->fingerprint).toObject();
    const auto requested = requestedHost(link->requestedAddress);
    // Client-only viewers may not resolve the host's advertised LAN name.
    // Preserve an explicitly entered numeric address as well as DNS names.
    QString address = m_ClientOnly ? requested : dnsName(requested);
    if (address.isEmpty()) address = dnsName(previous["address"].toString());
    if (address.isEmpty()) address = dnsName(requestedHost(previous["requestedAddress"].toString()));
    if (address.isEmpty()) address = dnsName(metadata["dnsName"].toString());
    // Older DeskPort versions advertised localHostName in name. Accept only
    // hostname syntax here, never a friendly display label containing spaces.
    if (address.isEmpty() && !metadata.contains("dnsName")) address = dnsName(metadata["name"].toString());
    if (address.isEmpty()) address = requested.isEmpty() ? link->socket->peerAddress().toString() : requested;
    // Only locally chosen aliases may override the remote display name.
    if (previous["customName"].toBool()) {
        link->peer["name"] = previous["name"];
        link->peer["customName"] = true;
    }
    // Rebinding replaces the primary endpoint but keeps locally configured fallbacks.
    const QJsonObject merged{{"address", address}, {"addresses", QJsonArray::fromStringList(peerAddresses(previous).mid(1))}};
    setPeerAddresses(link->peer, peerAddresses(merged));
    link->peer["requestedAddress"] = link->requestedAddress;
    link->peer["clientCert"] = QString::fromUtf8(link->socket->peerCertificate().toPem());
    return true;
}
void PeerManager::send(Link* link, const QJsonObject& message) {
    if (!link->ended) {
        if (link->socket->bytesToWrite() > DeskPortClipboard::MaxFrame) {
            fail(link, tr("Control connection is not consuming messages")); return;
        }
        if (!message["type"].toString().startsWith("clipboard-"))
            qInfo() << "Binding: sending" << message["type"].toString();
        link->socket->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    }
}
bool PeerManager::startDisplayResize(Link* link, const QJsonObject& message, bool replyOnError) {
    const int policy = message.contains("displayPolicy") ? message["displayPolicy"].toInt(-1) : DP_DISPLAY_PRIMARY_MIRROR;
    const int seq = message["seq"].toInt();
    if (message.contains("autoMaximize") && !message["autoMaximize"].isBool()) {
        if (replyOnError) {
            Diagnostics::instance().record("display", "DeskPort failure stage=virtual-display code=topology-invalid");
            send(link, {{"type", DP_MESSAGE_DISPLAY_RESULT}, {"seq", seq}, {"error", "Display size is invalid or the display is busy"}});
        }
        return false;
    }
    const bool autoMaximize = message.value("autoMaximize").toBool(false);
    if ((!m_Host->displayPoliciesAvailable() && policy != 0) || !DPDisplayPolicyValid(policy) || (link->displayPolicy >= 0 && link->displayPolicy != policy)) {
        if (replyOnError) {
            Diagnostics::instance().record("display", "DeskPort failure stage=virtual-display code=policy-unsupported");
            send(link, {{"type", DP_MESSAGE_DISPLAY_RESULT}, {"seq", seq}, {"error", "Invalid or changed session display policy"}});
        }
        return false;
    }
    if (seq <= 0 || link->displaySequence || !m_Host->resizeDisplay(message["width"].toInt(), message["height"].toInt(), message["scale"].toInt(), seq, policy, autoMaximize)) {
        if (replyOnError) {
            const QString reason = seq <= 0 ? QStringLiteral("topology-invalid") : link->displaySequence ? QStringLiteral("busy") :
                m_Host->displayResizeRejection(message["width"].toInt(), message["height"].toInt(), message["scale"].toInt(), seq, policy);
            // Keep the legacy wire reply; diagnostics retain only a fixed code,
            // never helper output, peer addresses or other private error text.
            Diagnostics::instance().record("display", "DeskPort failure stage=virtual-display code=" +
                (reason.isEmpty() ? QStringLiteral("display-failed") : reason));
            send(link, {{"type", DP_MESSAGE_DISPLAY_RESULT}, {"seq", seq}, {"error", "Display size is invalid or the display is busy"}});
        }
        return false;
    }
    link->clientWindow = message["clientWindow"].toInt() == DP_CLIENT_WINDOW_VERSION;
    link->clientFullScreen = !message.contains("clientFullScreen") || message["clientFullScreen"].toBool();
    link->displayPolicy = policy;
    link->autoMaximize = autoMaximize;
    link->displayControl = true;
    const bool subscribeCaret = message["textCaret"].toBool();
    if (!subscribeCaret || !link->caretUpdates) link->caretWasValid = false;
    link->caretUpdates = subscribeCaret;
    link->displaySequence = seq;
    link->lastDisplayRequest = QDateTime::currentMSecsSinceEpoch();
    if (m_DisplayLink != link) ++m_SessionEpoch;
    m_DisplayLink = link;
    emit changed();
    if (m_Link == link) m_Link = nullptr;
    emit changed();
    return true;
}

void PeerManager::receive(Link* link, const QJsonObject& message) {
    const QString type = message["type"].toString();
    if (link->endpointRefresh) {
        if (type == "hello") {
            if (message["meta"].toObject()["endpointRefresh"].toInt() != 1) {
                fail(link, tr("Peer does not support automatic endpoint refresh")); return;
            }
            send(link, {{"type", "endpoint-query"}}); return;
        }
        const auto current = m_Peers.value(link->expectedFingerprint).toObject();
        const auto meta = message["meta"].toObject();
        const int port = meta["hostPort"].toInt();
        const int entryPort = meta["bindingPort"].toInt();
        // Pin BOTH TLS client identity and the streaming identity. An in-flight
        // reply must not resurrect revoked access or overwrite a local edit.
        if (type != "endpoint-result" || current != link->expectedPeer ||
            !current["ready"].toBool() || !current["granted"].toBool() ||
            meta["version"].toInt() != 1 || port < 1024 || port > 65514 || entryPort < 1 || entryPort > 65535 ||
            meta["hostId"] != current["hostId"] ||
            QSslCertificate(meta["hostCert"].toString().toUtf8()).isNull() ||
            QSslCertificate(meta["hostCert"].toString().toUtf8()) !=
                QSslCertificate(current["hostCert"].toString().toUtf8())) {
            fail(link, tr("Endpoint refresh rejected")); return;
        }
        if (port != current["hostPort"].toInt()) {
            auto updated = current; updated["hostPort"] = port;
            // Preserve the contacted entry, which may be independently forwarded.
            // The advertised listener is not a replacement for that working route.
            m_Peers[link->expectedFingerprint] = updated;
            if (!save()) {
                m_Peers[link->expectedFingerprint] = current;
                fail(link, tr("Could not save refreshed endpoint")); return;
            }
            emit peerBound(updated.toVariantMap()); emit changed();
        }
        link->ended = true; m_RefreshLink = nullptr;
        link->socket->disconnectFromHost();
        QTimer::singleShot(2000, link, &QObject::deleteLater); return;
    }
    if (type == DP_MESSAGE_SESSION_PATH) {
        const auto peer = m_Peers.value(link->fingerprint).toObject();
        const auto path = message["path"].toArray();
        if (!link->incoming || link->requested || link->sessionOptIn || link->clipboardControl ||
            link->displayControl || link->topologyQuery || !peer["ready"].toBool() ||
            !peer["granted"].toBool() || m_Revoking == link->fingerprint ||
            path.isEmpty() || path.last().toString() != link->fingerprint || m_TopologyOperations >= 32) {
            fail(link, tr("Connection path could not be verified")); return;
        }
        if (m_Link == link) m_Link = nullptr;
        link->topologyQuery = true; ++m_TopologyOperations;
        const QPointer<Link> alive(link);
        SessionGraph::check(SessionGraph::identity(m_Certificate), path, this, [this, alive](QString code) {
            --m_TopologyOperations;
            if (!alive || alive->ended) return;
            send(alive, {{"type", DP_MESSAGE_SESSION_PATH_RESULT}, {"safe", code.isEmpty()}, {"code", code}});
            alive->ended = true;
            alive->socket->disconnectFromHost();
            QTimer::singleShot(2000, alive, &QObject::deleteLater);
        });
        return;
    }
    if (link->topologyQuery) { fail(link, tr("Connection path query already used")); return; }
    if (type == DP_MESSAGE_SEAMLESS_NEGOTIATE) {
        // M1 preflight is valid only on a fresh inbound connection. Never use
        // its one-shot close path for an admitted session, display/clipboard
        // controller, reachability refresh, or in-progress binding: those links
        // have owner pointers and lease cleanup that must go through fail().
        const bool pristine = link->incoming && !link->requested && !link->accepted &&
            !link->endpointRefresh && !link->sessionOptIn && !link->sessionAdmitted &&
            !link->topologyPending && !link->displayControl && !link->clipboardControl &&
            !link->recovering && link != m_Link && link != m_RefreshLink &&
            link != m_SessionLink && link != m_DisplayLink && link != m_ClipboardLink;
        if (!pristine) {
            fail(link, tr("Unexpected Seamless preflight on an active connection"));
            return;
        }
        const auto peer = m_Peers.value(link->fingerprint).toObject();
        QString code;
        if (!peer["ready"].toBool() || !peer["granted"].toBool() ||
            m_Revoking == link->fingerprint) {
            code = QStringLiteral("unauthorized");
        } else if (message[DP_SESSION_MODE_FIELD].toString() !=
                   QStringLiteral(DP_SESSION_MODE_SEAMLESS)) {
            code = message[DP_SESSION_MODE_FIELD].toString() ==
                    QStringLiteral(DP_SESSION_MODE_DESKTOP) ?
                QStringLiteral(DP_SEAMLESS_ERROR_WRONG_SESSION_MODE) :
                QStringLiteral(DP_SEAMLESS_ERROR_INVALID_MESSAGE);
        } else if (link->seamlessVersionAdvertised != DP_SEAMLESS_PROTOCOL_VERSION) {
            code = QStringLiteral(DP_SEAMLESS_ERROR_MODE_NOT_ADVERTISED);
        } else if (message[DP_SEAMLESS_VERSION_FIELD].toInt() !=
                   DP_SEAMLESS_PROTOCOL_VERSION) {
            code = QStringLiteral(DP_SEAMLESS_ERROR_UNSUPPORTED_VERSION);
        }
        QJsonObject result{{"type", DP_MESSAGE_SEAMLESS_RESULT},
                           {DP_SESSION_MODE_FIELD, DP_SESSION_MODE_SEAMLESS},
                           {DP_SEAMLESS_VERSION_FIELD, DP_SEAMLESS_PROTOCOL_VERSION},
                           {"accepted", code.isEmpty()}};
        if (!code.isEmpty()) result["code"] = code;
        send(link, result);
        // Milestone 1 negotiation is deliberately one-shot. Pixel/control
        // streaming gets a separately framed, lease-bound channel in M3; this
        // 32 KiB binding connection must never become a media tunnel.
        link->ended = true;
        if (m_Link == link) m_Link = nullptr;
        connect(link->socket, &QAbstractSocket::bytesWritten, link, [link] {
            if (!link->socket->bytesToWrite()) link->socket->disconnectFromHost();
        });
        if (!link->socket->bytesToWrite()) link->socket->disconnectFromHost();
        QTimer::singleShot(2000, link, [link] {
            if (link->socket->state() != QAbstractSocket::UnconnectedState) link->socket->abort();
            link->deleteLater();
        });
        return;
    }
    if (type.startsWith(QStringLiteral("seamless-"))) {
        // M1 reserves the remaining Seamless names but does not admit a
        // Seamless session. Give peers the shared, machine-readable isolation
        // error, then use the normal failure path so any Desktop lease and
        // owner pointers are released correctly.
        send(link, {{"type", DP_MESSAGE_SEAMLESS_PROTOCOL_ERROR},
                    {"code", DP_SEAMLESS_ERROR_WRONG_SESSION_MODE}});
        fail(link, tr("Seamless traffic requires an admitted Seamless session"));
        return;
    }
    if (type == DP_MESSAGE_SESSION_RELEASE) {
        if (link == m_SessionLink && link->lifecycle && link->sessionAdmitted &&
            (!message.contains("suspended") || message["suspended"].isBool())) {
            if (message["suspended"].toBool() && m_DisplayLink == link &&
                link->displayControl && !link->displaySequence &&
                m_Revoking != link->fingerprint) {
                link->parkDisplayOnFail = true;
            }
            fail(link, tr("Client disconnected"));
        } else fail(link, tr("Session release requires the admitted controller"));
        return;
    }
    if (type == DP_MESSAGE_SESSION_STATUS || type == DP_MESSAGE_SESSION_TAKEOVER) {
        sessionRequest(link, message); return;
    }
    if (type == "endpoint-query") {
        const auto peer = m_Peers.value(link->fingerprint).toObject();
        if (!link->incoming || link->requested || link->displayControl || link->clipboardControl ||
            !peer["ready"].toBool() || !peer["granted"].toBool()) {
            fail(link, tr("Endpoint refresh requires an approved device")); return;
        }
        send(link, {{"type", "endpoint-result"}, {"meta", metadata()}});
        link->ended = true;
        if (m_Link == link) m_Link = nullptr;
        // notify busy bindings after releasing the incoming refresh connection
        emit changed();
        link->socket->disconnectFromHost();
        QTimer::singleShot(2000, link, &QObject::deleteLater); return;
    }
    if (!type.startsWith("clipboard-")) qInfo() << "Binding: received" << type;
    if (type == "clipboard-v2-start") {
        const auto peer = m_Peers[link->fingerprint].toObject();
        if (!link->incoming || link->requested || link->displayControl || link->clipboardControl ||
            !peer["ready"].toBool() || !peer["granted"].toBool() || !m_Host->running() || m_ClipboardLink ||
            m_SessionOperation || (m_SessionLink && m_SessionLink->fingerprint != link->fingerprint)) {
            fail(link, tr("Clipboard sharing requires an enabled host and an approved exclusive session")); return;
        }
        link->clipboardControl = true; m_ClipboardLink = link; ++m_SessionEpoch;
        if (m_Link == link) m_Link = nullptr;
        link->lastClipboardRequest = QDateTime::currentMSecsSinceEpoch();
        link->socket->setReadBufferSize(DeskPortClipboard::MaxFrame + 1);
        auto helper = new ClipboardProcess(link); link->clipboardHelper = helper;
        helper->setArguments({"--clipboard-helper", "--clipboard-helper-host"});
        connect(helper, &QProcess::readyReadStandardOutput, link, [this, link, helper] {
            if (!helper->drain([this, link](const QJsonObject& message) {
                if (message["type"] != "clipboard-v2-status") send(link, message);
            })) fail(link, tr("Invalid clipboard helper response"));
        });
        connect(helper, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), link, [this, link] {
            if (!link->ended) fail(link, tr("Native clipboard helper stopped"));
        });
        connect(helper, &QProcess::errorOccurred, link, [this, link](QProcess::ProcessError) {
            if (!link->ended) fail(link, tr("Native clipboard helper unavailable"));
        });
        helper->start();
        send(link, {{"type", "clipboard-v2-ready"}}); emit changed(); return;
    }
    if (link->clipboardHelper) {
        link->lastClipboardRequest = QDateTime::currentMSecsSinceEpoch();
        if (type == "clipboard-v2-ping") { send(link, {{"type", "clipboard-v2-pong"}}); return; }
        if (type != "clipboard-v2-offer" && type != "clipboard-v2-read" && type != "clipboard-v2-data") {
            fail(link, tr("Unexpected clipboard message")); return;
        }
        if (!link->clipboardHelper->put(message)) fail(link, tr("Clipboard helper is not consuming messages"));
        return;
    }
    if (type == "clipboard-start" || type == "clipboard-poll") {
        const auto peer = m_Peers[link->fingerprint].toObject();
        if (!link->incoming || link->requested || link->displayControl || !peer["ready"].toBool() ||
            !peer["granted"].toBool() || !m_Host->running() ||
            (m_ClipboardLink && m_ClipboardLink != link) || m_SessionOperation ||
            (m_SessionLink && m_SessionLink->fingerprint != link->fingerprint)) {
            fail(link, tr("Clipboard sharing requires an enabled host and an approved exclusive session")); return;
        }
        auto clipboard = QGuiApplication::clipboard();
        if (type == "clipboard-start")
            link->clipboardMaxText = DeskPortClipboard::negotiatedLimit(message["maxText"]);
        // Cocoa dataChanged is activation-dependent. Poll only the cheap native
        // generation while sharing, then let Qt synchronize MIME data on change.
        const auto nativeRevision = nativeClipboardRevision();
        if (nativeRevision >= 0 && nativeRevision != link->clipboardNativeRevision) {
            link->clipboardNativeRevision = nativeRevision;
            link->clipboardDirty = true;
        }
        bool isText = link->clipboardIsText;
        QString current = link->clipboardText;
        if (link->clipboardDirty) {
            auto mime = clipboard->mimeData(QClipboard::Clipboard);
            isText = mime && mime->hasText() && !mime->hasUrls();
            current = isText ? mime->text() : QString();
            link->clipboardDirty = false;
        }
        // Keep a bounded encoded snapshot. Polls must not re-encode a multi-MiB
        // clipboard four times per second when its contents have not changed.
        QString encoded = link->clipboardEncoded;
        bool supported = link->clipboardSupported;
        if (type == "clipboard-start" || current != link->clipboardText || isText != link->clipboardIsText) {
            encoded.clear();
            supported = isText && DeskPortClipboard::encode(current, encoded, link->clipboardMaxText);
        }
        link->clipboardIsText = isText;
        if (type == "clipboard-start") {
            if (link->clipboardControl) { fail(link, tr("Clipboard session already started")); return; }
            link->clipboardControl = true; m_ClipboardLink = link; ++m_SessionEpoch;
            connect(clipboard, &QClipboard::dataChanged, link, [link] { link->clipboardDirty = true; });
            if (m_Link == link) m_Link = nullptr;
            link->socket->setReadBufferSize(DeskPortClipboard::MaxFrame + 1);
            link->clipboardText = current; link->clipboardSupported = supported; link->clipboardEncoded = encoded;
            link->lastClipboardRequest = QDateTime::currentMSecsSinceEpoch();
            send(link, {{"type", "clipboard-ready"}, {"maxText", link->clipboardMaxText}}); emit changed(); return;
        }
        if (!link->clipboardControl || message["seq"].toInt() != link->clipboardSequence + 1 ||
            message["rev"].toInt(-1) < 0 || message["rev"].toInt() > link->clipboardRevision) {
            fail(link, tr("Invalid clipboard sequence")); return;
        }
        link->lastClipboardRequest = QDateTime::currentMSecsSinceEpoch();
        ++link->clipboardSequence;
        if (current != link->clipboardText || supported != link->clipboardSupported) {
            link->clipboardText = current; link->clipboardSupported = supported; link->clipboardEncoded = encoded; ++link->clipboardRevision;
        }
        QJsonObject reply{{"type", "clipboard-result"}, {"seq", link->clipboardSequence}};
        // Host revision is authoritative: an intervening host copy wins a concurrent copy.
        if (message["rev"].toInt() != link->clipboardRevision) {
            if (supported) reply["text"] = encoded;
            else reply["error"] = QStringLiteral("This remote copy is not supported text or exceeds the %1 MiB limit and was skipped. Text sharing remains active.").arg(link->clipboardMaxText / (1024 * 1024));
        } else if (message.contains("text")) {
            QString text;
            if (!DeskPortClipboard::decode(message["text"], text, link->clipboardMaxText)) {
                fail(link, tr("Invalid or oversized clipboard text")); return;
            }
            clipboard->setText(text, QClipboard::Clipboard);
            link->clipboardText = text; link->clipboardEncoded = message["text"].toString();
            link->clipboardSupported = true; link->clipboardIsText = true; ++link->clipboardRevision;
        }
        reply["rev"] = link->clipboardRevision;
        send(link, reply); return;
    }
    if (link->clipboardControl) { fail(link, tr("Unexpected clipboard message")); return; }
    if (type == DP_MESSAGE_VIDEO_STATE) {
        const auto peer = m_Peers.value(link->fingerprint).toObject();
        const int seq = message["seq"].toInt();
        if (!link->incoming || !link->videoPause || !link->sessionAdmitted || link != m_SessionLink ||
            link->recovering || m_SessionOperation || !peer["ready"].toBool() || !peer["granted"].toBool() ||
            m_Revoking == link->fingerprint || !message["paused"].isBool() || seq <= 0 ||
            message["seq"].toDouble() != seq) { fail(link, tr("Invalid video state request")); return; }
        if (seq == link->videoSequence && !link->videoResult.isEmpty() &&
            message["paused"] == link->videoResult["paused"]) { send(link, link->videoResult); return; }
        if (link->videoPending || seq != link->videoSequence + 1) { fail(link, tr("Invalid video state sequence")); return; }
        link->videoPending = true;
        link->lastDisplayRequest = QDateTime::currentMSecsSinceEpoch();
        const QString lease = link->sessionLease;
        const bool paused = message["paused"].toBool();
        m_Host->sessionControl({{"action", "video"}, {"lease", lease}, {"paused", paused}}, link,
            [this, link, lease, paused, seq](QJsonObject result) {
                if (link->ended || link != m_SessionLink || lease != link->sessionLease) return;
                link->videoPending = false;
                QJsonObject reply{{"type", DP_MESSAGE_VIDEO_RESULT}, {"seq", seq}, {"paused", paused}};
                if (!result["status"].toBool()) reply["error"] = "unavailable";
                link->videoSequence = seq; link->videoResult = reply;
                send(link, reply);
            });
        return;
    }
    if (type == DP_MESSAGE_VIDEO_RATE) {
        const auto peer = m_Peers.value(link->fingerprint).toObject();
        const int seq = message["seq"].toInt();
        const int ceiling = message["ceilingKbps"].toInt();
        // Optional data saver and game mode state; absent keeps the launch state on the host.
        const bool hasSaver = message.contains("saver");
        const bool hasGame = message.contains("game");
        if ((hasSaver && !message["saver"].isBool()) || (hasGame && !message["game"].isBool())) {
            fail(link, tr("Invalid video rate request")); return;
        }
        if (!link->incoming || !link->videoRate || !link->sessionAdmitted || link != m_SessionLink ||
            link->recovering || m_SessionOperation || !peer["ready"].toBool() || !peer["granted"].toBool() ||
            m_Revoking == link->fingerprint || seq <= 0 || message["seq"].toDouble() != seq ||
            message["ceilingKbps"].toDouble() != ceiling || ceiling < DP_VIDEO_RATE_MIN_KBPS ||
            ceiling > DP_VIDEO_RATE_MAX_KBPS) { fail(link, tr("Invalid video rate request")); return; }
        if (seq == link->rateSequence && !link->rateResult.isEmpty() &&
            message.value("ceilingKbps") == link->rateResult.value("ceilingKbps") &&
            hasSaver == link->rateResult.contains("saver") &&
            (!hasSaver || message.value("saver") == link->rateResult.value("saver")) &&
            hasGame == link->rateResult.contains("game") &&
            (!hasGame || message.value("game") == link->rateResult.value("game"))) { send(link, link->rateResult); return; }
        if (link->ratePending || seq != link->rateSequence + 1) { fail(link, tr("Invalid video rate sequence")); return; }
        link->ratePending = true;
        link->lastDisplayRequest = QDateTime::currentMSecsSinceEpoch();
        const QString lease = link->sessionLease;
        QJsonObject control{{"action", "rate"}, {"lease", lease}, {"ceilingKbps", ceiling}};
        if (hasSaver) control["saver"] = message["saver"];
        if (hasGame) control["game"] = message["game"];
        m_Host->sessionControl(control, link,
            [this, link, lease, ceiling, seq, hasSaver, saver = message["saver"], hasGame, game = message["game"]](QJsonObject result) {
                if (link->ended || link != m_SessionLink || lease != link->sessionLease) return;
                link->ratePending = false;
                QJsonObject reply{{"type", DP_MESSAGE_VIDEO_RATE_RESULT}, {"seq", seq}, {"ceilingKbps", ceiling},
                                  {"live", result["status"].toBool() && result["live"].toBool()}};
                if (hasSaver) reply["saver"] = saver;
                if (hasGame) reply["game"] = game;
                if (!result["status"].toBool()) reply["error"] = "unavailable";
                link->rateSequence = seq; link->rateResult = reply;
                send(link, reply);
            });
        return;
    }
    if (type == DP_MESSAGE_DISPLAY_RESIZE || type == DP_MESSAGE_DISPLAY_PING) {
        const auto peer = m_Peers[link->fingerprint].toObject();
        if (!link->incoming || link->requested || !peer["ready"].toBool() || !peer["granted"].toBool() ||
            !m_Host->adaptiveDisplayAvailable() || (m_DisplayLink && m_DisplayLink != link) ||
            m_SessionOperation || (m_SessionLink && m_SessionLink != link) ||
            (link->sessionOptIn && !link->sessionAdmitted)) {
            fail(link, tr("Virtual display control requires an available host and an approved, exclusive device")); return;
        }
        if (type == DP_MESSAGE_DISPLAY_PING) {
            if (!link->displayControl && !link->sessionAdmitted) { fail(link, tr("Display control has not started")); return; }
            link->lastDisplayRequest = QDateTime::currentMSecsSinceEpoch();
            send(link, {{"type", DP_MESSAGE_DISPLAY_PONG}}); return;
        }
        startDisplayResize(link, message, true);
        return;
    }
    if (link->displayControl) { fail(link, tr("Unexpected display-control message")); return; }
    if (type == "hello" && !link->incoming && link->peer.isEmpty() && !link->accepted) {
        if (!acceptMetadata(link, message["meta"].toObject())) { fail(link, tr("Unsupported peer identity")); return; }
        // Client-only requests require a host that advertises the existing
        // mobile-client contract; do not claim host capabilities as a fallback.
        if (m_ClientOnly) send(link, {{"type", "request"}, {"tx", link->transaction}, {"meta", metadata()}});
    } else if (type == "request" && link->incoming && !link->requested) {
        if (busy()) { fail(link, tr("Binding is busy")); return; }
        if (!acceptMetadata(link, message["meta"].toObject()) || QUuid(message["tx"].toString()).isNull()) {
            fail(link, tr("Unsupported binding request")); return;
        }
        const bool invited = message.contains("inviteToken");
        if (invited && (!m_Healthy || !authorizationHostReady())) {
            fail(link, tr("The host is not ready for client authorization. Retry when it is idle.")); return;
        }
        if (invited && (link->peer["role"].toString() != "client" || !consumeInvitation(message["inviteToken"]))) {
            fail(link, tr("The client invitation is invalid, expired, revoked or already used.")); return;
        }
        m_Link = link;
        link->transaction = message["tx"].toString(); link->requested = true;
        send(link, {{"type", "pending"}, {"tx", link->transaction}});
        if (invited) { approve(link->transaction); return; }
        m_Status = pendingClientOnly() ? tr("A client is requesting access to this computer") : tr("A computer is requesting mutual desktop access"); emit changed(); emit incomingRequest();
    } else if (type == "pending" && !link->incoming && !link->requested && !link->accepted && !link->peer.isEmpty() && message["tx"].toString() == link->transaction) {
        link->requested = true;
        m_Status = m_ClientOnly ? tr("Request received. Waiting for the other computer to approve access…") :
                                  tr("Request received. Waiting for the other computer to approve mutual desktop access…"); emit changed();
    } else if (type == "accept" && !link->incoming && !link->accepted && !link->peer.isEmpty() &&
               (!m_ClientOnly || link->requested) && message["tx"].toString() == link->transaction) {
        link->accepted = true;
        if (m_ClientOnly) {
            m_Status = tr("Access approved. Waiting for the host to save authorization…"); emit changed();
        } else grant(link);
    } else if (type == "ready" && m_ClientOnly && !link->incoming && link->accepted &&
               !link->remoteReady && message["tx"].toString() == link->transaction) {
        const int hostPort = message["hostPort"].toInt();
        if (hostPort < 1024 || hostPort > 65514) { fail(link, tr("Invalid host port")); return; }
        link->peer["hostPort"] = hostPort;
        link->peer["ready"] = false; link->peer["granted"] = true;
        const auto previous = m_Peers;
        m_Peers[link->fingerprint] = link->peer;
        if (!save()) {
            m_Peers = previous;
            fail(link, tr("Could not save the approved host. Binding is incomplete.")); return;
        }
        link->localReady = true; link->remoteReady = true;
        send(link, {{"type", "client-ready"}, {"tx", link->transaction}});
        m_Status = tr("Confirming the saved binding with the host…"); emit changed();
    } else if (type == "bound" && m_ClientOnly && !link->incoming && link->accepted &&
               link->localReady && link->remoteReady && message["tx"].toString() == link->transaction) {
        finish(link);
    } else if (type == "client-ready" && link->incoming && pendingClientOnly() &&
               link->accepted && link->localReady && !link->remoteReady && message["tx"].toString() == link->transaction) {
        link->remoteReady = true;
        finish(link);
    } else if (type == "ready" && !m_ClientOnly && !pendingClientOnly() && link->accepted && !link->remoteReady && message["tx"].toString() == link->transaction) {
        const int port = message["hostPort"].toInt();
        if (port < 1024 || port > 65514) { fail(link, tr("Invalid host port")); return; }
        link->peer["hostPort"] = port; link->remoteReady = true;
        finish(link);
    } else if (type == "reject" && !link->accepted) fail(link, tr("The other computer declined the binding request"));
    else fail(link, tr("Unexpected or repeated binding message"));
}
