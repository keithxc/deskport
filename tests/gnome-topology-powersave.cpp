// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated D-Bus regression suite for Mutter PowerSaveMode ownership,
// wake-before-apply ordering, error-path safety, and guardian crash recovery.
#include "gnome-display.h"
#include "gnome-topology.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QVariant>
#include <cassert>
#include <cstdint>
#include <cstdio>

namespace {

struct MockState {
    QMutex mutex;
    uint serial = 1;
    int powerSaveMode = 0;
    bool failGetCurrentState = false;
    bool failApply = false;
    bool failSetPowerSave = false;
    QList<Monitor> monitors;
    QList<Logical> logical;
    QStringList events;
};

Monitor makeMonitor(const QString& connector, const QString& vendor, const QString& product,
                    const QString& serialNo, int w, int h, double scale = 1.0,
                    bool isCurrent = true, bool forLease = false) {
    QVariantMap modeProps;
    if (isCurrent) modeProps["is-current"] = true;
    modeProps["refresh-rate-mode"] = QStringLiteral("fixed");
    modeProps["is-interlaced"] = false;
    const QString modeId = QStringLiteral("%1x%2@60").arg(w).arg(h);
    QList<double> scales{1.0, 2.0};
    if (!scales.contains(scale)) scales.append(scale);
    QList<Mode> modes{{{modeId, w, h, 60.0, scale, scales, modeProps}}};
    QVariantMap props;
    if (forLease) props["is-for-lease"] = true;
    return {{Spec{{connector, vendor, product, serialNo}}, modes, props}};
}

Logical makeLogical(int x, int y, double scale, bool primary, const QList<Spec>& specs) {
    return {{x, y, scale, uint(0), primary, specs, QVariantMap{}}};
}

class MockDisplayConfig final : public QDBusVirtualObject {
public:
    explicit MockDisplayConfig(MockState* state) : state_(state) {}

    QString introspect(const QString&) const override {
        return QStringLiteral(
            "<node>"
            "  <interface name='org.gnome.Mutter.DisplayConfig'>"
            "    <property name='PowerSaveMode' type='i' access='readwrite'/>"
            "  </interface>"
            "</node>");
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override {
        QMutexLocker lock(&state_->mutex);
        const auto iface = message.interface();
        const auto member = message.member();

        if (iface == QLatin1String("org.freedesktop.DBus.Properties") && member == QLatin1String("Get")) {
            const auto args = message.arguments();
            if (args.size() == 2 && args[0].toString() == QLatin1String("org.gnome.Mutter.DisplayConfig") &&
                args[1].toString() == QLatin1String("PowerSaveMode")) {
                state_->events.append(QStringLiteral("GetPowerSaveMode=%1").arg(state_->powerSaveMode));
                auto reply = message.createReply();
                reply.setArguments({QVariant::fromValue(QDBusVariant(QVariant::fromValue(qint32(state_->powerSaveMode))))});
                connection.send(reply);
                return true;
            }
        }

        if (iface == QLatin1String("org.freedesktop.DBus.Properties") && member == QLatin1String("Set")) {
            const auto args = message.arguments();
            if (args.size() == 3 && args[0].toString() == QLatin1String("org.gnome.Mutter.DisplayConfig") &&
                args[1].toString() == QLatin1String("PowerSaveMode")) {
                const auto val = args[2].value<QDBusVariant>().variant().toInt();
                state_->events.append(QStringLiteral("SetPowerSaveMode(%1)").arg(val));
                if (state_->failSetPowerSave) {
                    connection.send(message.createErrorReply(QDBusError::Failed, QStringLiteral("Simulated DPMS Set failure")));
                    return true;
                }
                state_->powerSaveMode = val;
                connection.send(message.createReply());
                return true;
            }
        }

        if (iface == QLatin1String("org.gnome.Mutter.DisplayConfig") && member == QLatin1String("GetCurrentState")) {
            if (state_->failGetCurrentState) {
                connection.send(message.createErrorReply(QDBusError::Failed, QStringLiteral("Simulated GetCurrentState failure")));
                return true;
            }
            QVariantMap props;
            props["layout-mode"] = uint(1);
            props["supports-changing-layout-mode"] = false;
            auto reply = message.createReply();
            reply.setArguments({
                QVariant::fromValue(state_->serial),
                QVariant::fromValue(state_->monitors),
                QVariant::fromValue(state_->logical),
                QVariant::fromValue(props),
            });
            connection.send(reply);
            return true;
        }

        if (iface == QLatin1String("org.gnome.Mutter.DisplayConfig") && member == QLatin1String("ApplyMonitorsConfig")) {
            const auto args = message.arguments();
            const uint method = args.value(1).toUInt();
            state_->events.append(QStringLiteral("ApplyMonitorsConfig(method=%1)").arg(method));
            if (state_->failApply) {
                connection.send(message.createErrorReply(QDBusError::Failed, QStringLiteral("Simulated ApplyMonitorsConfig rejection")));
                return true;
            }
            if (method == 1) {
                const auto configs = qdbus_cast<QList<ConfigLogical>>(args.value(2));
                QList<Logical> nextLogical;
                for (const auto& group : configs) {
                    QList<Spec> specs;
                    for (const auto& cm : std::get<5>(group.v)) {
                        const QString conn = std::get<0>(cm.v);
                        for (const auto& m : state_->monitors) {
                            if (std::get<0>(std::get<0>(m.v).v) == conn) {
                                specs.append(std::get<0>(m.v));
                                break;
                            }
                        }
                    }
                    nextLogical.append(makeLogical(std::get<0>(group.v), std::get<1>(group.v),
                                                   std::get<2>(group.v), std::get<4>(group.v), specs));
                }
                state_->logical = nextLogical;
                state_->serial++;
            }
            connection.send(message.createReply());
            return true;
        }

        return false;
    }

private:
    MockState* state_;
};

class MockThread final : public QThread {
public:
    explicit MockThread(MockState* state) : state_(state) {}

