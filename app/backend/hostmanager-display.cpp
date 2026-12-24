// HostManager members for the shared display: policies, resize and restore.
// Moved unchanged from hostmanager.cpp.
#include "diagnostics.h"
#include <QSysInfo>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#ifdef Q_OS_LINUX
#include <cerrno>
#include <csignal>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <sys/prctl.h>
#include <unistd.h>
#endif
#include "hostmanager.h"
#include "hostcaretmonitor.h"
#include "hostwindowmaximizer.h"
#include "linuxtouchmapper.h"
#include <QDebug>
#include <QFileInfo>
#include <QScreen>
#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#endif
#include "workspaceresolution.h"
#include "peerstore.h"
#include "serviceconfig.h"
#include <QElapsedTimer>
#include <algorithm>
#include <limits>
#include <QSslError>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QNetworkProxy>
#include <QApplication>
#include <QPalette>
#include <QWindow>
#include <QMenu>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkReply>
#include <QDesktopServices>
#include <QUuid>
#include <QTimer>
#include <QThread>
#include <QMessageBox>
#include <QPushButton>
#include <QDateTime>
#include "../../host/macos/recovery-policy.h"
#include <QSettings>
#include <QPointer>
#include <QActionGroup>
#include <QRegularExpression>
#include <QHostInfo>
#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#include <ApplicationServices/ApplicationServices.h>
#include "macpermissions.h"
#include "macdock.h"
#include "macunattended.h"
#endif

bool HostManager::saveLinuxDisplayState() {
#ifdef Q_OS_LINUX
    if (!m_LinuxOutputName.isEmpty()) {
        return PeerStore::write(m_Directory + "/virtual-display.json", {
            {"node", double(m_LinuxPipewireNode)}, {"serial", m_LinuxPipewireSerial}, {"output", m_LinuxOutputName},
            {"width", m_DisplayWidth}, {"height", m_DisplayHeight}, {"scale", m_DisplayScale}, {"leaseToken", m_LinuxX11Lease}});
    }
#endif
    return true;
}

bool HostManager::physicalDisplaySharing() const {
#ifdef Q_OS_WIN
    QSettings owned(QStringLiteral("HKEY_LOCAL_MACHINE\\Software\\DeskPort"), QSettings::NativeFormat);
    const auto instance=owned.value("VirtualDisplayDevice").toString();
    return !m_WindowsVirtualDisplay && !instance.startsWith("ROOT\\DESKPORTVIRTUALDISPLAY\\", Qt::CaseInsensitive);
#else
    return false;
#endif
}

bool HostManager::adaptiveDisplayAvailable() const {
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    return running() && !changing() && m_Display.state() == QProcess::Running;
#else
    return false;
#endif
}

bool HostManager::displayPoliciesAvailable() const {
#ifdef Q_OS_WIN
    return adaptiveDisplayAvailable() && m_WindowsVirtualDisplay;
#elif defined(Q_OS_LINUX)
    return adaptiveDisplayAvailable() && (!m_LinuxGnome || m_LinuxGnomePolicies) && !m_LinuxX11 && (!m_LinuxHyprland || m_LinuxHyprlandPolicies);
#else
    return adaptiveDisplayAvailable();
#endif
}

bool HostManager::liveRateAvailable() const {
#ifdef Q_OS_MACOS
    return true;
#elif defined(Q_OS_LINUX)
    // Only NVENC supports live encoder bitrate updates on Linux; AMD/Intel VA-API
    // cannot adjust bitrate without reconnect. Keep isolated protocol tests enabled.
    return m_Isolated || QFileInfo::exists(QStringLiteral("/dev/nvidiactl"));
#else
    return false;
#endif
}

bool HostManager::autoMaximizeAvailable() const {
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    return adaptiveDisplayAvailable() && HostWindowMaximizer::platformSupported();
#else
    return false;
#endif
}

void HostManager::applyWindowMaximizer(bool enabled) {
    if (!m_WindowMaximizer) return;
#ifdef Q_OS_MACOS
    m_WindowMaximizer->configureMac(m_MacCaptureDisplayId, enabled && m_MacCaptureDisplayId != 0);
#elif defined(Q_OS_WIN)
    m_WindowMaximizer->configureWindows(m_WindowsCaptureOutput, enabled);
#else
    Q_UNUSED(enabled);
#endif
}

