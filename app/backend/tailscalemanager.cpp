#include "tailscalemanager.h"
#include "hostports.h"

#ifdef DESKPORT_ENABLE_TSNETKIT
#include "TSNetController.h"
#endif

#include <QCoreApplication>
#include <QMutexLocker>
#include <QVariantMap>

namespace {
TailscaleManager *gTailscaleManager = nullptr;
}

TailscaleManager::TailscaleManager(QObject *parent) : QObject(parent) {
    gTailscaleManager = this;
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    connect(ctrl, &tsnetkit::TSNetController::statusChanged, this, [this]() {
        applyHostListeners();
        emit changed();
    });
#endif
}

TailscaleManager::~TailscaleManager() {
    if (gTailscaleManager == this) gTailscaleManager = nullptr;
}

TailscaleManager *TailscaleManager::instance() {
    return gTailscaleManager;
}

bool TailscaleManager::available() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->isLibraryAvailable();
#else
    return false;
#endif
}

bool TailscaleManager::enabled() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->enabled();
#else
    return false;
#endif
}

QString TailscaleManager::state() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    switch (tsnetkit::TSNetController::instance()->status().effectiveState) {
    case tsnetkit::EffectiveState::Disabled: return QStringLiteral("disabled");
    case tsnetkit::EffectiveState::SystemTailscaleActive: return QStringLiteral("system");
    case tsnetkit::EffectiveState::Starting: return QStringLiteral("starting");
    case tsnetkit::EffectiveState::NeedsLogin: return QStringLiteral("needsLogin");
    case tsnetkit::EffectiveState::NeedsMachineAuth: return QStringLiteral("needsApproval");
    case tsnetkit::EffectiveState::Running: return QStringLiteral("running");
    case tsnetkit::EffectiveState::Error: return QStringLiteral("error");
    }
#endif
    return QStringLiteral("disabled");
}

QString TailscaleManager::summaryText() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    const auto st = tsnetkit::TSNetController::instance()->status();
    switch (st.effectiveState) {
    case tsnetkit::EffectiveState::Disabled: return QStringLiteral("Off");
    case tsnetkit::EffectiveState::SystemTailscaleActive: {
        const QString ip = !st.systemTailscale.ipv4.isEmpty() ? st.systemTailscale.ipv4 : st.systemTailscale.ipv6;
        return ip.isEmpty() ? QStringLiteral("System VPN") : QStringLiteral("System VPN (%1)").arg(ip);
    }
    case tsnetkit::EffectiveState::Starting: return QStringLiteral("Connecting…");
    case tsnetkit::EffectiveState::NeedsLogin: return QStringLiteral("Sign in required");
    case tsnetkit::EffectiveState::NeedsMachineAuth: return QStringLiteral("Approval pending");
    case tsnetkit::EffectiveState::Running:
        return !st.selfIp.isEmpty() ? st.selfIp : QStringLiteral("Connected");
    case tsnetkit::EffectiveState::Error: return QStringLiteral("Error");
    }
#endif
    return QStringLiteral("Off");
}

QString TailscaleManager::systemStatusText() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    const auto sys = tsnetkit::TSNetController::instance()->status().systemTailscale;
    if (!sys.active) return QStringLiteral("Not detected");
    const QString ip = !sys.ipv4.isEmpty() ? sys.ipv4 : sys.ipv6;
    if (!sys.interfaceName.isEmpty() && !ip.isEmpty()) {
        return QStringLiteral("Active (%1 · %2)").arg(sys.interfaceName, ip);
    }
    return ip.isEmpty() ? QStringLiteral("Active") : QStringLiteral("Active (%1)").arg(ip);
#else
    return QStringLiteral("Unavailable");
#endif
}

QString TailscaleManager::selfIp() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->status().selfIp;
#else
    return {};
#endif
}

QString TailscaleManager::selfName() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->status().selfName;
#else
    return {};
#endif
}

QString TailscaleManager::tailnet() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->status().tailnet;
#else
    return {};
#endif
}

QString TailscaleManager::controlUrl() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->controlUrl();
#else
    return {};
#endif
}

QString TailscaleManager::hostname() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->hostname();
#else
    return {};
#endif
}

QString TailscaleManager::authUrl() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->status().authUrl;
#else
    return {};
#endif
}

QString TailscaleManager::lastError() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->status().lastError;
#else
    return {};
#endif
}

QVariantList TailscaleManager::peers() const {
    QVariantList list;
#ifdef DESKPORT_ENABLE_TSNETKIT
    const auto st = tsnetkit::TSNetController::instance()->status();
    for (const auto &p : st.peers) {
        QVariantMap m;
        m[QStringLiteral("name")] = p.name;
        m[QStringLiteral("ip")] = p.ip;
        m[QStringLiteral("os")] = p.os;
        m[QStringLiteral("online")] = p.online;
        m[QStringLiteral("direct")] = p.direct;
        m[QStringLiteral("relay")] = p.relay;
        QString routeLabel = QStringLiteral("Offline");
        if (p.online) {
            if (p.direct) routeLabel = QStringLiteral("Online · Direct");
            else if (!p.relay.isEmpty()) routeLabel = QStringLiteral("Online · DERP (%1)").arg(p.relay);
            else routeLabel = QStringLiteral("Online");
        }
        m[QStringLiteral("routeLabel")] = routeLabel;
        list.append(m);
    }
#endif
    return list;
}

