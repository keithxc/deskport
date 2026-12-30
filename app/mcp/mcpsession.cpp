#include "mcpsession.h"

#include "backend/identitymanager.h"
#include "backend/inputtestprofile.h"
#include "backend/peerstore.h"
#include "cli/connectkey.h"
#include "path.h"
#include "terminal/termkeymap.h"

#include <Limelight.h>

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
#include <QSslCertificate>
#include <QThread>
#include <QtGlobal>
#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

namespace DeskPortMcp {
namespace {

QString defaultClientName() {
    const QString host = QHostInfo::localHostName().trimmed();
    return host.isEmpty() ? QStringLiteral("DeskPort MCP") : host;
}

QStringList collectAddresses(const QJsonObject& rec) {
    QStringList out;
    auto add = [&](const QString& raw) {
        const QString trimmed = raw.trimmed();
        if (!trimmed.isEmpty() && !out.contains(trimmed, Qt::CaseInsensitive)) out.append(trimmed);
    };
    add(rec.value(QStringLiteral("address")).toString());
    add(rec.value(QStringLiteral("requestedAddress")).toString());
    const QJsonArray arr = rec.value(QStringLiteral("addresses")).toArray();
    for (const QJsonValue& v : arr) add(v.toString());
    return out;
}

struct ScopeGuard {
    std::function<void()> fn;
    ~ScopeGuard() { if (fn) fn(); }
};

} // namespace

LiveMcpBackend::LiveMcpBackend() {
    m_Preview.setViewerCallback([this](int viewers) { onPreviewViewersChanged(viewers); });
}

LiveMcpBackend::~LiveMcpBackend() {
    QString ignored;
    disconnectSession(&ignored);
    m_Preview.stop();
}

BackendCapabilities LiveMcpBackend::capabilities() const {
    BackendCapabilities caps;
    caps.remoteControl = true;
    caps.localControl = false;
    caps.webPreview = true;
    caps.touchAndPen = true;
    caps.onDemandCapture = true;
    return caps;
}

bool LiveMcpBackend::ensureIdentity(QString* error) {
    if (!m_PathsReady) {
        const QString profile = InputTestProfile::root();
        if (!profile.isEmpty()) {
            Path::initialize(true);
        } else if (QFile::exists(QDir::currentPath() + QStringLiteral("/portable.dat"))) {
            QSettings::setDefaultFormat(QSettings::IniFormat);
            QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath());
            QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, QDir::currentPath());
            Path::initialize(true);
        } else {
            Path::initialize(false);
        }
        m_PathsReady = true;
    }
    if (m_ClientCert.isEmpty() || m_ClientKey.isEmpty()) {
        auto* idMgr = IdentityManager::get();
        m_ClientCert = idMgr->getCertificate();
        m_ClientKey = idMgr->getPrivateKey();
    }
    if (m_ClientCert.isEmpty() || m_ClientKey.isEmpty()) {
        if (error) *error = QStringLiteral("Could not load local DeskPort TLS identity.");
        return false;
    }
    return true;
}

bool LiveMcpBackend::ensureConnected(QString* error) const {
    if (!m_Connected.load() || !m_Media) {
        if (error) *error = QStringLiteral("Not connected. Call deskport_connect first.");
        return false;
    }
    if (m_Media->terminatedCode.load() != 0) {
        if (error) *error = QStringLiteral("Remote session terminated (code %1). Reconnect with deskport_connect.")
                                .arg(m_Media->terminatedCode.load());
        return false;
    }
    std::lock_guard<std::mutex> lock(m_PauseMutex);
    if (m_Adaptive && m_Adaptive->wasTakenOver(0)) {
        if (error) *error = QStringLiteral("Session was taken over by another DeskPort client.");
        return false;
    }
    return true;
}

bool LiveMcpBackend::shouldPauseWhenIdle() const {
    return StreamMode(m_StreamModeInt.load()) == StreamMode::OnDemand &&
           m_PreviewViewers.load() == 0;
}

void LiveMcpBackend::applyIdlePauseState(bool syncWait) {
    std::lock_guard<std::mutex> lock(m_PauseMutex);
    if (!m_Connected.load() || !m_Adaptive || !m_Adaptive->videoPauseSupported()) return;
    const bool wantPaused = shouldPauseWhenIdle();
    if (syncWait) {
        m_Adaptive->setVideoPausedSync(wantPaused, 2500);
    } else {
        m_Adaptive->setVideoPaused(wantPaused);
    }
}

void LiveMcpBackend::onPreviewViewersChanged(int viewers) {
    m_PreviewViewers.store(viewers);
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (m_Connected.load() && m_Adaptive && m_Adaptive->videoPauseSupported()) {
            if (viewers > 0) {
                m_Adaptive->setVideoPaused(false);
            } else if (StreamMode(m_StreamModeInt.load()) == StreamMode::OnDemand &&
                       !m_ScreenshotInFlight.load()) {
                m_Adaptive->setVideoPaused(true);
            }
        }
    }
    m_Preview.updateSessionMeta(status());
}

