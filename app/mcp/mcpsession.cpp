#include "mcpsession.h"

#include "backend/identitymanager.h"
#include "backend/inputtestprofile.h"
#include "backend/peerstore.h"
#include "cli/connectkey.h"
#include "path.h"
#include "terminal/termkeymap.h"

#include <Limelight.h>

#include <QDir>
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
#include <mutex>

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

} // namespace

LiveMcpBackend::LiveMcpBackend() = default;

LiveMcpBackend::~LiveMcpBackend() {
    QString ignored;
    disconnectSession(&ignored);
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
    if (!m_Connected || !m_Media) {
        if (error) *error = QStringLiteral("Not connected. Call deskport_connect first.");
        return false;
    }
    if (m_Media->terminatedCode.load() != 0) {
        if (error) *error = QStringLiteral("Remote session terminated (code %1). Reconnect with deskport_connect.")
                                .arg(m_Media->terminatedCode.load());
        return false;
    }
    if (m_Adaptive && m_Adaptive->wasTakenOver(0)) {
        if (error) *error = QStringLiteral("Session was taken over by another DeskPort client.");
        return false;
    }
    return true;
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
        item.addresses = collectAddresses(rec);
        item.bindingPort = quint16(rec.value(QStringLiteral("bindingPort")).toInt(48991));
        item.hostPort = quint16(rec.value(QStringLiteral("hostPort")).toInt(0));
        if (out) out->push_back(std::move(item));
    }
    return true;
}

SessionStatus LiveMcpBackend::status() const {
    SessionStatus st;
    st.connected = m_Connected && m_Media && m_Media->terminatedCode.load() == 0;
    if (!m_Connected && m_Host.name.isEmpty()) return st;
    st.hostName = m_Host.name;
    st.hostId = m_Host.hostId;
    st.address = m_Host.address;
    st.targetFps = m_TargetFps;
    st.dataSaver = m_DataSaver;
    if (m_Media) {
        st.streamWidth = m_Media->streamWidth.load();
        st.streamHeight = m_Media->streamHeight.load();
        st.decodedFrames = m_Media->decodedFrames.load();
        st.terminatedCode = m_Media->terminatedCode.load();
    }
    st.clipboardReady = m_Clipboard && m_Clipboard->ready();
    return st;
}