void HostManager::setSessionAutoMaximize(bool enabled) {
    m_DisplayAutoMaximize = enabled && autoMaximizeAvailable();
    if (m_DisplayWidth > 0 && m_DisplayHeight > 0 && !m_DisplayParked && m_DisplaySequence == 0) {
        applyWindowMaximizer(m_DisplayAutoMaximize);
    }
}

// Windows rebuilds the whole display topology through an elevated guardian
// that allows itself 20 seconds; three outputs can take longer than five.
#ifdef Q_OS_WIN
static constexpr int DisplayChangeTimeoutMs = 20000;
#else
static constexpr int DisplayChangeTimeoutMs = 5000;
#endif

QString HostManager::displayResizeRejection(int width, int height, int scale, int sequence, int policy) const {
#ifdef Q_OS_LINUX
    if (m_LinuxX11 && policy != 0) return QStringLiteral("policy-unsupported");
#endif
    if (policy < 0 || policy > 2) return QStringLiteral("policy-unsupported");
    if (!adaptiveDisplayAvailable()) return QStringLiteral("unavailable");
    if (sequence == 0 || width < 640 || width > DeskPortDisplay::MaxWidth ||
        height < 360 || height > DeskPortDisplay::MaxHeight || width % 4 || height % 4 ||
        (scale != 1 && scale != 2)) return QStringLiteral("topology-invalid");
    if (!m_QueuedDisplayRequest.isEmpty() || (m_DisplaySequence && (m_DisplaySequence > 0 || sequence < 0)))
        return QStringLiteral("busy");
    return {};
}

bool HostManager::resizeDisplay(int width, int height, int scale, int sequence, int policy, bool autoMaximize) {
    if (!displayResizeRejection(width, height, scale, sequence, policy).isEmpty()) return false;
    const bool effectiveAutoMaximize = sequence > 0 && autoMaximize && autoMaximizeAvailable();
    const bool wasParked = m_DisplayParked && sequence > 0;
    const int parkedPolicy = m_ParkedDisplayPolicy;
    unparkDisplay(false);
    if (m_DisplaySequence) {
        // Finish the previous session's restoration before a new client takes over.
        m_QueuedDisplayRequest = {{"width", width}, {"height", height}, {"scale", scale},
                                  {"seq", sequence}, {"policy", policy},
                                  {"autoMaximize", effectiveAutoMaximize}};
        return true;
    }
    if (wasParked && policy != parkedPolicy) {
        // Native display helpers forbid changing topology policy mid-session.
        // Settle the parked session first, then apply the new policy via the queue.
        if (!resizeDisplay(sharingWidth(), sharingHeight(), 1, -1)) return false;
        m_QueuedDisplayRequest = {{"width", width}, {"height", height}, {"scale", scale},
                                  {"seq", sequence}, {"policy", policy},
                                  {"autoMaximize", effectiveAutoMaximize}};
        return true;
    }
    if (m_CaretMonitor) m_CaretMonitor->stop();
    setLinuxIdleInhibit(sequence > 0);
    m_DisplayAutoMaximize = effectiveAutoMaximize;
    if (sequence < 0 && m_WindowMaximizer) m_WindowMaximizer->pause();
    m_DisplaySequence = sequence;
    m_DisplayWireSequence = m_DisplayWireSequence == std::numeric_limits<int>::max() ? 1 : m_DisplayWireSequence + 1;
    const auto generation = ++m_DisplayGeneration;
    // An unadvertised Hyprland policy contract retains its legacy extension
    // behavior. Older helpers still receive their legacy ID 0. A negotiated
    // request is passed through without substitution.
#ifdef Q_OS_LINUX
    if (m_LinuxHyprlandPolicyRequests && !m_LinuxHyprlandPolicies && policy == 0) policy = 2;
#endif
    QJsonObject request{{"seq", m_DisplayWireSequence}, {"width", width}, {"height", height}, {"scale", scale}, {"session", sequence > 0}};
#ifdef Q_OS_LINUX
    if (!m_LinuxX11)
#endif
        request["displayPolicy"] = policy;
    m_Display.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    // Mutter's independent guardian verifies output removal and may replay a
    // saved layout before admitting a new stream. Do not time out a valid
    // recovery at the ordinary five-second resize deadline.
    const int timeoutMs = m_LinuxGnome ? 20000 : DisplayChangeTimeoutMs;
    QTimer::singleShot(timeoutMs, this, [this, generation] {
        if (m_DisplaySequence && generation == m_DisplayGeneration) {
            const auto sequence = m_DisplaySequence; m_DisplaySequence = 0;
            emit displayResized(sequence, m_DisplayWidth, m_DisplayHeight, tr("Virtual display resize timed out"));
        }
    });
    return true;
}