    bool startAndWait() {
        start();
        while (!ready_.loadRelaxed()) QThread::msleep(5);
        return ok_;
    }

    void stop() {
        quit();
        wait();
    }

protected:
    void run() override {
        auto conn = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("mock-mutter"));
        MockDisplayConfig obj(state_);
        ok_ = conn.isConnected() &&
              conn.registerVirtualObject(QStringLiteral("/org/gnome/Mutter/DisplayConfig"), &obj) &&
              conn.registerService(QStringLiteral("org.gnome.Mutter.DisplayConfig"));
        ready_.storeRelease(1);
        if (ok_) exec();
        conn.unregisterService(QStringLiteral("org.gnome.Mutter.DisplayConfig"));
        conn.unregisterObject(QStringLiteral("/org/gnome/Mutter/DisplayConfig"));
        QDBusConnection::disconnectFromBus(QStringLiteral("mock-mutter"));
    }

private:
    MockState* state_;
    QAtomicInt ready_{0};
    bool ok_ = false;
};

int indexOfPrefix(const QStringList& events, const QString& prefix) {
    for (int i = 0; i < events.size(); ++i)
        if (events[i].startsWith(prefix)) return i;
    return -1;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "--restore-mutter") {
        return restoreGnomeDisplay(QString::fromLocal8Bit(argv[2]));
    }
    assert(qEnvironmentVariableIsSet("DESKPORT_TEST_PRIVATE_BUS"));

    GnomeTopology::registerTypes();

    MockState state;
    MockThread server(&state);
    assert(server.startAndWait());

    const Spec physSpec{{"HDMI-1", "DEL", "U2723QE", "PHYS-001"}};
    const Spec hotplugSpec{{"DP-2", "LG", "27UP850", "PHYS-002"}};
    const Spec ownedSpec{{"Meta-0", "MetaVendor", "Virtual remote monitor", "0x000001"}};
    const Spec foreignSpec{{"Meta-1", "MetaVendor", "Virtual remote monitor", "0x000002"}};
    const QJsonArray ownedSpecJson{"Meta-0", "MetaVendor", "Virtual remote monitor", "0x000001"};

    GnomeTopology topology;

