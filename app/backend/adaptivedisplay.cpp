#include <QJsonArray>
#include <QVarLengthArray>
#include "smalltcp.h"
#include "../../shared/deskport-core/include/deskport/protocol.h"
#include "../../shared/deskport-core/portable/include/deskport/session.h"
#include "adaptivedisplay.h"
#include "sessiongraph.h"
#include <QUuid>
#include "workspaceresolution.h"
#include <QSslSocket>
#include <QSslError>
#include <QNetworkProxy>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QDebug>

AdaptiveDisplay::AdaptiveDisplay(QString address, quint16 port, QSslCertificate peer,
                                 QByteArray certificate, QByteArray key, int policy, QString resumeToken,
                                 bool policyExplicit, bool autoMaximize,
                                 QSize initialSize, int initialScale, bool initialFullScreen,
                                 bool allowTakeover)
    : m_Address(address), m_Port(port), m_Peer(peer), m_Certificate(certificate), m_Key(key), m_Policy(policy), m_PolicyExplicit(policyExplicit), m_AutoMaximize(autoMaximize), m_FullScreen(initialFullScreen), m_ResumeToken(resumeToken), m_AllowTakeover(allowTakeover) {
    if (initialSize.isValid() && initialSize == boundedSize(initialSize) && (initialScale == 1 || initialScale == 2)) {
        m_Size = initialSize;
        m_Scale = initialScale;
        m_Pending = true;
        m_Complete = false;
        m_PipelineInitial = true;
    }
    m_GraphIdentity = SessionGraph::identity(QSslCertificate(certificate));
    m_GraphToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_GraphReserved = SessionGraph::reserve(m_GraphIdentity, {m_GraphToken, address, port, peer, certificate, key});
    if (!m_GraphReserved) { m_TopologyError = "cycle"; m_Failed = true; m_Retryable = false; }
    else start();
}
AdaptiveDisplay::~AdaptiveDisplay() {
    requestInterruption();
    { QMutexLocker lock(&m_Mutex); m_Wake.wakeAll(); }
    wait();
    if (m_GraphReserved) SessionGraph::release(m_GraphIdentity, m_GraphToken);
}
QString AdaptiveDisplay::topologyError() { QMutexLocker lock(&m_Mutex); return m_TopologyError; }
bool AdaptiveDisplay::retryable() { QMutexLocker lock(&m_Mutex); return m_Retryable && !m_TakenOver; }
QString AdaptiveDisplay::warning() { QMutexLocker lock(&m_Mutex); return m_Warning; }
QString AdaptiveDisplay::resumeToken() { QMutexLocker lock(&m_Mutex); return m_ResumeToken; }
void AdaptiveDisplay::cancel(bool keepRecovery, QString reason) { QMutexLocker lock(&m_Mutex); m_TopologyError = reason.isEmpty() ? QStringLiteral("cancelled") : reason; m_Failed = true; m_Retryable = m_Retryable && keepRecovery && !m_ResumeToken.isEmpty(); requestInterruption(); m_Wake.wakeAll(); }
void AdaptiveDisplay::release() { QMutexLocker lock(&m_Mutex); m_Release = true; requestInterruption(); m_Wake.wakeAll(); }
QSize AdaptiveDisplay::selectedSize(QSize requested) {
    QMutexLocker lock(&m_Mutex);
    if(m_Modes.isEmpty() || m_Modes.contains(requested))return requested;
    // Preserve advertised order for equal scores, and keep conversion/selection
    // inside the same lock as the empty-list and exact-match fast paths.
    QVarLengthArray<DPWorkspace, 96> modes;
    modes.reserve(m_Modes.size());
    for(const auto mode:m_Modes) {
        modes.append(DPWorkspace{mode.width(), mode.height(), 1});
    }
    const auto best = dp_desktop_workspace_select_mode(
        {requested.width(), requested.height(), 1}, modes.constData(), modes.size());
    return best.width > 0 && best.height > 0 ? QSize(best.width, best.height) : QSize();
}
int AdaptiveDisplay::selectedScale(int requested) { QMutexLocker lock(&m_Mutex); return m_Modes.isEmpty()?requested:1; }
QSize AdaptiveDisplay::negotiatedSize() { QMutexLocker lock(&m_Mutex); return m_NegotiatedSize; }
bool AdaptiveDisplay::admissionRequired() { QMutexLocker lock(&m_Mutex); return m_AdmissionRequired; }
bool AdaptiveDisplay::liveRateSupported() { QMutexLocker lock(&m_Mutex); return m_RateSupported; }
void AdaptiveDisplay::beginRateStream(int initialKbps, bool saver, bool game) {
    QMutexLocker lock(&m_Mutex);
    m_RateReady = false;
    ++m_RateGeneration;
    m_RateCeiling = initialKbps > 0 ? qBound(DP_VIDEO_RATE_MIN_KBPS, initialKbps, DP_VIDEO_RATE_MAX_KBPS) : 0;
    m_RateSaver = saver;
    m_RateGame = !saver && game;
}
void AdaptiveDisplay::markRateStreamReady() {
    QMutexLocker lock(&m_Mutex);
    m_RateReady = true;
    m_Wake.wakeAll();
}
void AdaptiveDisplay::setRateCeiling(int kbps, bool saver, bool game) {
    QMutexLocker lock(&m_Mutex);
    m_RateCeiling = qBound(DP_VIDEO_RATE_MIN_KBPS, kbps, DP_VIDEO_RATE_MAX_KBPS);
    m_RateSaver = saver;
    m_RateGame = !saver && game;
    m_Wake.wakeAll();
}
bool AdaptiveDisplay::takeRateFallback() {
    QMutexLocker lock(&m_Mutex);
    const bool fallback = m_RateFallback;
    m_RateFallback = false;
    return fallback;
}
void AdaptiveDisplay::setVideoPaused(bool paused) { QMutexLocker lock(&m_Mutex); m_VideoPaused = paused; m_Wake.wakeAll(); }
bool AdaptiveDisplay::videoPauseSupported() { QMutexLocker lock(&m_Mutex); return m_VideoPauseSupported; }
bool AdaptiveDisplay::videoPaused() { QMutexLocker lock(&m_Mutex); return m_VideoPausedApplied; }
QVector<QSize> AdaptiveDisplay::displayModes() { QMutexLocker lock(&m_Mutex); return m_Modes; }
bool AdaptiveDisplay::setVideoPausedSync(bool paused, int timeoutMs) {
    QMutexLocker lock(&m_Mutex);
    if (m_Failed || !m_VideoPauseSupported) return false;
    m_VideoPaused = paused;
    m_Wake.wakeAll();
    QElapsedTimer timer; timer.start();
    while (!m_Failed && (m_VideoStateUnknown || m_VideoPausedApplied != paused) && timer.elapsed() < timeoutMs) {
        m_Wake.wait(&m_Mutex, qMax(1, qMin(50, timeoutMs - int(timer.elapsed()))));
    }
    return !m_Failed && !m_VideoStateUnknown && m_VideoPausedApplied == paused;
}
void AdaptiveDisplay::setFullScreen(bool fullScreen) { QMutexLocker lock(&m_Mutex); m_FullScreen = fullScreen; }
void AdaptiveDisplay::setAutoMaximize(bool enabled) { QMutexLocker lock(&m_Mutex); m_AutoMaximize = enabled; }
bool AdaptiveDisplay::takeLeaveFullscreen() { QMutexLocker lock(&m_Mutex); bool value = m_LeaveFullscreen; m_LeaveFullscreen = false; return value; }
bool AdaptiveDisplay::failed() { QMutexLocker lock(&m_Mutex); return m_Failed; }
bool AdaptiveDisplay::wasTakenOver(int timeoutMs) {
    QMutexLocker lock(&m_Mutex);
    QElapsedTimer timer; timer.start();
    while (m_AdmissionRequired && !m_Failed && !m_TakenOver && timer.elapsed() < timeoutMs)
        m_Wake.wait(&m_Mutex, qMax(1, timeoutMs - int(timer.elapsed())));
    return m_TakenOver;
}
QSize AdaptiveDisplay::boundedSize(QSize pixels) {
    if (pixels.width() <= 0 || pixels.height() <= 0) return {};
    const double factor = qMin(1.0, qMin(double(DeskPortDisplay::MaxWidth) / pixels.width(), double(DeskPortDisplay::MaxHeight) / pixels.height()));
    // Four-pixel alignment also gives integral HiDPI logical modes.
    return QSize(qBound(640, int(pixels.width() * factor) & ~3, DeskPortDisplay::MaxWidth),
                 qBound(360, int(pixels.height() * factor) & ~3, DeskPortDisplay::MaxHeight));
}
bool AdaptiveDisplay::beginResize(const QSize& pixels, int scale) {
    QMutexLocker lock(&m_Mutex);
    if (m_Failed || m_Pending || pixels != boundedSize(pixels) || (scale != 1 && scale != 2)) return false;
    m_Size = pixels; m_Scale = scale; m_Pending = true; m_Complete = false;
    m_Wake.wakeAll();
    return true;
}
bool AdaptiveDisplay::finishResize(const std::function<void()>& progress,
                                   const std::function<bool()>& confirmTakeover) {
    QMutexLocker lock(&m_Mutex);
    QElapsedTimer timer; timer.start();
    while (!m_Complete && !m_Failed && timer.elapsed() < 25000) {
        if (m_ConfirmationNeeded && !m_ConfirmationReady) {
            lock.unlock();
            const bool confirmed = confirmTakeover && confirmTakeover();
            lock.relock(); m_Confirmed = confirmed; m_ConfirmationReady = true;
            m_Wake.wakeAll(); timer.restart();
        }
        m_Wake.wait(&m_Mutex, progress ? 20 : 100);
        if (progress) { lock.unlock(); progress(); lock.relock(); }
    }
    if (!m_Complete || !m_Result) { if (m_TopologyError.isEmpty()) m_TopologyError = "timeout"; m_Failed = true; requestInterruption(); return false; }
    return true;
}
bool AdaptiveDisplay::resize(const QSize& pixels, int scale, const std::function<void()>& progress,
                             const std::function<bool()>& confirmTakeover) {
    return beginResize(pixels, scale) && finishResize(progress, confirmTakeover);
}
void AdaptiveDisplay::run() {
    QSslSocket socket;
    socket.setProxy(QNetworkProxy::NoProxy);
    socket.setReadBufferSize(32769);
    socket.setLocalCertificate(QSslCertificate(m_Certificate));
    socket.setPrivateKey(QSslKey(m_Key, QSsl::Rsa));
    socket.setProtocol(QSsl::TlsV1_2OrLater);
    socket.setPeerVerifyMode(QSslSocket::VerifyPeer);
    QObject::connect(&socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), &socket,
        [&socket, this](const QList<QSslError>& errors) {
            if (socket.peerCertificate() != m_Peer) { QMutexLocker lock(&m_Mutex); m_Retryable = false; return; }
            for (const auto& error : errors)
                if (error.error() != QSslError::SelfSignedCertificate && error.error() != QSslError::HostNameMismatch) return;
            socket.ignoreSslErrors(errors);
        }, Qt::DirectConnection);
    QByteArray buffer;
    auto send = [&socket](QJsonObject object) {
        socket.write(QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n'); socket.flush();
    };
    bool windowSupported = false;
    auto receive = [&](int timeout = 6000) -> QJsonObject {
        QElapsedTimer timer; timer.start();
        while (!isInterruptionRequested() && timer.elapsed() < timeout) {
            buffer += socket.readAll();
            if (buffer.size() > 32768) return {};
            const auto newline = buffer.indexOf('\n');
            if (newline >= 0) {
                const auto object = QJsonDocument::fromJson(buffer.left(newline)).object();
                buffer.remove(0, newline + 1);
                if (object["type"].toString() == DP_MESSAGE_SESSION_ENDED) {
                    QMutexLocker lock(&m_Mutex);
                    m_Retryable = false;
                    if (m_AdmissionRequired) { m_TakenOver = m_TakenOver || object["reason"].toString() == "taken-over"; m_Wake.wakeAll(); }
                }
                if (windowSupported && object["type"].toString() == DP_MESSAGE_CLIENT_WINDOW &&
                    object["action"].toString() == "leave-fullscreen") {
                    QMutexLocker lock(&m_Mutex); m_LeaveFullscreen = true;
                    continue;
                }
                return object;
            }
            if (socket.state() != QAbstractSocket::ConnectedState) return {};
            socket.waitForReadyRead(100);
        }
        return {};
    };
    bool connected = SmallTcp::connectBlocking(socket, m_Address, m_Port, 4000) && socket.peerCertificate() == m_Peer;
    if (!connected) { QMutexLocker lock(&m_Mutex); if (m_TopologyError.isEmpty()) m_TopologyError = "unavailable"; }
    if (connected) SmallTcp::accepted(socket, m_Address, m_Port);
    bool policySupported = false, autoMaximizeSupported = false, videoPauseSupported = false;
    bool videoStateUnknown = !m_ResumeToken.isEmpty();
    { QMutexLocker lock(&m_Mutex); m_VideoStateUnknown = videoStateUnknown; m_VideoPausedApplied = false; }
    bool sessionAdmitted = false;
    bool initialDisplayInFlight = false;
    QSize initialDisplaySize;
    int initialDisplayScale = 1;
    if (connected) {
        // When an initial resize is already queued before connect, pipeline
        // session-status + initialDisplay right after TLS finishes while the
        // host's hello is already in flight. Callers without an initial size
        // wait for hello first so legacy capability probes stay exact.
        bool initialPending = false, initialFullScreen = false, initialAutoMaximize = false;
        {
            QMutexLocker lock(&m_Mutex);
            initialPending = m_PipelineInitial && m_Pending;
            initialDisplaySize = m_Size;
            initialDisplayScale = m_Scale;
            initialFullScreen = m_FullScreen;
            initialAutoMaximize = m_AutoMaximize;
        }
        const bool pipelined = initialPending && initialDisplaySize.isValid();
        if (pipelined) {
            QJsonObject query{{"type", DP_MESSAGE_SESSION_STATUS}, {"sessionTakeover", DP_SESSION_TAKEOVER_VERSION},
                              {"sessionTopology", DP_SESSION_TOPOLOGY_VERSION},
                              {"videoPause", DP_VIDEO_PAUSE_VERSION},
                              {"videoRate", DP_VIDEO_RATE_VERSION},
                              {"sessionLifecycle", DP_SESSION_LIFECYCLE_VERSION},
                              {"resumeToken", m_ResumeToken},
                              {"initialDisplay", QJsonObject{
                                  {"seq", 1},
                                  {"width", initialDisplaySize.width()},
                                  {"height", initialDisplaySize.height()},
                                  {"scale", initialDisplayScale},
                                  {"displayPolicy", m_Policy},
                                  {"autoMaximize", initialAutoMaximize},
                                  {"clientWindow", DP_CLIENT_WINDOW_VERSION},
                                  {"clientFullScreen", initialFullScreen},
                              }}};
            send(query);
        }

        const auto hello = receive();
        connected = hello["type"].toString() == "hello" && hello["meta"].toObject()["adaptiveDisplay"].toInt() == 1;
        { QMutexLocker lock(&m_Mutex); m_Lifecycle = hello["meta"].toObject()["sessionLifecycle"].toInt() == DP_SESSION_LIFECYCLE_VERSION; }
        videoPauseSupported = hello["meta"].toObject()["videoPause"].toInt() == DP_VIDEO_PAUSE_VERSION;
        { QMutexLocker lock(&m_Mutex); m_VideoPauseSupported = videoPauseSupported; }
        { QMutexLocker lock(&m_Mutex); m_RateSupported = hello["meta"].toObject()["videoRate"].toInt() == DP_VIDEO_RATE_VERSION; }
        windowSupported = hello["meta"].toObject()["clientWindow"].toInt() == DP_CLIENT_WINDOW_VERSION;
        policySupported = hello["meta"].toObject()["displayPolicy"].toInt() == DP_DISPLAY_POLICY_VERSION;
        autoMaximizeSupported = hello["meta"].toObject()["autoMaximize"].toInt() == DP_AUTO_MAXIMIZE_VERSION;
        const auto advertised=hello["meta"].toObject()["displayModes"].toArray();
        QVector<QSize> modes;
        if(advertised.size()<=96)for(const auto value:advertised) {
            const auto mode=value.toObject();const QSize size(mode["width"].toInt(),mode["height"].toInt());
            if(size!=boundedSize(size)||!size.isValid()){modes.clear();break;}
            if(!modes.contains(size))modes.append(size);
        }
        { QMutexLocker lock(&m_Mutex); m_Modes=modes; }
        const bool admission = hello["meta"].toObject()["sessionTakeover"].toInt() == DP_SESSION_TAKEOVER_VERSION;
        const bool topology = hello["meta"].toObject()["sessionTopology"].toInt() == DP_SESSION_TOPOLOGY_VERSION;
        if (hello["type"].toString() == "hello" && (!admission || !topology)) {
            QMutexLocker lock(&m_Mutex);
            if (m_TopologyError.isEmpty()) m_TopologyError = "topology-unsupported";
            m_Retryable = false;
            connected = false;
        }
        if (connected && admission) {
            if (!pipelined) {
                QJsonObject query{{"type", DP_MESSAGE_SESSION_STATUS}, {"sessionTakeover", DP_SESSION_TAKEOVER_VERSION},
                                  {"sessionTopology", DP_SESSION_TOPOLOGY_VERSION}};
                if (videoPauseSupported) query["videoPause"] = DP_VIDEO_PAUSE_VERSION;
                if ([&] { QMutexLocker lock(&m_Mutex); return m_RateSupported; }()) query["videoRate"] = DP_VIDEO_RATE_VERSION;
                if (m_Lifecycle) { query["sessionLifecycle"] = DP_SESSION_LIFECYCLE_VERSION; query["resumeToken"] = m_ResumeToken; }
                send(query);
            }
            auto state = receive();
            bool admitted = state["type"].toString() == DP_MESSAGE_SESSION_STATE && state["admitted"].toBool();
            if (!admitted && state["type"].toString() == DP_MESSAGE_SESSION_STATE && state["busy"].toBool()) {
                if (!m_AllowTakeover || state["challenge"].toString().isEmpty()) {
                    // Automatic recovery must never prompt, take over, or retry
                    // against another client's active session on the host.
                    state["code"] = "busy";
                } else {
                    QElapsedTimer confirmation; confirmation.start();
                    QMutexLocker lock(&m_Mutex); m_ConfirmationNeeded = true; m_Wake.wakeAll();
                    while (!m_ConfirmationReady && !isInterruptionRequested() && confirmation.elapsed() < DP_SESSION_CONFIRMATION_TTL_MS)
                        m_Wake.wait(&m_Mutex, 100);
                    const bool confirmed = m_ConfirmationReady && m_Confirmed && confirmation.elapsed() < DP_SESSION_CONFIRMATION_TTL_MS;
                    const bool declined = m_ConfirmationReady;
                    lock.unlock();
                    if (confirmed) {
                        send({{"type", DP_MESSAGE_SESSION_TAKEOVER}, {"challenge", state["challenge"]}});
                        const auto result = receive(25000);
                        state = result;
                        admitted = result["type"].toString() == DP_MESSAGE_SESSION_RESULT && result["admitted"].toBool();
                    } else {
                        // A declined takeover is cancellation, not authorization failure.
                        state["code"] = declined ? "cancelled" : "timeout";
                    }
                }
            }
            { QMutexLocker lock(&m_Mutex);
              if (admitted && m_Lifecycle) m_ResumeToken = state["resumeToken"].toString();
              // A supervisor may still be rebuilding capture during a bounded
              // retry. Only an authenticated unavailable response is transient;
              // denials, takeover prompts and malformed replies stay terminal.
              if (!admitted && !state.isEmpty() &&
                  !(state["type"].toString() == DP_MESSAGE_SESSION_RESULT &&
                    state["code"].toString() == "unavailable" && !m_ResumeToken.isEmpty()))
                  m_Retryable = false;
              if (!admitted && m_TopologyError != "cancelled") m_TopologyError = state.value("code").toString(state.value("busy").toBool() ? "busy" : "unavailable");
            }
            if (admitted) sessionAdmitted = true;
            if (admitted && initialPending && state["initialDisplayStarted"].toBool()) {
                initialDisplayInFlight = true;
            }
            connected = connected && admitted;
        }
        if (connected && !policySupported && !m_PolicyExplicit && m_Policy == DP_CATALOG_POLICY_DEFAULT) {
            m_Policy = DP_DISPLAY_PRIMARY_MIRROR;
        }
        if (connected && (!DPDisplayPolicyValid(m_Policy) || (!policySupported && m_Policy != DP_DISPLAY_PRIMARY_MIRROR))) {
            QMutexLocker lock(&m_Mutex); m_TopologyError = "policy-unsupported";
            connected = false;
            qWarning() << "The host does not support the selected virtual screen policy";
        }
    }
    int sequence = initialDisplayInFlight ? 1 : 0, videoSequence = 0, rateSequence = 0, rateSent = 0;
    bool rateSaverSent = false, rateGameSent = false;
    quint64 rateGenerationSent = 0;
    bool videoPaused = false;
    QElapsedTimer heartbeat; heartbeat.start();
    QElapsedTimer resizeRetry;
    constexpr int ResizeRetryMs = 3000, ResizeRetryIntervalMs = 300;
    while (connected && !isInterruptionRequested()) {
        QSize size; int scale; bool pending, fullScreen, autoMaximize;
        { QMutexLocker lock(&m_Mutex); pending = m_Pending; size = m_Size; scale = m_Scale; fullScreen = m_FullScreen; autoMaximize = m_AutoMaximize; }
        if (pending) {
            if (initialDisplayInFlight) {
                initialDisplayInFlight = false;
                size = initialDisplaySize;
                scale = initialDisplayScale;
            } else {
                size=selectedSize(size);scale=selectedScale(scale);
                QJsonObject request{{"type", DP_MESSAGE_DISPLAY_RESIZE}, {"seq", ++sequence}, {"width", size.width()}, {"height", size.height()}, {"scale", scale}};
                if (policySupported) request["displayPolicy"] = m_Policy;
                if (autoMaximizeSupported) request["autoMaximize"] = autoMaximize;
                if (windowSupported) { request["clientWindow"] = DP_CLIENT_WINDOW_VERSION; request["clientFullScreen"] = fullScreen; }
                send(request);
            }
            auto reply = receive();
            connected = reply.value("type").toString() == DP_MESSAGE_DISPLAY_RESULT &&
                dp_display_result_valid(sequence, reply.value("seq").toInt(),
                    {size.width(), size.height(), scale}, reply.value("width").toInt(),
                    reply.value("height").toInt(), reply.contains("error"));
            // Older hosts combine invalid-size and busy refusals in this exact
            // reply. Our size and policy have already been validated. Retry that
            // refusal only; helper failures, policy errors and malformed replies
            // remain terminal. Keep the authenticated control lease throughout.
            const bool refused = reply.value("type").toString() == DP_MESSAGE_DISPLAY_RESULT &&
                reply.value("seq").toInt() == sequence &&
                reply.value("error").toString() == "Display size is invalid or the display is busy";
            if (refused && !resizeRetry.isValid()) resizeRetry.start();
            if (!connected && refused && resizeRetry.elapsed() < ResizeRetryMs && !isInterruptionRequested()) {
                qWarning() << "Adaptive display is busy; retrying the request";
                QElapsedTimer interval; interval.start();
                QMutexLocker lock(&m_Mutex);
                // Cancellation/release wakes this worker immediately. Other work
                // may wake it too, but must not turn the retry into a tight loop.
                while (!isInterruptionRequested() && interval.elapsed() < ResizeRetryIntervalMs &&
                       resizeRetry.elapsed() < ResizeRetryMs)
                    m_Wake.wait(&m_Mutex, qMax(1, qMin(ResizeRetryIntervalMs - int(interval.elapsed()),
                                                      ResizeRetryMs - int(resizeRetry.elapsed()))));
                if (!isInterruptionRequested() && resizeRetry.elapsed() < ResizeRetryMs) {
                    connected = socket.state() == QAbstractSocket::ConnectedState;
                    if (connected) {
                        heartbeat.restart();
                        continue;
                    }
                    reply = {}; // The peer disconnected during the retry interval.
                }
            }
            resizeRetry.invalidate();
            if (!connected) {
                QMutexLocker lock(&m_Mutex);
                if (m_TopologyError != "cancelled")
                    m_TopologyError = reply.isEmpty() ? "unavailable" : "display-failed";
                if (!reply.isEmpty()) m_Retryable = false;
            }
            if (!connected) qWarning() << "Adaptive display unavailable:" << reply.value("error").toString();
            { QMutexLocker lock(&m_Mutex); m_Warning = reply.value("warning").toString().left(512); m_Result = connected; if (connected) m_NegotiatedSize = size; m_Complete = true; m_Pending = false; m_Wake.wakeAll(); }
            heartbeat.restart();
        } else if (videoPauseSupported && [&] { QMutexLocker lock(&m_Mutex); return videoStateUnknown || m_VideoPaused != videoPaused; }()) {
            bool desired;
            { QMutexLocker lock(&m_Mutex); desired = m_VideoPaused; }
            send({{"type", DP_MESSAGE_VIDEO_STATE}, {"seq", ++videoSequence}, {"paused", desired}});
            const auto reply = receive(12000);
            connected = reply["type"].toString() == DP_MESSAGE_VIDEO_RESULT &&
                reply["paused"].isBool() &&
                dp_pause_result_valid(videoSequence, reply["seq"].toInt(), desired,
                                      reply["paused"].toBool(), reply.contains("error"));
            if (connected) {
                videoPaused = desired; videoStateUnknown = false;
                QMutexLocker lock(&m_Mutex);
                m_VideoPausedApplied = videoPaused;
                m_VideoStateUnknown = false;
                m_Wake.wakeAll();
            }
            // A lost acknowledgment leaves remote state uncertain. End control
            // rather than silently treating a paused server as a running one.
            if (!connected) { QMutexLocker lock(&m_Mutex); m_Retryable = false; }
            heartbeat.restart();
        } else if ([&] { QMutexLocker lock(&m_Mutex); return m_RateSupported && m_RateReady && m_RateCeiling > 0 &&
                (m_RateCeiling != rateSent || m_RateSaver != rateSaverSent || m_RateGame != rateGameSent || m_RateGeneration != rateGenerationSent); }()) {
            int desired; bool saver, game; quint64 generation;
            { QMutexLocker lock(&m_Mutex);
              // A new stream can begin between the pending check and this lock.
              if (!m_RateSupported || !m_RateReady || m_RateCeiling <= 0) continue;
              desired = m_RateCeiling; saver = m_RateSaver; game = m_RateGame; generation = m_RateGeneration;
            }
            QJsonObject rateMessage{{"type", DP_MESSAGE_VIDEO_RATE}, {"seq", ++rateSequence}, {"ceilingKbps", desired}, {"saver", saver}};
            if (game || rateGameSent) rateMessage["game"] = game;
            send(rateMessage);
            const auto reply = receive(12000);
            // Hosts predating the saver/game fields omit their echo; that is still applied.
            connected = reply["type"].toString() == DP_MESSAGE_VIDEO_RATE_RESULT &&
                reply["live"].isBool() && (!reply.contains("saver") || reply["saver"] == saver) &&
                (!reply.contains("game") || reply["game"] == game) &&
                dp_rate_result(rateSequence, reply["seq"].toInt(), desired,
                    reply["ceilingKbps"].toInt(), reply["live"].toBool(),
                    reply.contains("error")) != DP_RATE_ACK_TERMINATE;
            if (connected) {
                rateSent = desired; rateSaverSent = saver; rateGameSent = game; rateGenerationSent = generation;
                if (!reply["live"].toBool()) {
                    QMutexLocker lock(&m_Mutex);
                    // Keep the discovered fixed-backend result across the
                    // retained controller's reconnect; negotiate a real cap.
                    m_RateSupported = false;
                    m_RateFallback = true;
                }
            }
            // Same rule as video-state: an unacknowledged change is not applied.
            if (!connected) { QMutexLocker lock(&m_Mutex); m_Retryable = false; }
            heartbeat.restart();
        } else if (heartbeat.elapsed() >= 5000) {
            send({{"type", DP_MESSAGE_DISPLAY_PING}});
            connected = receive()["type"].toString() == DP_MESSAGE_DISPLAY_PONG;
            heartbeat.restart();
        } else {
            // Read unsolicited termination promptly, including buffered TLS data
            // after EOF. Video teardown can precede the control-channel reason.
            if (socket.bytesAvailable() || socket.waitForReadyRead(25)) {
                const auto unsolicited = receive(150);
                connected = unsolicited.isEmpty() && socket.state() == QAbstractSocket::ConnectedState;
            } else connected = socket.state() == QAbstractSocket::ConnectedState;
        }
    }
    bool sendRelease = false;
    { QMutexLocker lock(&m_Mutex);
      sendRelease = m_Release && m_Lifecycle && sessionAdmitted && !m_TakenOver;
    }
    if (sendRelease && socket.state() == QAbstractSocket::ConnectedState) {
        send({{"type", DP_MESSAGE_SESSION_RELEASE}});
        socket.waitForBytesWritten(250);
        socket.disconnectFromHost();
        if (socket.state() != QAbstractSocket::UnconnectedState) socket.waitForDisconnected(250);
    }
    socket.abort();
    QMutexLocker lock(&m_Mutex); m_Failed = true; m_Wake.wakeAll();
}