void HostManager::settleSessionDisplay(QObject* context, std::function<void(bool)> completion) {
    auto pending = new QObject(context);
    auto finished = std::make_shared<bool>(false);
    auto finish = [pending, finished, completion](bool ok) {
        if (*finished) return;
        *finished = true; completion(ok); pending->deleteLater();
    };
    connect(this, &HostManager::displayResized, pending, [finish](int sequence, int, int, const QString& error) {
        if (sequence < 0) finish(error.isEmpty());
    });
    const int timeoutMs = m_LinuxGnome ? 20000 : DisplayChangeTimeoutMs;
    QTimer::singleShot(timeoutMs + 5000, pending, [finish] { finish(false); });
    restoreDisplay();
}

quint64 HostManager::localHidEventCount() {
#ifdef Q_OS_MACOS
    static constexpr CGEventType types[] = {
        kCGEventMouseMoved, kCGEventLeftMouseDown, kCGEventRightMouseDown,
        kCGEventOtherMouseDown, kCGEventScrollWheel, kCGEventKeyDown, kCGEventFlagsChanged
    };
    quint64 total = 0;
    for (const auto type : types)
        total += CGEventSourceCounterForEventType(kCGEventSourceStateHIDSystemState, type);
    return total;
#else
    return 0;
#endif
}

void HostManager::parkDisplay(const QString& owner, int policy) {
    if (owner.isEmpty() || !virtualDisplayActive() || m_Stopping || m_DisplaySequence != 0) {
        restoreDisplay();
        return;
    }
    if (m_CaretMonitor) m_CaretMonitor->stop();
    setLinuxIdleInhibit(false);
    if (m_WindowMaximizer) m_WindowMaximizer->pause();
#ifdef Q_OS_MACOS
    if (m_Display.state() == QProcess::Running)
        m_Display.write("{\"parked\":true}\n");
#endif
    m_DisplayParked = true;
    m_ParkedDisplayOwner = owner;
    m_ParkedDisplayPolicy = policy;
    m_ParkedDisplayTimer.start(m_ParkedDisplayTimeoutMs);
    m_ParkedInputArmed = false;
#ifdef Q_OS_MACOS
    if (!m_Isolated && QGuiApplication::platformName() == QStringLiteral("cocoa"))
        m_ParkedInputMonitor.start(500);
    else m_ParkedInputMonitor.stop();
#else
    m_ParkedInputMonitor.stop();
#endif
    emit changed();
}

void HostManager::claimParkedDisplay(const QString& owner) {
    if (!m_DisplayParked || m_ParkedDisplayOwner != owner) return;
    setLinuxIdleInhibit(true);
    applyWindowMaximizer(m_DisplayAutoMaximize);
    // Stop local HID polling before the resumed client's input channel starts.
    m_ParkedInputArmed = false;
    m_ParkedInputMonitor.stop();
    m_ParkedDisplayTimer.start(m_ParkedDisplayTimeoutMs);
}

void HostManager::unparkDisplay(bool restore) {
    const bool wasParked = m_DisplayParked;
    m_DisplayParked = false;
    m_ParkedInputArmed = false;
    m_ParkedDisplayOwner.clear();
    m_ParkedDisplayPolicy = -1;
    m_ParkedDisplayTimer.stop();
    m_ParkedInputMonitor.stop();
    if (wasParked && restore) restoreDisplay();
    else if (wasParked) emit changed();
}

void HostManager::restoreDisplay() {
    unparkDisplay(false);
    setLinuxIdleInhibit(false);
    m_QueuedDisplayRequest = {}; // A disconnected queued controller must never take over later.
    // Video renegotiation retains the controller. Restore promptly on actual
    // disconnect, while allowing an already pending helper request to settle.
    const auto generation = m_DisplayGeneration;
    QTimer::singleShot(250, this, [this, generation] {
        if (generation != m_DisplayGeneration) return;
        if (m_DisplaySequence) { restoreDisplay(); return; }
        resizeDisplay(sharingWidth(), sharingHeight(), 1, -1);
    });
}