    // 1. Primary-only with physical monitor requests DPMS blanking on initial configure AND resize.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = 0;
        state.monitors = {
            makeMonitor("HDMI-1", "DEL", "U2723QE", "PHYS-001", 1920, 1080),
        };
        state.logical = {makeLogical(0, 0, 1.0, true, {physSpec})};
        state.events.clear();
    }
    QJsonObject baseline = topology.snapshot();
    assert(!baseline.isEmpty());
    baseline["policy"] = 1;
    baseline["ownedSpec"] = ownedSpecJson;

    {
        QMutexLocker lock(&state.mutex);
        state.monitors.append(makeMonitor("Meta-0", "MetaVendor", "Virtual remote monitor", "0x000001", 1280, 800));
        state.logical.append(makeLogical(1920, 0, 1.0, false, {ownedSpec}));
        state.events.clear();
    }
    bool wantsBlank = false;
    assert(topology.configure(baseline, QStringLiteral("Meta-0"), 1, 1280, 800, 1, &wantsBlank));
    assert(wantsBlank);
    assert(GnomeTopology::powerSaveMode() == 0); // configure() does not set OFF before journal is armed
    assert(GnomeTopology::setPowerSaveMode(3));
    baseline["powerSaveBlanked"] = true;
    assert(GnomeTopology::powerSaveMode() == 3);

    // Second configure (resize/reconcile) after HDMI-1 is already omitted from logical must STILL want blanking.
    wantsBlank = false;
    assert(topology.configure(baseline, QStringLiteral("Meta-0"), 1, 1280, 800, 1, &wantsBlank));
    assert(wantsBlank);
    assert(GnomeTopology::powerSaveMode() == 3);

    // 2. Restore (prepareRemoval=true) MUST wake PowerSaveMode=0 STRICTLY BEFORE ApplyMonitorsConfig.
    {
        QMutexLocker lock(&state.mutex);
        state.events.clear();
    }
    assert(topology.restore(baseline, true));
    {
        QMutexLocker lock(&state.mutex);
        const int wakeIdx = indexOfPrefix(state.events, QStringLiteral("SetPowerSaveMode(0)"));
        const int applyIdx = indexOfPrefix(state.events, QStringLiteral("ApplyMonitorsConfig("));
        assert(wakeIdx >= 0 && applyIdx > wakeIdx);
        assert(state.powerSaveMode == 0);
    }

    // 3. Restore failure (ApplyMonitorsConfig rejected OR GetCurrentState failed) MUST still wake DPMS OFF -> ON.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = 3;
        state.failApply = true;
        state.logical = {makeLogical(0, 0, 1.0, true, {ownedSpec})};
        state.events.clear();
    }
    assert(!topology.restore(baseline, false));
    assert(GnomeTopology::powerSaveMode() == 0);
    {
        QMutexLocker lock(&state.mutex);
        state.failApply = false;
        state.powerSaveMode = 3;
        state.failGetCurrentState = true;
    }
    assert(!topology.restore(baseline, false));
    assert(GnomeTopology::powerSaveMode() == 0);
    {
        QMutexLocker lock(&state.mutex);
        state.failGetCurrentState = false;
    }

    // 4. Ownership isolation: if DeskPort did NOT own powerSaveBlanked, restore/configure must NOT wake pre-existing DPMS OFF.
    {
        QJsonObject unownedBaseline = baseline;
        unownedBaseline.remove("powerSaveBlanked");
        {
            QMutexLocker lock(&state.mutex);
            state.powerSaveMode = 3;
            state.logical = {makeLogical(0, 0, 1.0, true, {physSpec}), makeLogical(1920, 0, 1.0, false, {ownedSpec})};
            state.events.clear();
        }
        assert(topology.configure(unownedBaseline, QStringLiteral("Meta-0"), 2, 1280, 800, 1, &wantsBlank));
        assert(!wantsBlank);
        assert(topology.restore(unownedBaseline, true));
        assert(topology.restore(unownedBaseline, false));
        QMutexLocker lock(&state.mutex);
        assert(state.powerSaveMode == 3);
        assert(indexOfPrefix(state.events, QStringLiteral("SetPowerSaveMode(")) == -1);
    }

    // 5. Headless host (no physical monitors in baseline) must NOT request DPMS blanking.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = 0;
        state.monitors = {};
        state.logical = {};
    }
    QJsonObject headlessBaseline = topology.snapshot();
    assert(!headlessBaseline.isEmpty());
    headlessBaseline["policy"] = 1;
    headlessBaseline["ownedSpec"] = ownedSpecJson;
    {
        QMutexLocker lock(&state.mutex);
        state.monitors = {makeMonitor("Meta-0", "MetaVendor", "Virtual remote monitor", "0x000001", 1280, 800)};
        state.logical = {makeLogical(0, 0, 1.0, true, {ownedSpec})};
        state.events.clear();
    }
    wantsBlank = true;
    assert(topology.configure(headlessBaseline, QStringLiteral("Meta-0"), 1, 1280, 800, 1, &wantsBlank));
    assert(!wantsBlank);
    assert(GnomeTopology::powerSaveMode() == 0);

    // 6. Hotplugged physical monitor during blanked primary-only mode wakes DPMS STRICTLY BEFORE ApplyMonitorsConfig.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = 3;
        state.monitors = {
            makeMonitor("HDMI-1", "DEL", "U2723QE", "PHYS-001", 1920, 1080),
            makeMonitor("Meta-0", "MetaVendor", "Virtual remote monitor", "0x000001", 1280, 800),
            makeMonitor("DP-2", "LG", "27UP850", "PHYS-002", 2560, 1440),
        };
        state.logical = {
            makeLogical(0, 0, 1.0, false, {physSpec}),
            makeLogical(1920, 0, 1.0, true, {ownedSpec}),
            makeLogical(3200, 0, 1.0, false, {hotplugSpec}),
        };
        state.events.clear();
    }
    wantsBlank = true;
    assert(topology.configure(baseline, QStringLiteral("Meta-0"), 1, 1280, 800, 1, &wantsBlank));
    assert(!wantsBlank);
    {
        QMutexLocker lock(&state.mutex);
        assert(state.powerSaveMode == 0);
        const int wakeIdx = indexOfPrefix(state.events, QStringLiteral("SetPowerSaveMode(0)"));
        const int applyIdx = indexOfPrefix(state.events, QStringLiteral("ApplyMonitorsConfig("));
        assert(wakeIdx >= 0 && applyIdx > wakeIdx);
    }

    // 7. Foreign virtual monitor attaches while blanked: physical policy suspends AND DPMS wakes to ON.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = 3;
        state.monitors = {
            makeMonitor("HDMI-1", "DEL", "U2723QE", "PHYS-001", 1920, 1080),
            makeMonitor("Meta-0", "MetaVendor", "Virtual remote monitor", "0x000001", 1280, 800),
            makeMonitor("Meta-1", "MetaVendor", "Virtual remote monitor", "0x000002", 800, 600),
        };
        state.logical = {
            makeLogical(0, 0, 1.0, true, {ownedSpec}),
            makeLogical(1280, 0, 1.0, false, {foreignSpec}),
        };
        state.events.clear();
    }
    assert(!topology.configure(baseline, QStringLiteral("Meta-0"), 1, 1280, 800, 1, &wantsBlank));
    assert(!wantsBlank);
    assert(GnomeTopology::powerSaveMode() == 0);

    // 8. Unsupported PowerSaveMode (-1): never issue Properties.Set per DisplayConfig XML spec.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = -1;
        state.events.clear();
    }
    assert(GnomeTopology::wakePowerSaveIfBlanked());
    {
        QMutexLocker lock(&state.mutex);
        assert(indexOfPrefix(state.events, QStringLiteral("SetPowerSaveMode(")) == -1);
    }

    // 9. SetPowerSaveMode D-Bus error returns false instead of silently succeeding.
    {
        QMutexLocker lock(&state.mutex);
        state.powerSaveMode = 0;
        state.failSetPowerSave = true;
    }
    QString err;
    assert(!GnomeTopology::setPowerSaveMode(3, &err));
    assert(!err.isEmpty());
    {
        QMutexLocker lock(&state.mutex);
        state.failSetPowerSave = false;
    }

    // 10. Guardian crash recovery (--restore-mutter <journal>) wakes DPMS BEFORE re-applying physical outputs.
    {
        QTemporaryDir dir;
        assert(dir.isValid());
        const QString journalPath = dir.path() + QStringLiteral("/mutter-test.json");
        QJsonObject crashJournal = baseline;
        crashJournal["leaseOwner"] = QStringLiteral(":1.999999"); // dead owner
        crashJournal["powerSaveBlanked"] = true;
        QFile f(journalPath);
        assert(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(crashJournal).toJson());
        f.close();

        {
            QMutexLocker lock(&state.mutex);
            state.powerSaveMode = 3;
            // Virtual monitor already gone after owner crash; physical monitor still omitted from logical.
            state.monitors = {
                makeMonitor("HDMI-1", "DEL", "U2723QE", "PHYS-001", 1920, 1080),
            };
            state.logical = {};
            state.events.clear();
        }

        QProcess guardian;
        guardian.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--restore-mutter"), journalPath});
        assert(guardian.waitForStarted(3000));
        assert(guardian.waitForReadyRead(5000));
        assert(guardian.readLine().trimmed() == "ready");
        guardian.closeWriteChannel();
        assert(guardian.waitForFinished(5000));
        assert(guardian.exitCode() == 0);
        assert(!QFile::exists(journalPath));

        QMutexLocker lock(&state.mutex);
        assert(state.powerSaveMode == 0);
        const int wakeIdx = indexOfPrefix(state.events, QStringLiteral("SetPowerSaveMode(0)"));
        const int applyIdx = indexOfPrefix(state.events, QStringLiteral("ApplyMonitorsConfig("));
        assert(wakeIdx >= 0 && applyIdx > wakeIdx);
        assert(state.logical.size() == 1);
    }

    server.stop();
    puts("GnomeTopology PowerSaveMode isolated D-Bus suite passed (10/10 scenarios).");
    return 0;
}