void TailscaleManager::bootstrap() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    tsnetkit::TSNetController::instance()->bootstrap();
#endif
}

void TailscaleManager::setEnabled(bool on) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    if (on) ctrl->enable(ctrl->controlUrl(), ctrl->hostname(), QString(), false);
    else ctrl->disable();
#else
    Q_UNUSED(on);
#endif
}

void TailscaleManager::saveConfig(const QString &url, const QString &host) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    const bool urlChanged = url.trimmed() != ctrl->controlUrl().trimmed();
    if (ctrl->enabled()) {
        ctrl->enable(url.trimmed(), host.trimmed(), QString(), urlChanged);
    } else {
        ctrl->enable(url.trimmed(), host.trimmed(), QString(), urlChanged);
        ctrl->disable();
    }
#else
    Q_UNUSED(url); Q_UNUSED(host);
#endif
}

void TailscaleManager::signInWithAuthKey(const QString &authKey) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    if (authKey.trimmed().isEmpty()) return;
    ctrl->enable(ctrl->controlUrl(), ctrl->hostname(), authKey.trimmed(), true);
#else
    Q_UNUSED(authKey);
#endif
}

void TailscaleManager::logout() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    tsnetkit::TSNetController::instance()->logout();
#endif
}

void TailscaleManager::refresh() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    tsnetkit::TSNetController::instance()->reconcileNow();
#endif
}

void TailscaleManager::pingPeer(const QString &target) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    tsnetkit::TSNetController::instance()->pingPeerAsync(target, 5000, [this, target](const tsnetkit::PingResult &r) {
        if (!r.ok) {
            emit pingFinished(target, false, r.errorMessage.isEmpty() ? QStringLiteral("Ping failed") : r.errorMessage);
            return;
        }
        const QString mode = r.direct
            ? QStringLiteral("Direct P2P (%1)").arg(r.endpoint)
            : QStringLiteral("DERP relay (%1)").arg(r.derpRegion.isEmpty() ? QStringLiteral("relay") : r.derpRegion);
        emit pingFinished(target, true, QStringLiteral("%1 · %2 ms").arg(mode).arg(r.latencyMs, 0, 'f', 1));
    });
#else
    emit pingFinished(target, false, QStringLiteral("TSNetKit unavailable"));
#endif
}

QString TailscaleManager::peerRouteLabel(const QString &host) const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->peerRoute(host).label;
#else
    Q_UNUSED(host);
    return QStringLiteral("Direct");
#endif
}

bool TailscaleManager::resolveTcp(const QString &host, uint16_t port, QString *outHost, uint16_t *outPort) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    if (!gTailscaleManager) return false;
    return tsnetkit::TSNetController::instance()->resolveTcp(host, port, outHost, outPort);
#else
    Q_UNUSED(host); Q_UNUSED(port); Q_UNUSED(outHost); Q_UNUSED(outPort);
    return false;
#endif
}

uint16_t TailscaleManager::openUdpForward(const QString &host, uint16_t port) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    if (!gTailscaleManager) return 0;
    return tsnetkit::TSNetController::instance()->openUdpForward(host, port);
#else
    Q_UNUSED(host); Q_UNUSED(port);
    return 0;
#endif
}

void TailscaleManager::closeUdpForward(uint16_t localPort) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    if (!gTailscaleManager || localPort == 0) return;
    tsnetkit::TSNetController::instance()->closeUdpForward(localPort);
#else
    Q_UNUSED(localPort);
#endif
}

void TailscaleManager::syncHostListeners(bool hostActive, int basePort, int peerPort) {
    hostActive_ = hostActive;
    hostBasePort_ = basePort;
    hostPeerPort_ = peerPort;
    applyHostListeners();
}

void TailscaleManager::applyHostListeners() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    if (ctrl->status().effectiveState != tsnetkit::EffectiveState::Running) {
        return;
    }
    if (!hostActive_ || hostBasePort_ <= 0) {
        ctrl->closeAllListeners();
        return;
    }
    for (int offset : DeskPortNetwork::tcpOffsets()) {
        const int p = hostBasePort_ + offset;
        if (p > 0 && p <= 65535) ctrl->listenTcp(static_cast<uint16_t>(p), static_cast<uint16_t>(p));
    }
    if (hostPeerPort_ > 0 && hostPeerPort_ <= 65535) {
        ctrl->listenTcp(static_cast<uint16_t>(hostPeerPort_), static_cast<uint16_t>(hostPeerPort_));
    }
    for (int offset : DeskPortNetwork::udpOffsets()) {
        const int p = hostBasePort_ + offset;
        if (p > 0 && p <= 65535) ctrl->listenUdp(static_cast<uint16_t>(p), static_cast<uint16_t>(p));
    }
#endif
}

void TailscaleManager::setActiveStreamHost(const QString &host) {
    if (!gTailscaleManager) return;
    QMutexLocker lock(&gTailscaleManager->streamMutex_);
    gTailscaleManager->activeStreamHost_ = host.trimmed();
}

QString TailscaleManager::activeRouteLabel() {
    if (!gTailscaleManager) return {};
    QString host;
    {
        QMutexLocker lock(&gTailscaleManager->streamMutex_);
        host = gTailscaleManager->activeStreamHost_;
    }
    if (host.isEmpty()) return {};
    return gTailscaleManager->peerRouteLabel(host);
}