void HostManager::setLinuxIdleInhibit(bool active) {
#ifdef Q_OS_LINUX
    if (m_Isolated) return;
    const bool wasWanted = m_LinuxIdleInhibitWanted;
    m_LinuxIdleInhibitWanted = active;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    static const auto service = QStringLiteral("org.freedesktop.ScreenSaver");
    static const auto path = QStringLiteral("/ScreenSaver");
    static const auto iface = QStringLiteral("org.freedesktop.ScreenSaver");
    if (active) {
        if (!wasWanted) {
            auto wake = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("SimulateUserActivity"));
            bus.send(wake);
        }
        if (m_LinuxIdleInhibitCookie != 0 || m_LinuxIdleInhibitPending) return;
        m_LinuxIdleInhibitPending = true;
        auto call = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("Inhibit"));
        call << QStringLiteral("DeskPort") << QStringLiteral("Active remote desktop session");
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 2000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            m_LinuxIdleInhibitPending = false;
            QDBusPendingReply<quint32> reply = *watcher;
            watcher->deleteLater();
            if (!reply.isValid()) return;
            const quint32 cookie = reply.value();
            if (cookie == 0) return;
            if (!m_LinuxIdleInhibitWanted || m_Stopping || m_ShuttingDown) {
                auto bus = QDBusConnection::sessionBus();
                if (bus.isConnected()) {
                    auto uninhibit = QDBusMessage::createMethodCall(
                        QStringLiteral("org.freedesktop.ScreenSaver"),
                        QStringLiteral("/ScreenSaver"),
                        QStringLiteral("org.freedesktop.ScreenSaver"),
                        QStringLiteral("UnInhibit"));
                    uninhibit << cookie;
                    bus.send(uninhibit);
                }
                return;
            }
            m_LinuxIdleInhibitCookie = cookie;
        });
        return;
    }
    if (m_LinuxIdleInhibitCookie != 0) {
        const quint32 cookie = m_LinuxIdleInhibitCookie;
        m_LinuxIdleInhibitCookie = 0;
        auto uninhibit = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("UnInhibit"));
        uninhibit << cookie;
        bus.send(uninhibit);
    }
#else
    Q_UNUSED(active);
#endif
}

void HostManager::syncLinuxTouchOutput() {
#ifdef Q_OS_LINUX
    if (!m_LinuxTouchMapper) return;
    if (m_DisplayWidth <= 0 || m_DisplayHeight <= 0 || !LinuxTouchMapping::validOutputName(m_LinuxOutputName)) {
        m_LinuxTouchMapper->clear();
        return;
    }
    auto backend = LinuxTouchMapper::Backend::KWin;
    if (m_LinuxHyprland) backend = LinuxTouchMapper::Backend::Hyprland;
    else if (m_LinuxX11) backend = LinuxTouchMapper::Backend::X11;
    else if (m_LinuxGnome) backend = LinuxTouchMapper::Backend::Gnome;
    m_LinuxTouchMapper->configure(backend, m_LinuxOutputName,
        backend == LinuxTouchMapper::Backend::Gnome ? m_LinuxGnomeOutputSpec : QStringList());
#endif
}