void LiveMcpBackend::attachPreviewFrameObserver() {
    if (!m_Media) return;
    std::lock_guard<std::mutex> lock(m_Media->observerMutex);
    m_Media->frameObserver = [this](const uint8_t* rgb24, int w, int h, uint64_t gen, bool isKey) {
        m_Preview.pushFrameRgb24(rgb24, w, h, gen, isKey);
    };
}

void LiveMcpBackend::startKeepAwakeThread() {
    stopKeepAwakeThread();
    if (!m_KeepAwake.load() || m_KeepAwakeIntervalSec.load() <= 0) return;
    {
        std::lock_guard<std::mutex> lock(m_KeepAwakeMutex);
        m_KeepAwakeStop = false;
    }
    m_LastInputMs.store(QDateTime::currentMSecsSinceEpoch());
    m_KeepAwakeThread = std::thread([this] {
        while (true) {
            {
                std::unique_lock<std::mutex> lock(m_KeepAwakeMutex);
                if (m_KeepAwakeCv.wait_for(lock, std::chrono::seconds(1), [this] { return m_KeepAwakeStop; })) {
                    break;
                }
            }
            if (!m_Connected.load() || !m_KeepAwake.load()) continue;
            if (!m_Media || m_Media->terminatedCode.load() != 0) continue;
            const int intervalSec = m_KeepAwakeIntervalSec.load();
            if (intervalSec <= 0) continue;
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            if (nowMs - m_LastInputMs.load() < qint64(intervalSec) * 1000) continue;
            // Harmless net-zero relative pointer wiggle (same pattern as Limelight Connection.c):
            // resets macOS/Linux/Windows display idle timers without triggering keys, focus changes,
            // Windows Sticky Keys, or IDE shortcuts.
            std::lock_guard<std::mutex> inputLock(m_InputMutex);
            if (!m_Connected.load() || !m_Media || m_Media->terminatedCode.load() != 0) continue;
            LiSendMouseMoveEvent(1, 0);
            QThread::msleep(10);
            LiSendMouseMoveEvent(-1, 0);
            m_LastInputMs.store(QDateTime::currentMSecsSinceEpoch());
        }
    });
}

void LiveMcpBackend::stopKeepAwakeThread() {
    {
        std::lock_guard<std::mutex> lock(m_KeepAwakeMutex);
        m_KeepAwakeStop = true;
    }
    m_KeepAwakeCv.notify_all();
    if (m_KeepAwakeThread.joinable()) {
        m_KeepAwakeThread.join();
    }
}

void LiveMcpBackend::markInputActivity(const QString& kind, const QString& label,
                                       int x, int y, int x2, int y2) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    m_LastInputMs.store(nowMs);
    PreviewActionEvent ev;
    ev.kind = kind;
    ev.label = label;
    ev.x = x;
    ev.y = y;
    ev.x2 = x2;
    ev.y2 = y2;
    ev.streamWidth = (m_Media && m_Media->streamWidth.load() > 0) ? m_Media->streamWidth.load() : m_LastW;
    ev.streamHeight = (m_Media && m_Media->streamHeight.load() > 0) ? m_Media->streamHeight.load() : m_LastH;
    ev.timestampMs = nowMs;
    m_Preview.recordAction(ev);
}

bool LiveMcpBackend::isRemoteMacOs() const {
    const QString os = m_HostOs.toLower();
    return os.contains(QStringLiteral("macos")) ||
           os.contains(QStringLiteral("mac os")) ||
           os.contains(QStringLiteral("os x")) ||
           os.contains(QStringLiteral("darwin"));
}

bool LiveMcpBackend::listHosts(std::vector<SavedHostSummary>* out, QString* error) {
    if (out) out->clear();
    const QString peersPath = DeskPortCli::defaultPeersPath();
    if (!QFile::exists(peersPath)) return true;

    bool ok = false;
    const QJsonObject root = PeerStore::read(peersPath, &ok);
    if (!ok) {
        if (error) *error = QStringLiteral("Could not read saved DeskPort peers file.");
        return false;
    }
    const QJsonObject peers = root.value(QStringLiteral("peers")).toObject();
    for (auto it = peers.constBegin(); it != peers.constEnd(); ++it) {
        const QJsonObject rec = it.value().toObject();
        if (rec.value(QStringLiteral("role")).toString() == QStringLiteral("client")) continue;
        if (!rec.value(QStringLiteral("ready")).toBool() || !rec.value(QStringLiteral("granted")).toBool()) continue;
        SavedHostSummary item;
        item.name = rec.value(QStringLiteral("name")).toString();
        item.hostId = rec.value(QStringLiteral("hostId")).toString();
        item.os = rec.value(QStringLiteral("os")).toString();
        item.addresses = collectAddresses(rec);
        item.bindingPort = quint16(rec.value(QStringLiteral("bindingPort")).toInt(48991));
        item.hostPort = quint16(rec.value(QStringLiteral("hostPort")).toInt(0));
        if (out) out->push_back(std::move(item));
    }
    return true;
}

