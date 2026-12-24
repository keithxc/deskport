#include "linuxtouchmapper.h"
#include <QProcess>
#include <QStandardPaths>
#include <QVariant>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#endif

LinuxTouchMapper::LinuxTouchMapper(bool isolated, QObject* parent)
    : QObject(parent), m_Isolated(isolated) {
    m_X11Debounce.setSingleShot(true);
    m_X11Debounce.setInterval(150);
    connect(&m_X11Debounce, &QTimer::timeout, this, &LinuxTouchMapper::applyX11);
    connect(&m_InputWatcher, &QFileSystemWatcher::directoryChanged, this, &LinuxTouchMapper::onInputDirectoryChanged);
}

LinuxTouchMapper::~LinuxTouchMapper() {
    clear();
}

void LinuxTouchMapper::configure(Backend backend, const QString& outputName, const QStringList& monitorSpec) {
    if (m_Isolated) return;
    const QString nextOutput = LinuxTouchMapping::validOutputName(outputName) ? outputName : QString();
    const QStringList nextGnomeSpec = LinuxTouchMapping::validGnomeOutputSpec(monitorSpec) ? monitorSpec : QStringList();
    if (m_Backend == backend && m_OutputName == nextOutput && m_GnomeOutputSpec == nextGnomeSpec) return;

    if (m_Backend == Backend::Hyprland && (backend != Backend::Hyprland || nextOutput.isEmpty()) && !m_OutputName.isEmpty()) {
        applyHyprland(QString());
    }
    if (m_Backend == Backend::Gnome && (backend != Backend::Gnome || nextGnomeSpec.isEmpty()) && !m_GnomeOutputSpec.isEmpty()) {
        applyGnome(QStringList());
    }
    if (m_Backend == Backend::X11 && (backend != Backend::X11 || nextOutput.isEmpty())) {
        m_X11Debounce.stop();
        if (!m_InputWatcher.directories().isEmpty()) m_InputWatcher.removePaths(m_InputWatcher.directories());
    }

    m_Backend = backend;
    m_OutputName = nextOutput;
    m_GnomeOutputSpec = nextGnomeSpec;

#ifdef Q_OS_LINUX
    if (m_Backend == Backend::KWin) {
        if (!m_KWinConnected) {
            m_KWinConnected = QDBusConnection::sessionBus().connect(
                QStringLiteral("org.kde.KWin"),
                QStringLiteral("/org/kde/KWin/InputDevice"),
                QStringLiteral("org.kde.KWin.InputDeviceManager"),
                QStringLiteral("deviceAdded"),
                this,
                SLOT(onKWinDeviceAdded(QString)));
        }
        applyKWinAll();
    } else if (m_Backend == Backend::Hyprland) {
        if (!m_OutputName.isEmpty()) applyHyprland(m_OutputName);
    } else if (m_Backend == Backend::Gnome) {
        if (!m_GnomeOutputSpec.isEmpty()) applyGnome(m_GnomeOutputSpec);
    } else if (m_Backend == Backend::X11) {
        if (!m_OutputName.isEmpty()) {
            if (!m_InputWatcher.directories().contains(QStringLiteral("/dev/input"))) {
                m_InputWatcher.addPath(QStringLiteral("/dev/input"));
            }
            applyX11();
        }
    }
#endif
}

void LinuxTouchMapper::clear() {
    if (m_Isolated) return;
    const Backend previous = m_Backend;
    const bool hadOutput = !m_OutputName.isEmpty() || !m_GnomeOutputSpec.isEmpty();
    m_OutputName.clear();
    m_GnomeOutputSpec.clear();
    m_X11Debounce.stop();
    if (!m_InputWatcher.directories().isEmpty()) m_InputWatcher.removePaths(m_InputWatcher.directories());
    if (!hadOutput) {
        m_Backend = Backend::None;
        return;
    }
#ifdef Q_OS_LINUX
    if (previous == Backend::KWin) applyKWinAll();
    else if (previous == Backend::Hyprland) applyHyprland(QString());
    else if (previous == Backend::Gnome) applyGnome(QStringList());
#else
    Q_UNUSED(previous);
#endif
    m_Backend = Backend::None;
}

void LinuxTouchMapper::onKWinDeviceAdded(const QString& sysName) {
    if (m_Isolated || m_Backend != Backend::KWin || m_OutputName.isEmpty() || sysName.isEmpty()) return;
    applyKWinDevice(sysName);
}

void LinuxTouchMapper::onInputDirectoryChanged() {
    if (m_Isolated || m_Backend != Backend::X11 || m_OutputName.isEmpty()) return;
    m_X11Debounce.start();
}