void HostManager::handleDisplayOutput() {
    m_Buffer += m_Display.readAllStandardOutput();
    while (m_Buffer.contains('\n')) {
        auto index = m_Buffer.indexOf('\n');
        auto object = QJsonDocument::fromJson(m_Buffer.left(index)).object();
        m_Buffer.remove(0, index + 1);
        if (m_Stopping) continue;
        if (object.contains("caret")) { emit caretChanged(object["caret"].toObject()); continue; }
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
        if (object["ready"].toBool() && m_Starting && !m_ServerRequested) {
            m_DisplayWidth = m_DisplayHeight = 0;
#ifdef Q_OS_LINUX
            m_LinuxOutputName = object["outputName"].toString();
            m_LinuxGnome = object["gnome"].toBool();
            m_LinuxGnomePolicies = m_LinuxGnome && object["displayPolicy"].toInt() == 1;
            m_LinuxHyprland = object["backend"].toString() == "hyprland";
            m_LinuxHyprlandPolicies = m_LinuxHyprland && object.value("displayPolicy").toBool();
            m_LinuxHyprlandPolicyRequests = m_LinuxHyprland && object.contains("displayPolicy");
            m_LinuxX11 = object["backend"].toString() == "x11";
            if (m_LinuxOutputName.isEmpty() || m_LinuxOutputName.contains(QRegularExpression("[^A-Za-z0-9_-]"))) {
                beginStop(tr("Invalid virtual display identity")); return;
            }
#endif
            startServer(0);
            continue;
        }
#endif
#ifdef Q_OS_LINUX
        if (object.contains("layoutWarning") && !object.contains("seq")) {
            m_DisplayWarning = object["layoutWarning"].toString().isEmpty() ? QString() :
                tr("The remote workspace is ready, but some physical screens could not be configured. Check the host display layout.");
            emit changed();
            continue;
        }
#endif
        if (object.contains("seq")) {
            if (object["seq"].toInt() == m_DisplayWireSequence && m_DisplaySequence != 0) {
                const int sequence = m_DisplaySequence; m_DisplaySequence = 0;
                m_DisplayWarning = (object.contains("layoutWarning") || (m_LinuxHyprland && !m_LinuxHyprlandPolicies)) ? tr("The remote workspace is ready, but some physical screens could not be configured. Check the host display layout.") : QString();
#ifdef Q_OS_WIN
                if(object["dpiLimited"].toBool())m_DisplayWarning=tr("The host's minimum desktop size limits scaling. Use full screen or a larger window.");
#endif
                if (!object.contains("error")) {
                    m_DisplayWidth = object["width"].toInt(); m_DisplayHeight = object["height"].toInt();
                    m_DisplayScale = object["scale"].toInt(1);
#ifdef Q_OS_MACOS
                    const quint32 targetDisplayId = quint32(object.value("virtualDisplayId").toInt(object.value("displayId").toInt()));
                    m_MacCaptureDisplayId = sequence > 0 ? targetDisplayId : 0;
                    QSaveFile target(m_Directory + "/capture-display");
                    if (!target.open(QIODevice::WriteOnly)) object["error"] = tr("Cannot save capture display identity");
                    else {
                        target.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
                        target.write(QByteArray::number(object["displayId"].toInt()) + ' ' +
                            QByteArray::number(m_DisplayWidth) + ' ' + QByteArray::number(m_DisplayHeight) + ' ' +
                            QByteArray::number(m_DisplayScale) + '\n');
                        if (!target.commit()) object["error"] = tr("Cannot save capture display identity");
                    }
#endif
#ifdef Q_OS_WIN
                    if (sequence > 0) {
                        QFile capture(m_Directory + "/windows-capture-output");
                        m_WindowsCaptureOutput = capture.open(QIODevice::ReadOnly)
                            ? QString::fromUtf8(capture.read(512)).trimmed() : QString();
                    } else {
                        m_WindowsCaptureOutput.clear();
                    }
#endif
#ifdef Q_OS_LINUX
                    if (object.contains("outputName") && object["active"].toBool(true)) {
                        const auto output = object["outputName"].toString();
                        if (output.isEmpty() || output.size() > 128 || output.contains(QRegularExpression("[^A-Za-z0-9_-]"))) {
                            beginStop(tr("Invalid virtual display identity")); return;
                        }
                        m_LinuxOutputName = output;
                        if (m_LinuxX11) m_LinuxX11Lease = object["leaseToken"].toString();
                        m_LinuxPipewireNode = quint32(object.value("pipewireNode").toDouble());
                        if (object.contains("pipewireNode")) m_LinuxGnome = true;
                        m_LinuxPipewireSerial = object["pipewireSerial"].toString();
                        if (object.contains("monitorVendor") && object.contains("monitorProduct")) {
                            m_LinuxGnomeOutputSpec = {
                                object["monitorVendor"].toString(),
                                object["monitorProduct"].toString(),
                                object["monitorSerial"].toString(),
                            };
                        }
                    }
                    if (object.contains("active") && !object["active"].toBool()) {
                        m_DisplayWidth = m_DisplayHeight = 0;
                        m_LinuxGnomeOutputSpec.clear();
                        QFile::remove(m_Directory + "/virtual-display.json");
                        syncLinuxTouchOutput();
                    } else {
#endif
                    if (!saveLinuxDisplayState()) object["error"] = tr("Cannot save virtual display capture state");
#ifdef Q_OS_LINUX
                    syncLinuxTouchOutput();
                    }
#endif
                }
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
                if(sequence>0 && !object.contains("error")) {
                    m_CaretMonitor->start(helperPath(),[this]() -> QStringList {
#ifdef Q_OS_WIN
                        QFile capture(m_Directory+"/windows-capture-output");
                        if(!capture.open(QIODevice::ReadOnly)) return {};
                        const auto name=QString::fromUtf8(capture.read(512)).trimmed();
                        return name.isEmpty() ? QStringList{} : QStringList{name};
#else
                        // Qt and AT-SPI use desktop logical coordinates on
                        // Wayland. Never substitute the primary/physical screen.
                        for(auto* screen:QGuiApplication::screens()) if(screen->name()==m_LinuxOutputName) {
                            const auto r=screen->geometry();
                            return {QString::number(r.x()),QString::number(r.y()),QString::number(r.width()),QString::number(r.height())};
                        }
                        return {};
#endif
                    });
                }
#endif
                if (!object.contains("error")) {
                    if (sequence > 0) {
                        applyWindowMaximizer(m_DisplayAutoMaximize);
                    } else if (m_WindowMaximizer) {
                        m_DisplayAutoMaximize = false;
                        m_WindowMaximizer->stop(m_QueuedDisplayRequest.isEmpty());
                    }
                }
                emit displayResized(sequence, m_DisplayWidth, m_DisplayHeight, object["error"].toString());
                emit changed();
            }
            continue;
        }
        if (object.contains("error")) {
            Diagnostics::instance().record("display", "DeskPort failure stage=virtual-display code=display-failed");
            qWarning() << "Virtual display startup failed:" << object["error"].toString();
#ifdef Q_OS_MACOS
            // A private virtual display can stay unavailable indefinitely: a
            // mirror set WindowServer will not detach, or a private API that
            // stops answering. Retrying it alone leaves the host unreachable,
            // so share this Mac's own screen instead until sharing is cycled.
            if (!m_PhysicalFallback && ++m_DisplayFailures >= 3) {
                m_PhysicalFallback = true;
                beginStop(tr("A private virtual display is unavailable (%1). Sharing this Mac's own screen instead.")
                    .arg(object["error"].toString()));
                return;
            }
#endif
#ifdef Q_OS_LINUX
            if (m_LinuxX11) {
                // An explicit unsupported X11 selection needs repair or a
                // user retry, never physical fallback or an endless loop.
                m_DesiredSharing = false;
                m_RecoveryTimer.stop();
                if (!m_Isolated) QSettings().setValue("host/shareOnLaunch", false);
            }
#endif
#ifdef Q_OS_WIN
            // A missing/denied installed display broker needs repair or an
            // explicit retry. Do not repeatedly request a failed lease.
            m_DesiredSharing = false;
            m_RecoveryTimer.stop();
            if (!m_Isolated) QSettings().setValue("host/shareOnLaunch", false);
#endif
            beginStop(object["error"].toString()); return;
        }
        if (object["displayId"].toInt() > 0 && m_Starting && !m_ServerRequested) {
#ifdef Q_OS_WIN
            m_WindowsVirtualDisplay = object["virtual"].toBool();
            m_DisplayModes = object["displayModes"].toArray();
#endif
            m_DisplayWidth = object["width"].toInt(); m_DisplayHeight = object["height"].toInt();
            m_DisplayScale = object["scale"].toInt(1);
#ifdef Q_OS_LINUX
            m_LinuxOutputName = object["outputName"].toString();
            m_LinuxPipewireNode = quint32(object.value("pipewireNode").toDouble());
            m_LinuxHyprland = object["backend"].toString() == "hyprland";
            m_LinuxHyprlandPolicies = m_LinuxHyprland && object.value("displayPolicy").toBool();
            m_LinuxHyprlandPolicyRequests = m_LinuxHyprland && object.contains("displayPolicy");
            m_LinuxX11 = object["backend"].toString() == "x11";
            if (object.contains("pipewireNode")) m_LinuxGnome = true;
            m_LinuxGnomePolicies = m_LinuxGnome && object["displayPolicy"].toInt() == 1;
            m_LinuxPipewireSerial = object["pipewireSerial"].toString();
            if (object.contains("monitorVendor") && object.contains("monitorProduct")) {
                m_LinuxGnomeOutputSpec = {
                    object["monitorVendor"].toString(),
                    object["monitorProduct"].toString(),
                    object["monitorSerial"].toString(),
                };
            } else {
                m_LinuxGnomeOutputSpec.clear();
            }
            if (m_LinuxOutputName.isEmpty() || m_LinuxOutputName.size() > 128 ||
                m_LinuxOutputName.contains(QRegularExpression("[^A-Za-z0-9_-]"))) {
                beginStop(tr("Invalid virtual display identity")); return;
            }
            if (!saveLinuxDisplayState()) { beginStop(tr("Cannot save virtual display capture state")); return; }
            syncLinuxTouchOutput();
#endif
            startServer(object["displayId"].toInt());
        }
    }
}