SessionStatus LiveMcpBackend::status() const {
    SessionStatus st;
    st.connected = m_Connected.load() && m_Media && m_Media->terminatedCode.load() == 0;
    st.targetKind = QStringLiteral("remote");
    st.preview = m_Preview.status();
    if (!m_Connected.load() && m_Host.name.isEmpty()) return st;

    st.hostName = m_Host.name;
    st.hostId = m_Host.hostId;
    st.hostOs = m_HostOs;
    st.address = m_Host.address;
    st.scale = m_Scale;
    st.targetFps = m_TargetFps;
    st.dataSaver = m_DataSaver;
    st.displayPolicy = displayPolicyToString(m_DisplayPolicy);
    st.streamMode = streamModeToString(StreamMode(m_StreamModeInt.load()));
    st.keepAwake = m_KeepAwake.load();
    st.keepAwakeIntervalSec = m_KeepAwakeIntervalSec.load();
    if (m_Media) {
        st.streamWidth = m_Media->streamWidth.load();
        st.streamHeight = m_Media->streamHeight.load();
        st.decodedFrames = m_Media->decodedFrames.load();
        st.keyFramesDecoded = m_Media->keyFramesDecoded.load();
        st.droppedCorruptFrames = m_Media->droppedCorruptFrames.load();
        st.terminatedCode = m_Media->terminatedCode.load();
    }
    if (st.connected) {
        st.penTouchSupported = (LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) != 0;
    }
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (m_Adaptive) {
            st.videoPauseSupported = m_Adaptive->videoPauseSupported();
            st.videoPaused = m_Adaptive->videoPaused();
            const QVector<QSize> modes = m_Adaptive->displayModes();
            st.displayModes.reserve(size_t(modes.size()));
            for (const QSize& m : modes) {
                st.displayModes.push_back(DisplayModeSpec{m.width(), m.height()});
            }
        }
    }
    st.clipboardReady = m_Clipboard && m_Clipboard->ready();
    return st;
}