void LinuxTouchMapper::applyKWinAll() {
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    auto query = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/kde/KWin/InputDevice"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    query << QStringLiteral("org.kde.KWin.InputDeviceManager") << QStringLiteral("devicesSysNames");
    const auto reply = bus.call(query, QDBus::Block, 500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;
    const auto sysNames = qvariant_cast<QDBusVariant>(reply.arguments().constFirst()).variant().toStringList();
    for (const auto& sysName : sysNames) {
        if (!sysName.isEmpty()) applyKWinDevice(sysName);
    }
#endif
}

void LinuxTouchMapper::applyKWinDevice(const QString& sysName) {
#ifdef Q_OS_LINUX
    if (sysName.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")))) return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString path = QStringLiteral("/org/kde/KWin/InputDevice/") + sysName;

    auto readProperty = [&](const QString& property) -> QVariant {
        auto message = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.KWin"), path,
            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        message << QStringLiteral("org.kde.KWin.InputDevice") << property;
        const auto reply = bus.call(message, QDBus::Block, 250);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return {};
        return qvariant_cast<QDBusVariant>(reply.arguments().constFirst()).variant();
    };

    const QString name = readProperty(QStringLiteral("name")).toString();
    if (!LinuxTouchMapping::isDeskPortPointerDevice(name)) return;
    const bool isPointer = readProperty(QStringLiteral("touch")).toBool() ||
                           readProperty(QStringLiteral("tabletTool")).toBool();
    if (!isPointer) return;

    auto set = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"), path,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
    set << QStringLiteral("org.kde.KWin.InputDevice")
        << QStringLiteral("outputName")
        << QVariant::fromValue(QDBusVariant(m_OutputName));
    bus.call(set, QDBus::NoBlock);
#else
    Q_UNUSED(sysName);
#endif
}

void LinuxTouchMapper::applyHyprland(const QString& outputName) {
#ifdef Q_OS_LINUX
    if (qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")) return;
    const QString executable = QStandardPaths::findExecutable(QStringLiteral("hyprctl"));
    if (executable.isEmpty()) return;
    const QString seat = qEnvironmentVariable("XDG_SEAT");
    for (const auto& deviceName : LinuxTouchMapping::deviceNamesForSeat(seat)) {
        runDetached(executable, LinuxTouchMapping::hyprlandBindArgs(
            LinuxTouchMapping::hyprlandDeviceKey(deviceName), outputName));
    }
#else
    Q_UNUSED(outputName);
#endif
}

void LinuxTouchMapper::applyX11() {
#ifdef Q_OS_LINUX
    if (m_OutputName.isEmpty() || qEnvironmentVariableIsEmpty("DISPLAY")) return;
    const QString executable = QStandardPaths::findExecutable(QStringLiteral("xinput"));
    if (executable.isEmpty()) return;
    const QString seat = qEnvironmentVariable("XDG_SEAT");
    for (const auto& deviceName : LinuxTouchMapping::deviceNamesForSeat(seat)) {
        runDetached(executable, LinuxTouchMapping::xinputBindArgs(deviceName, m_OutputName));
    }
#endif
}

void LinuxTouchMapper::applyGnome(const QStringList& monitorSpec) {
#ifdef Q_OS_LINUX
    const QString executable = QStandardPaths::findExecutable(QStringLiteral("gsettings"));
    if (executable.isEmpty()) return;
    if (monitorSpec.isEmpty()) {
        runDetached(executable, LinuxTouchMapping::gnomeResetOutputArgs(
            LinuxTouchMapping::kGnomeTouchSchema, LinuxTouchMapping::kGnomeTouchPath));
        runDetached(executable, LinuxTouchMapping::gnomeResetOutputArgs(
            LinuxTouchMapping::kGnomeTabletSchema, LinuxTouchMapping::kGnomeTabletPath));
        return;
    }
    const QString variant = LinuxTouchMapping::gnomeOutputVariant(monitorSpec);
    if (variant.isEmpty()) return;
    runDetached(executable, LinuxTouchMapping::gnomeSetOutputArgs(
        LinuxTouchMapping::kGnomeTouchSchema, LinuxTouchMapping::kGnomeTouchPath, variant));
    runDetached(executable, LinuxTouchMapping::gnomeSetOutputArgs(
        LinuxTouchMapping::kGnomeTabletSchema, LinuxTouchMapping::kGnomeTabletPath, variant));
    runDetached(executable, LinuxTouchMapping::gnomeTabletMappingArgs(true));
#else
    Q_UNUSED(monitorSpec);
#endif
}

void LinuxTouchMapper::runDetached(const QString& executable, const QStringList& args) {
    QProcess::startDetached(executable, args);
}