bool LiveMcpBackend::connectSession(const ConnectParams& params, SessionStatus* out, QString* error) {
    if (m_Connected) {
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

    QSize negotiatedSize = AdaptiveDisplay::boundedSize(QSize(params.width, params.height));
    std::unique_ptr<AdaptiveDisplay> adaptive;
    if (!host.bindingCertPem.isEmpty()) {
        adaptive.reset(new AdaptiveDisplay(
            host.address, host.bindingPort, QSslCertificate(host.bindingCertPem),
            m_ClientCert, m_ClientKey, DP_CATALOG_POLICY_DEFAULT, {}, false, false,
            {}, 1, false, params.allowTakeover));
        bool sawTakeover = false;
        const bool ok = adaptive->resize(negotiatedSize, 1, {}, [&] {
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
    m_Snap = std::move(snap);
    m_Adaptive = std::move(adaptive);
    m_Media = std::move(media);
    m_TargetFps = fps;
    m_DataSaver = params.dataSaver;
    m_Connected = true;
    m_LastRgb.clear();
    m_LastW = 0;
    m_LastH = 0;
    m_LastDecodedCount = 0;
    m_ClipSeq = 0;
    m_ClipRev = 0;

    waitForFrame(2500, true);
    if (out) *out = status();
    return true;
}

bool LiveMcpBackend::disconnectSession(QString* /*error*/) {
    if (!m_Connected && !m_Media && !m_Adaptive && !m_Clipboard) return true;

    const bool clean = m_Media && m_Media->terminatedCode.load() == 0 &&
                       !(m_Adaptive && m_Adaptive->wasTakenOver(0));
    if (m_Connected && clean) {
        sendModifiers(MODIFIER_SHIFT | MODIFIER_CTRL | MODIFIER_ALT | MODIFIER_META, false);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_LEFT);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_RIGHT);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_MIDDLE);
    }

    m_Clipboard.reset();
    if (m_Media) {
        DeskPortTerm::stopTerminalMedia();
        if (clean) DeskPortTerm::quitTerminalApp(m_Host, m_Snap);
        m_Media.reset();
    }
    if (m_Adaptive) {
        m_Adaptive->release();
        m_Adaptive.reset();
    }
    m_Connected = false;
    m_LastRgb.clear();
    m_LastW = 0;
    m_LastH = 0;
    m_LastDecodedCount = 0;
    m_Host = {};
    m_Snap = {};
    return true;
}

bool LiveMcpBackend::drainMailboxIfReady() {
    if (!m_Media) return false;
    std::lock_guard<std::mutex> lock(m_Media->mailbox.mutex);
    if (!m_Media->mailbox.ready || m_Media->mailbox.rgb24.empty()) return false;
    m_LastRgb.swap(m_Media->mailbox.rgb24);
    m_LastW = m_Media->mailbox.width;
    m_LastH = m_Media->mailbox.height;
    m_Media->mailbox.ready = false;
    m_LastDecodedCount = m_Media->decodedFrames.load();
    return true;
}

bool LiveMcpBackend::waitForFrame(int timeoutMs, bool requireNewerThanCached) {
    if (!m_Media) return false;
    if (!requireNewerThanCached) {
        drainMailboxIfReady();
        if (!m_LastRgb.empty()) return true;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(1, timeoutMs));
    std::unique_lock<std::mutex> lock(m_Media->mailbox.mutex);
    while (!m_Media->mailbox.ready && m_Media->terminatedCode.load() == 0) {
        if (m_Media->mailbox.cv.wait_until(lock, deadline) == std::cv_status::timeout) break;
    }
    if (m_Media->mailbox.ready && !m_Media->mailbox.rgb24.empty()) {
        m_LastRgb.swap(m_Media->mailbox.rgb24);
        m_LastW = m_Media->mailbox.width;
        m_LastH = m_Media->mailbox.height;
        m_Media->mailbox.ready = false;
        m_LastDecodedCount = m_Media->decodedFrames.load();
        return true;
    }
    return !m_LastRgb.empty();
}

bool LiveMcpBackend::screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) {
    if (!ensureConnected(error)) return false;

    if (params.waitMs > 0) {
        QThread::msleep(static_cast<unsigned long>(params.waitMs));
    }

    if (!drainMailboxIfReady()) {
        const int waitBudget = m_LastRgb.empty() ? params.timeoutMs : qMin(params.timeoutMs, 350);
        waitForFrame(waitBudget, m_LastRgb.empty());
    }
    if (m_LastRgb.empty() || m_LastW <= 0 || m_LastH <= 0) {
        if (error) *error = QStringLiteral("Timed out waiting for a decoded video frame from the remote host.");
        return false;
    }

    bool wokeDisplay = false;
    bool isBlack = isMostlyBlackRgb24(m_LastRgb.data(), m_LastW, m_LastH);
    if (isBlack && params.wakeIfBlack) {
        sendKeyTap(DeskPortTerm::kVkTab, 0);
        wokeDisplay = true;
        QThread::msleep(350);
        waitForFrame(1500, true);
        isBlack = isMostlyBlackRgb24(m_LastRgb.data(), m_LastW, m_LastH);
    }

    QByteArray encoded;
    int imgW = 0;
    int imgH = 0;
    QString mime;
    if (!encodeRgb24Image(m_LastRgb.data(), m_LastW, m_LastH, params.maxWidth,
                          params.format, params.quality, &encoded, &imgW, &imgH, &mime, error)) {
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

    if (out) {
        out->imageBytes = std::move(encoded);
        out->mimeType = mime;
        out->streamWidth = m_Media->streamWidth.load() > 0 ? m_Media->streamWidth.load() : m_LastW;
        out->streamHeight = m_Media->streamHeight.load() > 0 ? m_Media->streamHeight.load() : m_LastH;
        out->imageWidth = imgW;
        out->imageHeight = imgH;
        out->decodedFrames = m_Media->decodedFrames.load();
        out->wokeDisplay = wokeDisplay;
        out->isBlack = isBlack;
        out->savedPath = savedPath;
    }
    return true;
}

} // namespace DeskPortMcp