bool LiveMcpBackend::connectSession(const ConnectParams& params, SessionStatus* out, QString* error) {
    if (isLocalTargetSpec(params.target)) {
        if (error) {
            *error = QStringLiteral("Local machine control is disabled by policy. DeskPort MCP targets remote hosts, VMs, and VPS instances.");
        }
        return false;
    }
    if (m_Connected.load()) {
        QString ignored;
        disconnectSession(&ignored);
    }
    if (!ensureIdentity(error)) return false;

    const QString peersPath = DeskPortCli::defaultPeersPath();
    DeskPortCli::ResolvedHost host;
    if (DeskPortCli::looksLikeConnectKey(params.target)) {
        DeskPortCli::ConnectKey key = DeskPortCli::parseConnectKey(params.target, error);
        if (!key.valid()) return false;
        if (!DeskPortCli::tryReuseBoundHostForKey(key, m_ClientCert, m_ClientKey, peersPath, &host)) {
            if (!DeskPortCli::redeemInvite(key, m_ClientCert, m_ClientKey, defaultClientName(), peersPath, &host, error)) {
                return false;
            }
            QString ignoredSaveErr;
            DeskPortCli::persistResolvedPeer(host, peersPath, QString(), &ignoredSaveErr);
        }
    } else {
        if (!DeskPortCli::resolveSavedHost(params.target, m_ClientCert, m_ClientKey, peersPath, &host, error)) {
            return false;
        }
    }

    const int scale = (params.scale == 2) ? 2 : 1;
    QSize negotiatedSize = AdaptiveDisplay::boundedSize(QSize(params.width, params.height));
    std::unique_ptr<AdaptiveDisplay> adaptive;
    if (!host.bindingCertPem.isEmpty()) {
        adaptive.reset(new AdaptiveDisplay(
            host.address, host.bindingPort, QSslCertificate(host.bindingCertPem),
            m_ClientCert, m_ClientKey, int(params.displayPolicy), {}, params.displayPolicyExplicit, false,
            {}, 1, false, params.allowTakeover));
        bool sawTakeover = false;
        const bool ok = adaptive->resize(negotiatedSize, scale, {}, [&] {
            sawTakeover = true;
            return params.allowTakeover;
        });
        if (!ok && adaptive->admissionRequired() && adaptive->failed()) {
            const QString topo = adaptive->topologyError();
            adaptive.reset();
            if (error) {
                if (sawTakeover && !params.allowTakeover) {
                    *error = QStringLiteral("Another client currently controls this host (pass allow_takeover=true to replace it).");
                } else if (topo.isEmpty()) {
                    *error = QStringLiteral("Host session admission failed or host is busy.");
                } else {
                    *error = QStringLiteral("Host session admission failed (%1).").arg(topo);
                }
            }
            return false;
        }
        if (ok && !adaptive->negotiatedSize().isEmpty()) {
            negotiatedSize = adaptive->negotiatedSize();
        }
    }

    DeskPortTerm::ServerSnapshot snap;
    if (!DeskPortTerm::queryServerWithRetry(host, params.appName, &snap, error)) {
        if (adaptive) adaptive->release();
        return false;
    }

    auto media = std::make_unique<DeskPortTerm::TerminalMediaState>();
    const int fps = qBound(5, params.fps, 30);
    media->audioWanted = false;
    media->matchStreamDimensions.store(true);
    media->requireCleanKeyFrame.store(true);
    media->bypassFrameInterval.store(true);
    media->minFrameIntervalMs.store(1000 / fps);
    media->targetRenderW.store(negotiatedSize.width());
    media->targetRenderH.store(negotiatedSize.height());

    const bool liveRate = adaptive && adaptive->liveRateSupported();
    int streamKbps = 0;
    int rateCapKbps = 0;
    DeskPortTerm::computeTerminalRatePlan(negotiatedSize.width(), negotiatedSize.height(), fps,
                                          params.dataSaver, liveRate, &streamKbps, &rateCapKbps);
    if (adaptive) adaptive->beginRateStream(rateCapKbps, params.dataSaver);

    bool hostSessionSettings = true;
    if (!DeskPortTerm::startTerminalMedia(media.get(), host, snap,
                                          negotiatedSize.width(), negotiatedSize.height(),
                                          fps, false /* enableAudio */, params.dataSaver,
                                          liveRate, snap.currentGameId != 0,
                                          &hostSessionSettings, error)) {
        if (adaptive) adaptive->release();
        return false;
    }
    if (adaptive) adaptive->markRateStreamReady();

    m_Host = std::move(host);
    m_HostOs = m_Host.peerRecord.value(QStringLiteral("os")).toString();
    m_Snap = std::move(snap);
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        m_Adaptive = std::move(adaptive);
    }
    m_Media = std::move(media);
    m_TargetFps = fps;
    m_Scale = scale;
    m_DataSaver = params.dataSaver;
    m_DisplayPolicy = params.displayPolicy;
    m_DisplayPolicyExplicit = params.displayPolicyExplicit;
    m_StreamModeInt.store(int(params.streamMode));
    m_KeepAwake.store(params.keepAwake);
    m_KeepAwakeIntervalSec.store(qBound(10, params.keepAwakeIntervalSec, 300));
    m_LastRgb.clear();
    m_LastW = 0;
    m_LastH = 0;
    m_LastGeneration = 0;
    m_LastIsKeyFrame = false;
    m_LastDecodedCount = 0;
    m_ClipSeq = 0;
    m_ClipRev = 0;
    m_Connected.store(true);

    attachPreviewFrameObserver();

    // Wait for the initial clean IDR keyframe (never pause before receiving one, per VIDEO_PAUSE.md).
    waitForCleanFrame(3500, 0, true);
    m_Media->bypassFrameInterval.store(false);

    // If on_demand mode is active and nobody is currently watching the Web preview,
    // pause the host encoder right away so idle VM CPU/GPU load drops to ~0.
    applyIdlePauseState(true);
    startKeepAwakeThread();

    const SessionStatus st = status();
    m_Preview.updateSessionMeta(st);
    if (out) *out = st;
    return true;
}

bool LiveMcpBackend::disconnectSession(QString* /*error*/) {
    stopKeepAwakeThread();
    std::unique_ptr<AdaptiveDisplay> adaptive;
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        adaptive = std::move(m_Adaptive);
    }
    if (!m_Connected.load() && !m_Media && !adaptive && !m_Clipboard) return true;

    const bool clean = m_Media && m_Media->terminatedCode.load() == 0 &&
                       !(adaptive && adaptive->wasTakenOver(0));
    if (m_Connected.load() && clean) {
        std::lock_guard<std::mutex> inputLock(m_InputMutex);
        for (const short vk : std::as_const(m_HeldKeys)) {
            LiSendKeyboardEvent2(short(0x8000 | vk), KEY_ACTION_UP, 0, 0);
        }
        m_HeldKeys.clear();
        sendModifiers(MODIFIER_SHIFT | MODIFIER_CTRL | MODIFIER_ALT | MODIFIER_META, false);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_LEFT);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_RIGHT);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_MIDDLE);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_X1);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_X2);
        if (LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) {
            LiSendTouchEvent(LI_TOUCH_EVENT_CANCEL_ALL, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN);
            LiSendPenEvent(LI_TOUCH_EVENT_CANCEL, LI_TOOL_TYPE_UNKNOWN, 0,
                           0.0f, 0.0f, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
        }
    }

    m_Connected.store(false);
    m_Clipboard.reset();
    if (m_Media) {
        {
            std::lock_guard<std::mutex> lock(m_Media->observerMutex);
            m_Media->frameObserver = nullptr;
        }
        DeskPortTerm::stopTerminalMedia();
        if (clean) DeskPortTerm::quitTerminalApp(m_Host, m_Snap);
        m_Media.reset();
    }
    if (adaptive) {
        adaptive->release();
        adaptive.reset();
    }
    m_LastRgb.clear();
    m_LastW = 0;
    m_LastH = 0;
    m_LastGeneration = 0;
    m_LastIsKeyFrame = false;
    m_LastDecodedCount = 0;
    m_Host = {};
    m_HostOs.clear();
    m_Snap = {};
    m_Preview.updateSessionMeta(status());
    return true;
}

