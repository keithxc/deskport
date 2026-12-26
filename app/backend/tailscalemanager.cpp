#include "tailscalemanager.h"
#include "hostports.h"

#ifdef DESKPORT_ENABLE_TSNETKIT
#include "TSNetController.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSettings>
#include <QStandardPaths>
#include <QVariantMap>

#ifdef QT_GUI_LIB
#include <QClipboard>
#include <QGuiApplication>
#endif

namespace {
TailscaleManager *gTailscaleManager = nullptr;

#ifdef DESKPORT_ENABLE_TSNETKIT
constexpr const char *kTsnetPrefGroup = "tsnetkit";
constexpr const char *kTsnetPrefControlUrl = "controlURL";
constexpr const char *kTsnetPrefHostname = "hostname";
constexpr const char *kTsnetPrefConfigured = "configured";

QString tailscaleStateDirPath() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(base).filePath(QStringLiteral("tsnetkit-state"));
}

bool hasConfiguredPref() {
    QSettings s;
    s.beginGroup(QString::fromLatin1(kTsnetPrefGroup));
    return s.contains(QString::fromLatin1(kTsnetPrefConfigured));
}

bool readConfiguredPref() {
    QSettings s;
    s.beginGroup(QString::fromLatin1(kTsnetPrefGroup));
    return s.value(QString::fromLatin1(kTsnetPrefConfigured), false).toBool();
}

void writeConfiguredPref(bool configured) {
    QSettings s;
    s.beginGroup(QString::fromLatin1(kTsnetPrefGroup));
    s.setValue(QString::fromLatin1(kTsnetPrefConfigured), configured);
    s.sync();
}
#endif

#ifdef DESKPORT_ENABLE_TSNETKIT
QString formatLocalizedRoute(const tsnetkit::PeerRoute &route) {
    if (route.source == QLatin1String("embedded")) {
        if (route.direct) {
            return QCoreApplication::translate("TailscaleManager", "Tailscale Direct");
        }
        if (!route.relay.isEmpty()) {
            return QCoreApplication::translate("TailscaleManager", "Tailscale Relay (%1)").arg(route.relay);
        }
        return QCoreApplication::translate("TailscaleManager", "Tailscale");
    }
    if (route.source == QLatin1String("system")) {
        if (route.direct) {
            return QCoreApplication::translate("TailscaleManager", "System Tailscale Direct");
        }
        if (!route.relay.isEmpty()) {
            return QCoreApplication::translate("TailscaleManager", "System Tailscale Relay (%1)").arg(route.relay);
        }
        return QCoreApplication::translate("TailscaleManager", "System Tailscale VPN");
    }
    if (route.source == QLatin1String("direct")) {
        return QCoreApplication::translate("TailscaleManager", "Direct");
    }
    if (!route.found && !route.peerIp.isEmpty()) {
        return QCoreApplication::translate("TailscaleManager", "Tailscale Offline");
    }
    return {};
}
#endif
}

TailscaleManager::TailscaleManager(QObject *parent) : QObject(parent) {
    gTailscaleManager = this;
    if (auto *app = QCoreApplication::instance()) {
        app->installEventFilter(this);
    }
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    connect(ctrl, &tsnetkit::TSNetController::statusChanged, this, [this]() {
        syncConfiguredFromStatus();
        applyHostListeners();
        emit changed();
    });
#endif
}

TailscaleManager::~TailscaleManager() {
    if (auto *app = QCoreApplication::instance()) {
        app->removeEventFilter(this);
    }
    if (gTailscaleManager == this) gTailscaleManager = nullptr;
}

bool TailscaleManager::eventFilter(QObject *watched, QEvent *event) {
    if (event && event->type() == QEvent::LanguageChange) {
        emit changed();
    }
    return QObject::eventFilter(watched, event);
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

bool TailscaleManager::stateFileHasRegisteredProfile(const QString &stateFilePath) {
    QFile file(stateFilePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray raw = file.read(1024 * 1024);
    if (raw.isEmpty()) {
        return false;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("_current-profile")).toString().trimmed().isEmpty()) {
        return false;
    }
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (it.key().startsWith(QStringLiteral("profile-")) && !it.value().toString().trimmed().isEmpty()) {
            return true;
        }
    }
    return false;
}

bool TailscaleManager::hasSavedNodeIdentity() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return stateFileHasRegisteredProfile(QDir(tailscaleStateDirPath()).filePath(QStringLiteral("tailscaled.state")));
#else
    return false;