bool LiveMcpBackend::resizeDisplay(const ResizeParams& params, SessionStatus* out, QString* error) {
    if (!ensureConnected(error)) return false;

    const QSize targetSize = AdaptiveDisplay::boundedSize(QSize(params.width, params.height));
    const int targetScale = (params.scale == 2) ? 2 : 1;
    if (!targetSize.isValid()) {
        if (error) *error = QStringLiteral("Invalid display size requested.");
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (!m_Adaptive || m_Adaptive->failed()) {
            if (error) *error = QStringLiteral("Adaptive display control is unavailable on this host.");
            return false;
        }
        if (m_Adaptive->videoPauseSupported() && m_Adaptive->videoPaused()) {
            m_Adaptive->setVideoPausedSync(false, 2500);
        }
    }

    stopKeepAwakeThread();
    {
        std::lock_guard<std::mutex> lock(m_Media->observerMutex);
        m_Media->frameObserver = nullptr;
    }
    DeskPortTerm::stopTerminalMedia();

    QSize negotiatedSize = targetSize;
    bool resizedOk = false;
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        resizedOk = m_Adaptive && m_Adaptive->resize(targetSize, targetScale);
        if (resizedOk && !m_Adaptive->negotiatedSize().isEmpty()) {
            negotiatedSize = m_Adaptive->negotiatedSize();
        }
    }
    if (!resizedOk) {
        if (error) *error = QStringLiteral("Remote host rejected display resize to %1x%2@%3x.")
                                .arg(targetSize.width()).arg(targetSize.height()).arg(targetScale);
        return false;
    }

    auto media = std::make_unique<DeskPortTerm::TerminalMediaState>();
    media->audioWanted = false;
    media->matchStreamDimensions.store(true);
    media->requireCleanKeyFrame.store(true);
    media->bypassFrameInterval.store(true);
    media->minFrameIntervalMs.store(1000 / m_TargetFps);
    media->targetRenderW.store(negotiatedSize.width());
    media->targetRenderH.store(negotiatedSize.height());

    bool liveRate = false;
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        liveRate = m_Adaptive && m_Adaptive->liveRateSupported();
    }
    int streamKbps = 0;
    int rateCapKbps = 0;
    DeskPortTerm::computeTerminalRatePlan(negotiatedSize.width(), negotiatedSize.height(), m_TargetFps,
                                          m_DataSaver, liveRate, &streamKbps, &rateCapKbps);
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (m_Adaptive) m_Adaptive->beginRateStream(rateCapKbps, m_DataSaver);
    }

    bool hostSessionSettings = true;
    if (!DeskPortTerm::startTerminalMedia(media.get(), m_Host, m_Snap,
                                          negotiatedSize.width(), negotiatedSize.height(),
                                          m_TargetFps, false, m_DataSaver,
                                          liveRate, true /* resume */,
                                          &hostSessionSettings, error)) {
        m_Connected.store(false);
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (m_Adaptive) m_Adaptive->markRateStreamReady();
    }

    m_Media = std::move(media);
    m_Scale = targetScale;
    m_LastRgb.clear();
    m_LastW = 0;
    m_LastH = 0;
    m_LastGeneration = 0;
    m_LastIsKeyFrame = false;

    attachPreviewFrameObserver();
    waitForCleanFrame(3500, 0, true);
    m_Media->bypassFrameInterval.store(false);
    applyIdlePauseState(true);
    startKeepAwakeThread();

    const SessionStatus st = status();
    m_Preview.updateSessionMeta(st);
    if (out) *out = st;
    return true;
}

bool LiveMcpBackend::setStreamMode(const StreamModeParams& params, SessionStatus* out, QString* error) {
    if (!ensureConnected(error)) return false;
    if (params.mode.has_value()) {
        m_StreamModeInt.store(int(*params.mode));
    }
    if (params.fps.has_value()) {
        m_TargetFps = qBound(5, *params.fps, 30);
        if (m_Media) m_Media->minFrameIntervalMs.store(1000 / m_TargetFps);
    }
    bool keepAwakeChanged = false;
    if (params.keepAwake.has_value()) {
        m_KeepAwake.store(*params.keepAwake);
        keepAwakeChanged = true;
    }
    if (params.keepAwakeIntervalSec.has_value()) {
        m_KeepAwakeIntervalSec.store(qBound(10, *params.keepAwakeIntervalSec, 300));
        keepAwakeChanged = true;
    }
    if (keepAwakeChanged) {
        if (m_KeepAwake.load()) startKeepAwakeThread();
        else stopKeepAwakeThread();
    }
    applyIdlePauseState(true);

    const SessionStatus st = status();
    m_Preview.updateSessionMeta(st);
    if (out) *out = st;
    return true;
}

bool LiveMcpBackend::previewControl(const QString& action, quint16 port, PreviewStatus* out, QString* error) {
    if (action == QStringLiteral("start")) {
        if (!m_Preview.start(port, out, error)) return false;
        m_Preview.updateSessionMeta(status());
        if (!m_LastRgb.empty() && m_LastW > 0 && m_LastH > 0) {
            m_Preview.pushFrameRgb24(m_LastRgb.data(), m_LastW, m_LastH, m_LastGeneration, true);
        }
        return true;
    }
    if (action == QStringLiteral("stop")) {
        m_Preview.stop();
        if (out) *out = m_Preview.status();
        return true;
    }
    if (out) *out = m_Preview.status();
    return true;
}

bool LiveMcpBackend::drainMailboxIfReady() {
    if (!m_Media) return false;
    std::lock_guard<std::mutex> lock(m_Media->mailbox.mutex);
    if (!m_Media->mailbox.ready || m_Media->mailbox.rgb24.empty() || m_Media->mailbox.corrupt) return false;
    m_LastRgb.swap(m_Media->mailbox.rgb24);
    m_LastW = m_Media->mailbox.width;
    m_LastH = m_Media->mailbox.height;
    m_LastGeneration = m_Media->mailbox.generation;
    m_LastIsKeyFrame = m_Media->mailbox.isKeyFrame;
    m_Media->mailbox.ready = false;
    m_LastDecodedCount = m_Media->decodedFrames.load();
    return true;
}

bool LiveMcpBackend::waitForCleanFrame(int timeoutMs, uint64_t afterGeneration, bool requireKeyFrame) {
    if (!m_Media) return false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(1, timeoutMs));
    std::unique_lock<std::mutex> lock(m_Media->mailbox.mutex);
    auto satisfied = [&] {
        return m_Media->mailbox.ready &&
               !m_Media->mailbox.rgb24.empty() &&
               !m_Media->mailbox.corrupt &&
               m_Media->mailbox.generation > afterGeneration &&
               (!requireKeyFrame || m_Media->mailbox.isKeyFrame);
    };
    while (!satisfied() && m_Media->terminatedCode.load() == 0) {
        if (m_Media->mailbox.cv.wait_until(lock, deadline) == std::cv_status::timeout) break;
    }
    if (satisfied()) {
        m_LastRgb.swap(m_Media->mailbox.rgb24);
        m_LastW = m_Media->mailbox.width;
        m_LastH = m_Media->mailbox.height;
        m_LastGeneration = m_Media->mailbox.generation;
        m_LastIsKeyFrame = m_Media->mailbox.isKeyFrame;
        m_Media->mailbox.ready = false;
        m_LastDecodedCount = m_Media->decodedFrames.load();
        return true;
    }
    return false;
}

bool LiveMcpBackend::grabFreshFrame(int timeoutMs, bool fresh, bool keepUnpaused, QString* error) {
    if (!m_Media) return false;

    uint64_t beforeGen = m_LastGeneration;
    {
        std::lock_guard<std::mutex> lock(m_Media->mailbox.mutex);
        beforeGen = std::max(beforeGen, m_Media->mailbox.generation);
        if (fresh) {
            // Discard any stale pre-action queued frame so we only accept a newly decoded frame.
            m_Media->mailbox.ready = false;
        }
    }

    bool pausedSupported = false;
    bool wasPaused = false;
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (m_Adaptive && m_Adaptive->videoPauseSupported()) {
            pausedSupported = true;
            wasPaused = m_Adaptive->videoPaused();
        }
    }

    if (wasPaused && (fresh || m_LastRgb.empty())) {
        // On-demand keyframe capture: require a clean IDR frame after host resume.
        // Never allow a broken P-frame to enter the screenshot buffer.
        m_Media->requireCleanKeyFrame.store(true);
        m_Media->bypassFrameInterval.store(true);
        bool resumed = false;
        {
            std::lock_guard<std::mutex> lock(m_PauseMutex);
            resumed = m_Adaptive && m_Adaptive->setVideoPausedSync(false, qMin(timeoutMs, 3000));
        }
        bool gotFrame = false;
        if (resumed) {
            const int firstBudget = qMax(300, timeoutMs * 2 / 3);
            gotFrame = waitForCleanFrame(firstBudget, beforeGen, true);
            if (!gotFrame && m_Media->terminatedCode.load() == 0) {
                DeskPortTerm::requestTerminalIdr(m_Media.get());
                gotFrame = waitForCleanFrame(qMax(250, timeoutMs - firstBudget), beforeGen, true);
            }
        }
        m_Media->bypassFrameInterval.store(false);
        if (!keepUnpaused && shouldPauseWhenIdle()) {
            applyIdlePauseState(true);
        }
        if (gotFrame) return true;
        if (!m_LastRgb.empty() && !fresh) return true;
        if (error) *error = QStringLiteral("Timed out waiting for a clean IDR keyframe after resuming video.");
        return false;
    }

    if (!fresh) {
        drainMailboxIfReady();
        if (!m_LastRgb.empty()) return true;
    }

    m_Media->bypassFrameInterval.store(true);
    const bool gotFresh = waitForCleanFrame(qMin(timeoutMs, 450), beforeGen, m_LastRgb.empty());
    if (!gotFresh && (m_LastRgb.empty() || !pausedSupported)) {
        // On static desktops in continuous mode, request a clean IDR if we still have no frame.
        if (m_LastRgb.empty()) {
            DeskPortTerm::requestTerminalIdr(m_Media.get());
            waitForCleanFrame(qMax(250, timeoutMs - 450), beforeGen, true);
        }
    }
    m_Media->bypassFrameInterval.store(false);

    if (m_LastRgb.empty() || m_LastW <= 0 || m_LastH <= 0) {
        if (error) *error = QStringLiteral("Timed out waiting for a clean decoded video frame from the remote host.");
        return false;
    }
    return true;
}