#endif
}

void TailscaleManager::syncConfiguredFromStatus() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    const auto st = tsnetkit::TSNetController::instance()->status().effectiveState;
    if (st == tsnetkit::EffectiveState::Running || st == tsnetkit::EffectiveState::NeedsMachineAuth) {
        if (!readConfiguredPref()) {
            writeConfiguredPref(true);
        }
    }
#endif
}

bool TailscaleManager::configured() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    const auto st = tsnetkit::TSNetController::instance()->status().effectiveState;
    if (st == tsnetkit::EffectiveState::Running || st == tsnetkit::EffectiveState::NeedsMachineAuth) {
        return true;
    }
    if (hasConfiguredPref()) {
        return readConfiguredPref();
    }
    return hasSavedNodeIdentity();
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
    case tsnetkit::EffectiveState::Disabled:
        return QCoreApplication::translate("TailscaleManager", "Off");
    case tsnetkit::EffectiveState::SystemTailscaleActive: {
        const QString ip = !st.systemTailscale.ipv4.isEmpty() ? st.systemTailscale.ipv4 : st.systemTailscale.ipv6;
        return ip.isEmpty()
            ? QCoreApplication::translate("TailscaleManager", "System VPN")
            : QCoreApplication::translate("TailscaleManager", "System VPN (%1)").arg(ip);
    }
    case tsnetkit::EffectiveState::Starting:
        return QCoreApplication::translate("TailscaleManager", "Connecting…");
    case tsnetkit::EffectiveState::NeedsLogin:
        return QCoreApplication::translate("TailscaleManager", "Sign in required");
    case tsnetkit::EffectiveState::NeedsMachineAuth:
        return QCoreApplication::translate("TailscaleManager", "Approval pending");
    case tsnetkit::EffectiveState::Running:
        return !st.selfIp.isEmpty() ? st.selfIp : QCoreApplication::translate("TailscaleManager", "Connected");
    case tsnetkit::EffectiveState::Error:
        return QCoreApplication::translate("TailscaleManager", "Error");
    }
#endif
    return QCoreApplication::translate("TailscaleManager", "Off");
}

QString TailscaleManager::systemStatusText() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    const auto sys = tsnetkit::TSNetController::instance()->status().systemTailscale;
    if (!sys.active) return QCoreApplication::translate("TailscaleManager", "Not detected");
    const QString ip = !sys.ipv4.isEmpty() ? sys.ipv4 : sys.ipv6;
    if (!sys.interfaceName.isEmpty() && !ip.isEmpty()) {
        return QCoreApplication::translate("TailscaleManager", "Active (%1 · %2)").arg(sys.interfaceName, ip);
    }
    return ip.isEmpty()
        ? QCoreApplication::translate("TailscaleManager", "Active")
        : QCoreApplication::translate("TailscaleManager", "Active (%1)").arg(ip);
#else
    return QCoreApplication::translate("TailscaleManager", "Unavailable");
#endif
}

bool TailscaleManager::systemActive() const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    return tsnetkit::TSNetController::instance()->status().systemTailscale.active;
#else
    return false;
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
        QString routeLabel = QCoreApplication::translate("TailscaleManager", "Offline");
        if (p.online) {
            if (p.direct) routeLabel = QCoreApplication::translate("TailscaleManager", "Online · Direct");
            else if (!p.relay.isEmpty()) routeLabel = QCoreApplication::translate("TailscaleManager", "Online · DERP (%1)").arg(p.relay);
            else routeLabel = QCoreApplication::translate("TailscaleManager", "Online");
        }
        m[QStringLiteral("routeLabel")] = routeLabel;
        list.append(m);
    }
#endif
    return list;
}

void TailscaleManager::bootstrap() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    const bool savedIdentity = hasSavedNodeIdentity();
    writeConfiguredPref(savedIdentity);
    if (ctrl->enabled() && !savedIdentity) {
        ctrl->disable();
    }
    ctrl->bootstrap();
    syncConfiguredFromStatus();
#endif
}

void TailscaleManager::setEnabled(bool on) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    if (on) {
        if (!configured()) return;
        ctrl->enable(ctrl->controlUrl(), ctrl->hostname(), QString(), false);
    } else {
        ctrl->disable();
    }
#else
    Q_UNUSED(on);
#endif
}

void TailscaleManager::startInteractiveSignIn() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    ctrl->enable(ctrl->controlUrl(), ctrl->hostname(), QString(), false);
#endif
}