bool LiveMcpBackend::screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) {
    if (!ensureConnected(error)) return false;

    m_ScreenshotInFlight.store(true);
    ScopeGuard flightGuard{[this] {
        m_ScreenshotInFlight.store(false);
        if (shouldPauseWhenIdle()) applyIdlePauseState(true);
        m_Preview.updateSessionMeta(status());
    }};

    if (params.waitMs > 0) {
        QThread::msleep(static_cast<unsigned long>(params.waitMs));
    }

    if (!grabFreshFrame(params.timeoutMs, params.fresh, /*keepUnpaused=*/true, error)) {
        return false;
    }

    bool wokeDisplay = false;
    int wakeAttempts = 0;
    bool isBlack = isMostlyBlackRgb24(m_LastRgb.data(), m_LastW, m_LastH);
    if (isBlack && params.wakeIfBlack) {
        const int sw = m_Media->streamWidth.load() > 0 ? m_Media->streamWidth.load() : m_LastW;
        const int sh = m_Media->streamHeight.load() > 0 ? m_Media->streamHeight.load() : m_LastH;

        // Stage 1: Harmless pointer nudge + center move (no keyboard side effects).
        {
            std::lock_guard<std::mutex> inputLock(m_InputMutex);
            LiSendMouseMoveEvent(2, 0);
            QThread::msleep(15);
            LiSendMouseMoveEvent(-2, 0);
            LiSendMousePositionEvent(short(sw / 2), short(sh / 2), short(sw), short(sh));
        }
        wokeDisplay = true;
        wakeAttempts = 1;
        QThread::msleep(380);
        uint64_t afterWake1 = m_LastGeneration;
        {
            std::lock_guard<std::mutex> lock(m_Media->mailbox.mutex);
            afterWake1 = std::max(afterWake1, m_Media->mailbox.generation);
            m_Media->mailbox.ready = false;
        }
        m_Media->bypassFrameInterval.store(true);
        DeskPortTerm::requestTerminalIdr(m_Media.get());
        waitForCleanFrame(1800, afterWake1, true);
        m_Media->bypassFrameInterval.store(false);
        isBlack = isMostlyBlackRgb24(m_LastRgb.data(), m_LastW, m_LastH);

        // Stage 2: Bare Left-Control tap (avoids Tab focus/whitespace side effects,
        // JetBrains double-Shift, Windows Sticky Keys, and Win/Meta Start menus).
        if (isBlack) {
            {
                std::lock_guard<std::mutex> inputLock(m_InputMutex);
                sendKeyTap(DeskPortTerm::kVkLControl, 0);
            }
            wakeAttempts = 2;
            QThread::msleep(420);
            uint64_t afterWake2 = m_LastGeneration;
            {
                std::lock_guard<std::mutex> lock(m_Media->mailbox.mutex);
                afterWake2 = std::max(afterWake2, m_Media->mailbox.generation);
                m_Media->mailbox.ready = false;
            }
            m_Media->bypassFrameInterval.store(true);
            DeskPortTerm::requestTerminalIdr(m_Media.get());
            waitForCleanFrame(1800, afterWake2, true);
            m_Media->bypassFrameInterval.store(false);
            isBlack = isMostlyBlackRgb24(m_LastRgb.data(), m_LastW, m_LastH);
        }
    }

    // Pause host encoder before local PNG/JPEG encoding so remote VM immediately idles.
    if (shouldPauseWhenIdle()) {
        applyIdlePauseState(true);
    }

    m_Preview.pushFrameRgb24(m_LastRgb.data(), m_LastW, m_LastH, m_LastGeneration, true);

    QByteArray encoded;
    int imgW = 0;
    int imgH = 0;
    int cropX = 0, cropY = 0, cropW = 0, cropH = 0;
    QString mime;
    if (!encodeRgb24Image(m_LastRgb.data(), m_LastW, m_LastH, params.maxWidth,
                          params.format, params.quality, &encoded, &imgW, &imgH, &mime, error,
                          params.region, &cropX, &cropY, &cropW, &cropH)) {
        return false;
    }

    QString savedPath;
    if (!params.savePath.isEmpty()) {
        QFileInfo fi(params.savePath);
        QDir().mkpath(fi.absolutePath());
        QFile f(params.savePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(encoded) != encoded.size()) {
            if (error) *error = QStringLiteral("Could not write screenshot to '%1'.").arg(params.savePath);
            return false;
        }
        savedPath = fi.absoluteFilePath();
    }

    bool pausedNow = false;
    {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        pausedNow = m_Adaptive && m_Adaptive->videoPaused();
    }

    if (out) {
        out->imageBytes = std::move(encoded);
        out->mimeType = mime;
        out->streamWidth = m_Media->streamWidth.load() > 0 ? m_Media->streamWidth.load() : m_LastW;
        out->streamHeight = m_Media->streamHeight.load() > 0 ? m_Media->streamHeight.load() : m_LastH;
        out->imageWidth = imgW;
        out->imageHeight = imgH;
        out->cropped = params.region.has_value();
        out->cropX = cropX;
        out->cropY = cropY;
        out->cropWidth = cropW;
        out->cropHeight = cropH;
        out->decodedFrames = m_Media->decodedFrames.load();
        out->isKeyFrame = m_LastIsKeyFrame;
        out->streamMode = streamModeToString(StreamMode(m_StreamModeInt.load()));
        out->videoPaused = pausedNow;
        out->wokeDisplay = wokeDisplay;
        out->wakeAttempts = wakeAttempts;
        out->isBlack = isBlack;
        if (isBlack) {
            out->hint = QStringLiteral(
                "Display remained black after %1 harmless wake attempt(s). The remote host/VM may be at a locked "
                "login screen, sleeping at OS power level, or have no active virtual output.").arg(wakeAttempts);
        }
        out->savedPath = savedPath;
    }
    return true;
}

bool LiveMcpBackend::waitScreen(const WaitParams& params, WaitResult* out, QString* error) {
    if (!ensureConnected(error)) return false;

    QElapsedTimer timer;
    timer.start();
    if (!params.waitForChange) {
        const int targetMs = qBound(50, params.ms, 10000);
        while (timer.elapsed() < targetMs) {
            if (m_Media->terminatedCode.load() != 0) {
                if (error) *error = QStringLiteral("Remote session terminated while waiting.");
                return false;
            }
            QThread::msleep(static_cast<unsigned long>(qMin<qint64>(50, targetMs - timer.elapsed())));
        }
        if (out) {
            out->waitedMs = int(timer.elapsed());
            out->changed = false;
            out->diffRatio = 0.0;
        }
        return true;
    }

    m_ScreenshotInFlight.store(true);
    ScopeGuard flightGuard{[this] {
        m_ScreenshotInFlight.store(false);
        if (shouldPauseWhenIdle()) applyIdlePauseState(true);
        m_Preview.updateSessionMeta(status());
    }};

    if (m_LastRgb.empty()) {
        if (!grabFreshFrame(2500, true, /*keepUnpaused=*/true, error)) return false;
    } else {
        std::lock_guard<std::mutex> lock(m_PauseMutex);
        if (m_Adaptive && m_Adaptive->videoPauseSupported() && m_Adaptive->videoPaused()) {
            m_Adaptive->setVideoPausedSync(false, 2000);
        }
    }

    const std::vector<uint8_t> baseline = m_LastRgb;
    const int baseW = m_LastW;
    const int baseH = m_LastH;
    const int timeoutMs = qBound(250, params.timeoutMs, 15000);
    const int pollMs = qBound(100, params.pollMs, 2000);
    double lastDiff = 0.0;
    bool changed = false;

    while (timer.elapsed() < timeoutMs) {
        if (m_Media->terminatedCode.load() != 0) {
            if (error) *error = QStringLiteral("Remote session terminated while waiting for screen change.");
            return false;
        }
        const uint64_t curGen = m_LastGeneration;
        m_Media->bypassFrameInterval.store(true);
        waitForCleanFrame(qMin<int>(pollMs, int(std::max<qint64>(50, timeoutMs - timer.elapsed()))), curGen, false);
        m_Media->bypassFrameInterval.store(false);
        if (m_LastW != baseW || m_LastH != baseH) {
            changed = true;
            lastDiff = 1.0;
            break;
        }
        if (!m_LastRgb.empty() && m_LastRgb.size() == baseline.size()) {
            lastDiff = computeRgb24DiffRatio(baseline.data(), m_LastRgb.data(), baseW, baseH);
            if (lastDiff >= params.changeThreshold) {
                changed = true;
                break;
            }
        }
    }

    if (out) {
        out->waitedMs = int(timer.elapsed());
        out->changed = changed;
        out->diffRatio = lastDiff;
    }
    return true;
}

} // namespace DeskPortMcp