void TailscaleManager::saveConfig(const QString &url, const QString &host) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    const QString trimmedUrl = url.trimmed();
    const QString trimmedHost = host.trimmed();
    const bool urlChanged = trimmedUrl != ctrl->controlUrl().trimmed();
    if (urlChanged) {
        writeConfiguredPref(false);
    }
    if (ctrl->enabled()) {
        ctrl->enable(trimmedUrl, trimmedHost, QString(), urlChanged);
    } else {
        QSettings s;
        s.beginGroup(QString::fromLatin1(kTsnetPrefGroup));
        s.setValue(QString::fromLatin1(kTsnetPrefControlUrl), trimmedUrl);
        if (!trimmedHost.isEmpty()) {
            s.setValue(QString::fromLatin1(kTsnetPrefHostname), trimmedHost);
        } else {
            s.remove(QString::fromLatin1(kTsnetPrefHostname));
        }
        s.sync();
        if (urlChanged) {
            QDir(tailscaleStateDirPath()).removeRecursively();
        }
        emit changed();
    }
#else
    Q_UNUSED(url); Q_UNUSED(host);
#endif
}

void TailscaleManager::signInWithAuthKey(const QString &authKey) {
#ifdef DESKPORT_ENABLE_TSNETKIT
    auto *ctrl = tsnetkit::TSNetController::instance();
    if (authKey.trimmed().isEmpty()) return;
    writeConfiguredPref(false);
    ctrl->enable(ctrl->controlUrl(), ctrl->hostname(), authKey.trimmed(), true);
#else
    Q_UNUSED(authKey);
#endif
}

void TailscaleManager::logout() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    writeConfiguredPref(false);
    tsnetkit::TSNetController::instance()->logout();
    emit changed();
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
            emit pingFinished(
                target,
                false,
                r.errorMessage.isEmpty()
                    ? QCoreApplication::translate("TailscaleManager", "Ping failed.")
                    : r.errorMessage);
            return;
        }
        const QString mode = r.direct
            ? (r.endpoint.isEmpty()
                ? QCoreApplication::translate("TailscaleManager", "Direct P2P")
                : QCoreApplication::translate("TailscaleManager", "Direct P2P (%1)").arg(r.endpoint))
            : (r.derpRegion.isEmpty()
                ? QCoreApplication::translate("TailscaleManager", "DERP relay")
                : QCoreApplication::translate("TailscaleManager", "DERP relay (%1)").arg(r.derpRegion));
        const QString rtt = QCoreApplication::translate("TailscaleManager", "RTT: %1 ms")
            .arg(QString::number(r.latencyMs, 'f', 1));
        emit pingFinished(target, true, QStringLiteral("%1 · %2").arg(mode, rtt));
    });
#else
    emit pingFinished(target, false, QCoreApplication::translate("TailscaleManager", "Unavailable"));
#endif
}

QString TailscaleManager::peerRouteLabel(const QString &host) const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    if (host.trimmed().isEmpty()) return {};
    return formatLocalizedRoute(tsnetkit::TSNetController::instance()->peerRoute(host));
#else
    Q_UNUSED(host);
    return {};
#endif
}

bool TailscaleManager::isRouteRelayed(const QString &host) const {
#ifdef DESKPORT_ENABLE_TSNETKIT
    if (host.trimmed().isEmpty()) return false;
    const auto route = tsnetkit::TSNetController::instance()->peerRoute(host);
    return (route.source == QLatin1String("embedded") || route.source == QLatin1String("system"))
        && !route.direct && !route.relay.isEmpty();
#else
    Q_UNUSED(host);
    return false;
#endif
}

bool TailscaleManager::copyText(const QString &text) const {
#ifdef QT_GUI_LIB
    if (text.isEmpty() || text.contains(QChar(0))) return false;
    if (auto *clip = QGuiApplication::clipboard()) {
        clip->setText(text, QClipboard::Clipboard);
        return true;
    }
#else
    Q_UNUSED(text);
#endif
    return false;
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

QString TailscaleManager::activeRouteLabelAscii() {
#ifdef DESKPORT_ENABLE_TSNETKIT
    if (!gTailscaleManager) return {};
    QString host;
    {
        QMutexLocker lock(&gTailscaleManager->streamMutex_);
        host = gTailscaleManager->activeStreamHost_;
    }
    if (host.isEmpty()) return {};
    return tsnetkit::TSNetController::instance()->peerRoute(host).label;
#else
    return {};
#endif
}
