#include "diagnostics.h"
#include <QSysInfo>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#ifdef Q_OS_LINUX
#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>
#endif
#include "hostmanager.h"
#include "hostcaretmonitor.h"
#include "hostwindowmaximizer.h"
#include "linuxtouchmapper.h"
#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#endif
#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHashFunctions>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QNetworkProxy>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

namespace {
#ifdef Q_OS_LINUX
// KWin EOF recovery: pre-removal preparation (5 s), final recovery (20 s),
// and owned recovery-process reap (1 s). The timer starts at display EOF.
constexpr int DisplayShutdownGraceMs = 26000;
#else
constexpr int DisplayShutdownGraceMs = 9000;
#endif
// Explicit troubleshooting opt-in only. Diagnostics keep fixed event classes and
// drop raw text; DESKPORT_HOST_LOG names a private file that receives the
// helpers' raw output (addresses and paths included), capped at 32 MiB.
void rawHostLog(const QByteArray& output) {
    static const QString path = qEnvironmentVariable("DESKPORT_HOST_LOG");
    static QFile* file = nullptr;
    if (path.isEmpty() || output.isEmpty()) return;
    if (!file) {
        file = new QFile(path);
        if (!file->open(QIODevice::WriteOnly | QIODevice::Append) ||
            !file->setPermissions(QFile::ReadOwner | QFile::WriteOwner)) { file->close(); return; }
    }
    if (!file->isOpen() || file->size() > 32 * 1024 * 1024) return;
    file->write(output); file->flush();
}
}

HostManager::HostManager(QObject *parent, const QString &directory, bool interactive) : QObject(parent) {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    m_CaretMonitor=new HostCaretMonitor(this,[this](const QJsonObject& caret){emit caretChanged(caret);});
    connect(&m_Display,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this]{m_CaretMonitor->stop();});
#endif
    m_Isolated = !directory.isEmpty();
    m_WindowMaximizer = new HostWindowMaximizer(m_Isolated, this);
    connect(&m_Display, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this] {
        m_DisplayAutoMaximize = false;
        if (m_WindowMaximizer) m_WindowMaximizer->stop(false);
    });
#ifdef Q_OS_LINUX
    m_LinuxTouchMapper = new LinuxTouchMapper(m_Isolated, this);
#endif
#ifdef Q_OS_LINUX
    // Only our Sunshine children own these ports. A crashed GUI must release
    // them even if the child ignores SIGTERM; the display helper separately
    // receives stdin EOF so it can restore the physical layout first.
    for (auto child : {&m_Server, &m_Credentials}) {
        const auto parentPid = ::getpid();
        child->setChildProcessModifier([child, parentPid] {
            if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
                child->failChildProcessModifier("prctl(PR_SET_PDEATHSIG)", errno);
#else
                ::_exit(127);
#endif
            }
            // The parent may die between fork and installing the signal. A
            // subreaper can adopt us, so comparing against PID 1 is insufficient.
            if (::getppid() != parentPid) ::_exit(127);
        });
    }
#endif
#ifdef Q_OS_WIN
    // Own only our QProcess children. Never look up or terminate hosts by name.
    auto job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        m_WindowsHostJob = job;
        for (auto child : {&m_Server, &m_Credentials}) {
            connect(child, &QProcess::started, this, [this, child] {
                auto process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(child->processId()));
                const bool owned = process && AssignProcessToJobObject(HANDLE(m_WindowsHostJob), process);
                if (process) CloseHandle(process);
                if (!owned) {
                    child->kill();
                    beginStop(tr("Cannot establish private Windows host process ownership"));
                }
            });
        }
    } else if (job) CloseHandle(job);
#endif
    m_RecoveryTimer.setSingleShot(true);
    connect(&m_RecoveryTimer, &QTimer::timeout, this, [this] {
        if (!m_DesiredSharing || m_ShuttingDown || running()) return;
        start(m_RequestedWidth, m_RequestedHeight);
        if (!running()) scheduleRecovery();
    });
    if (m_Isolated) {
        const int testParkMs = qEnvironmentVariableIntValue("DESKPORT_TEST_PARK_TIMEOUT_MS");
        if (testParkMs > 0) m_ParkedDisplayTimeoutMs = testParkMs;
    }
    m_ParkedDisplayTimer.setSingleShot(true);
    connect(&m_ParkedDisplayTimer, &QTimer::timeout, this, [this] { unparkDisplay(true); });
    connect(&m_ParkedInputMonitor, &QTimer::timeout, this, [this] {
        if (!m_DisplayParked) { m_ParkedInputMonitor.stop(); return; }
        const auto current = localHidEventCount();
        if (!m_ParkedInputArmed) {
            m_ParkedHidCounter = current;
            m_ParkedInputArmed = true;
            m_ParkedInputMonitor.start(1000);
            return;
        }
        if (current != m_ParkedHidCounter) unparkDisplay(true);
    });
    m_UnattendedMonitor.setInterval(10000);
    connect(&m_UnattendedMonitor, &QTimer::timeout, this, &HostManager::refreshUnattended);
    connect(&m_UnattendedWatcher, &QFileSystemWatcher::directoryChanged, this, &HostManager::refreshUnattended);
    connect(&m_UnattendedWatcher, &QFileSystemWatcher::fileChanged, this, &HostManager::refreshUnattended);
    if (!m_Isolated) {
        const int savedPort = QSettings().value("host/port", DeskPortNetwork::DefaultBasePort).toInt();
        if (DeskPortNetwork::isPrivateBase(savedPort)) m_BasePort = savedPort;
    }
    connect(this, &HostManager::displayResized, this, [this](int sequence, int, int, const QString& error) {
        if (sequence >= 0 || m_QueuedDisplayRequest.isEmpty()) return;
        const auto pending = m_QueuedDisplayRequest; m_QueuedDisplayRequest = {};
        // Both native helpers can retain failed local recovery while validating
        // an independent workspace for the next authenticated controller.
        if (!resizeDisplay(pending["width"].toInt(), pending["height"].toInt(),
                pending["scale"].toInt(), pending["seq"].toInt(), pending["policy"].toInt(),
                pending["autoMaximize"].toBool())) {
            emit displayResized(pending["seq"].toInt(), m_DisplayWidth, m_DisplayHeight,
                                error.isEmpty() ? QStringLiteral("Display restoration did not complete") : error);
        }
    });
    // Drain child pipes even while disabled. Raw data remains transient; no raw
    // file handles are inherited, and toggles affect already-running children.
    const auto consumeHost = [this](const QByteArray& output) {
        Diagnostics::instance().ingest("host", output);
        rawHostLog(output);
        // Operational status must work without diagnostic files. Fixed messages only.
        m_DiagnosticStatusBuffer = (m_DiagnosticStatusBuffer + output).right(4096);
        if (m_DiagnosticStatusBuffer.contains("No screen capture permission"))
            setStatus(tr("Screen recording permission is required. Authorize DeskPort in system settings, then restart sharing."));
        else if (m_DiagnosticStatusBuffer.contains("Video failed to find working encoder"))
            setStatus(tr("Screen capture could not start. Check screen recording permission and encoder availability."));
    };
    connect(&m_Server, &QProcess::readyReadStandardOutput, this, [this, consumeHost] { consumeHost(m_Server.readAllStandardOutput()); });
    connect(&m_Server, &QProcess::readyReadStandardError, this, [this, consumeHost] { consumeHost(m_Server.readAllStandardError()); });
    connect(&m_Display, &QProcess::readyReadStandardError, this, [this] {
        const auto output = m_Display.readAllStandardError();
        Diagnostics::instance().ingest("display", output);
        rawHostLog(output);
    });
    m_Network.setProxy(QNetworkProxy::NoProxy);
    m_Directory = directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/host" : directory;
    m_Status = available() ? tr("Sharing is off") : tr("The bundled DeskPort host is missing. Repair the installation to enable sharing.");
    connect(&m_Display, &QProcess::readyReadStandardOutput, this, &HostManager::handleDisplayOutput);
    connect(&m_Server, &QProcess::started, this, [this] {
        Diagnostics::instance().record("host", "Host started");
        if (m_Stopping) { m_Server.terminate(); return; }
        m_Starting = false;
        m_DisplayFailures = 0;
        if (!m_Isolated) QSettings().setValue("host/port", m_BasePort);
        setStatus(tr("Sharing has started. Connect from an approved device to check picture, sound and control."));
        const auto generation = m_Generation;
        QTimer::singleShot(60000, this, [this, generation] {
            if (generation == m_Generation && m_Server.state() == QProcess::Running) m_RecoveryAttempt = 0;
        });
    });
    const auto watchProcess = [this](QProcess *process, const QString &label) {
        connect(process, &QProcess::errorOccurred, this, [this, process, label](QProcess::ProcessError) {
            if (m_Stopping) { finishStop(); return; }
            beginStop(tr("%1 failed: %2. You can retry after cleanup.").arg(label, process->errorString()));
        });
        connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this, label](int code, QProcess::ExitStatus) {
            if (m_Stopping) { finishStop(); return; }
            beginStop(tr("%1 stopped (%2). See host logs, then retry.").arg(label).arg(code));
        });
    };
    connect(&m_Display, &QProcess::started, this, [] { Diagnostics::instance().record("display", "Display started"); });
    watchProcess(&m_Server, tr("Host"));
    watchProcess(&m_Display, tr("Virtual display"));
    connect(&m_Credentials, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_Stopping) { finishStop(); return; }
        beginStop(tr("Could not initialize host authentication"));
    });
    connect(&m_Credentials, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus exitStatus) {
        if (m_Stopping) { finishStop(); return; }
        if (!m_Starting) return;
        if (code != 0 || exitStatus != QProcess::NormalExit) {
            beginStop(tr("Could not initialize host authentication")); return;
        }
        m_DiagnosticStatusBuffer.clear();
#ifdef Q_OS_WIN
        m_Server.setWorkingDirectory(QFileInfo(serverPath()).absolutePath());
#else
        m_Server.setWorkingDirectory(m_Directory);
#endif
        m_Server.setProcessChannelMode(QProcess::SeparateChannels);
        // The child cannot inherit these listeners. Release immediately before
        // starting it; bind failures still clean up only our own processes.
        m_Ports.release();
        m_Server.start(serverPath(), {m_Directory + "/sunshine.conf"});
    });
    initTrayMenu(interactive);
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_ShuttingDown = true; m_RecoveryTimer.stop(); updateUnattendedMonitor(); beginStop(tr("Sharing is off")); });
    initStartup(interactive, directory);
}

void HostManager::scheduleRecovery() {
    if (!m_DesiredSharing || m_ShuttingDown || m_RecoveryTimer.isActive()) return;
    const int delay = qMin(60, 5 * (1 << qMin(m_RecoveryAttempt++, 4)));
    m_RecoveryTimer.start(delay * 1000);
    setStatus(m_StopStatus + tr(" Retrying automatically in %1 seconds.").arg(delay));
}

HostManager::~HostManager() {
    m_ShuttingDown = true; m_RecoveryTimer.stop(); updateUnattendedMonitor();
    // The event loop may already be gone during application shutdown. Normal UI
    // stops are asynchronous; only destruction waits for our own child processes.
    beginStop(tr("Sharing is off"));
    for (auto process : {&m_Credentials, &m_Server, &m_Display}) {
        process->disconnect(this);
        if (process == &m_Display) process->closeWriteChannel();
        const int grace = process == &m_Display ? DisplayShutdownGraceMs : 2500;
        if (process->state() != QProcess::NotRunning && !process->waitForFinished(grace)) {
            process->kill(); process->waitForFinished(1000);
        }
    }
#ifdef Q_OS_WIN
    if (m_WindowsHostJob) CloseHandle(HANDLE(m_WindowsHostJob));
#endif
    delete m_Menu;
}

QString HostManager::helperPath() const {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + "/host/deskport-display.exe";
#elif defined(Q_OS_LINUX)
    return QCoreApplication::applicationDirPath() + "/../libexec/deskport-display";
#else
    return QCoreApplication::applicationDirPath() + "/../Helpers/deskport-display";
#endif
}

QString HostManager::serverPath() const {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + "/host/deskport-host.exe";
#elif defined(Q_OS_LINUX)
    return QCoreApplication::applicationDirPath() + "/../libexec/deskport-host";
#else
    return QCoreApplication::applicationDirPath() + "/../Helpers/Sunshine.app/Contents/MacOS/Sunshine";
#endif
}

bool HostManager::available() const {
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    return QFile::exists(helperPath()) && QFile::exists(serverPath());
#elif defined(Q_OS_LINUX)
    return QFile::exists(serverPath());
#else
    return false;
#endif
}

bool HostManager::running() const {
    return m_Starting || m_Stopping || m_Credentials.state() != QProcess::NotRunning ||
        m_Server.state() != QProcess::NotRunning || m_Display.state() != QProcess::NotRunning;
}

bool HostManager::canPair() const { return !m_Starting && !m_Stopping && m_Server.state() == QProcess::Running; }

void HostManager::setStatus(const QString &value) {
#ifdef Q_OS_WIN
    qInfo() << "Windows host status:" << value;
#endif
    m_Status = value; emit changed();
}

void HostManager::start(int width, int height) {
    if (running() || m_ShuttingDown) return;
    if (m_TrustBusy) {
        QTimer::singleShot(50, this, [this, width, height] { start(width, height); });
        return;
    }
    if (!available()) {
        setStatus(tr("The bundled DeskPort host is missing. Repair the installation to enable sharing."));
        return;
    }
#ifdef Q_OS_WIN
    if (!m_WindowsHostJob) { setStatus(tr("Cannot create private Windows host process ownership")); return; }
#endif
    if (width < 640 || width > 3840 || height < 360 || height > 2160 || width % 2 || height % 2) {
        setStatus(tr("Unsupported display size")); return;
    }
    m_DesiredSharing = true;
    m_RequestedWidth = width; m_RequestedHeight = height;
    m_RecoveryTimer.stop();
    if (!QDir().mkpath(m_Directory + "/credentials")) {
        setStatus(tr("Cannot create host state directory")); return;
    }
    m_HostLock.reset(new QLockFile(m_Directory + "/instance.lock"));
    // Hosting is long-lived. Age alone must never let another instance take over.
    m_HostLock->setStaleLockTime(0);
    if (!m_HostLock->tryLock(0)) {
        m_HostLock.reset();
        setStatus(tr("Another DeskPort instance is already using this host state. Open that instance to manage sharing.")); return;
    }
    const bool liveIsolated = m_Isolated && QCoreApplication::arguments().contains("--host-session-test");
    const int testBase = liveIsolated ? qEnvironmentVariableIntValue("DESKPORT_TEST_BASE_PORT") : 0;
    if (testBase) {
        if (testBase < DeskPortNetwork::DefaultBasePort ||
            testBase >= DeskPortNetwork::DefaultBasePort + DeskPortNetwork::PortStep * DeskPortNetwork::PortChoices ||
            (testBase - DeskPortNetwork::DefaultBasePort) % DeskPortNetwork::PortStep) {
            beginStop(tr("Invalid isolated test port group")); return;
        }
        m_BasePort = testBase;
    } else if (liveIsolated && m_BasePort == DeskPortNetwork::DefaultBasePort)
        m_BasePort += DeskPortNetwork::PortStep * (1 + (qHash(m_Directory) % (DeskPortNetwork::PortChoices - 1)));
    const int selectedPort = m_Ports.reserve(m_BasePort,
        m_Isolated && !liveIsolated ? QHostAddress::LocalHost : QHostAddress::AnyIPv4);
    if (!selectedPort) {
        beginStop(tr("No free DeskPort port group is available. Existing services were left unchanged.")); return;
    }
    m_BasePort = selectedPort;
    QFile::setPermissions(m_Directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QFile credentials(m_Directory + "/control-secret");
    if (credentials.open(QIODevice::ReadOnly)) m_Password = QString::fromUtf8(credentials.readAll()).trimmed();
    credentials.close();
    if (m_Password.isEmpty()) {
        m_Password = QUuid::createUuid().toString(QUuid::WithoutBraces) + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QSaveFile save(credentials.fileName());
        if (!save.open(QIODevice::WriteOnly)) { beginStop(tr("Cannot save host credentials")); return; }
        save.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        save.write(m_Password.toUtf8());
        if (!save.commit()) { beginStop(tr("Cannot save host credentials")); return; }
    }
    if (!m_Isolated) {
        QSettings settings;
        settings.setValue("host/width", width); settings.setValue("host/height", height);
        settings.setValue("host/shareOnLaunch", true);
        settings.setValue("host/sharingDisabled", false);
    }
    m_Buffer.clear(); m_Starting = true; m_ServerRequested = false;
    const auto generation = ++m_Generation;
    // stderr is consumed by the shared diagnostics sink; stdout is the control protocol.
#ifdef Q_OS_LINUX
    m_LinuxOutputName.clear(); m_LinuxX11Lease.clear(); m_LinuxPipewireNode = 0; m_LinuxGnome = false; m_LinuxGnomePolicies = false; m_LinuxHyprland = false;
    m_LinuxX11 = !qEnvironmentVariableIsEmpty("DESKPORT_X11_OUTPUT") ||
        (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qgetenv("XDG_SESSION_TYPE").toLower() != "wayland" &&
         !qEnvironmentVariableIsEmpty("DISPLAY"));
    QFile::remove(m_Directory + "/virtual-display.json");
    const auto desktops = qgetenv("XDG_CURRENT_DESKTOP").split(':');
    const bool hyprland = qgetenv("XDG_CURRENT_DESKTOP").toLower().split(':').contains("hyprland") ||
        !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE");
    const bool x11Virtual = !qEnvironmentVariableIsEmpty("DESKPORT_X11_OUTPUT");
    if (!x11Virtual && (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || (!desktops.contains("KDE") && !desktops.contains("GNOME") && !hyprland))) {
        setStatus(tr("Starting desktop sharing…"));
        startServer(0);
    } else
#endif
    {
#ifdef Q_OS_MACOS
        if (m_PhysicalFallback) {
            m_DisplayWidth = m_DisplayHeight = 0; m_DisplayScale = 1; m_DisplayModes = {};
            setStatus(tr("Sharing this Mac's own screen…"));
            startServer(int(CGMainDisplayID()));
        } else
#endif
        {
            auto displayEnvironment = QProcessEnvironment::systemEnvironment();
            displayEnvironment.insert("DESKPORT_DISPLAY_ON_DEMAND", "1");
            if (m_Isolated) {
                displayEnvironment.insert("DESKPORT_DISPLAY_ISOLATED", "1");
                displayEnvironment.insert("DESKPORT_DISPLAY_STATE_DIR", m_Directory);
                const auto digest = QCryptographicHash::hash(m_Directory.toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
                displayEnvironment.insert("DESKPORT_DISPLAY_SERIAL", QString::number(digest.toUInt(nullptr, 16) | 0x80000000u));
            } else {
                displayEnvironment.remove("DESKPORT_DISPLAY_ISOLATED");
                displayEnvironment.remove("DESKPORT_DISPLAY_STATE_DIR");
                displayEnvironment.remove("DESKPORT_DISPLAY_SERIAL");
                displayEnvironment.remove("DESKPORT_DISPLAY_REAL_TOPOLOGY"); // isolated acceptance only
            }
#ifdef Q_OS_WIN
            displayEnvironment.insert("DESKPORT_DISPLAY_STATE_DIR", m_Directory);
#endif
            m_Display.setProcessEnvironment(displayEnvironment);
            m_Display.start(helperPath(), {QString::number(width), QString::number(height)});
#ifdef Q_OS_WIN
            setStatus(tr("Preparing Windows display sharing…"));
#else
            setStatus(tr("Preparing on-demand desktop sharing…"));
#endif
        }
    }
    // Leave time for the installed Windows broker and owned device preparation.
#ifdef Q_OS_WIN
    constexpr int displayStartupTimeout = 60000;
#else
    constexpr int displayStartupTimeout = 15000;
#endif
    QTimer::singleShot(displayStartupTimeout, this, [this, generation] {
        if (m_Starting && m_Generation == generation) {
#ifdef Q_OS_WIN
            // A broker/device timeout is not a transient media error. Stop
            // here instead of repeatedly requesting privileged display work.
            m_DesiredSharing = false;
            m_RecoveryTimer.stop();
            if (!m_Isolated) QSettings().setValue("host/shareOnLaunch", false);
#endif
            beginStop(tr("Host startup timed out; see logs"));
        }
    });
}

void HostManager::startServer(int displayId) {
    m_ServerRequested = true;
    QSaveFile config(m_Directory + "/sunshine.conf");
    if (!config.open(QIODevice::WriteOnly)) { beginStop(tr("Cannot write host configuration")); return; }
    config.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    config.write(QString("file_apps = %1/apps.json\nfile_state = %1/state.json\npkey = %1/credentials/key.pem\ncert = %1/credentials/cert.pem\ncredentials_file = %1/control.json\nlog_path = %2\n").arg(m_Directory, QProcess::nullDevice()).toUtf8());
    config.write("stream_audio = enabled\n");
    config.write("native_pen_touch = enabled\n");
    QString deviceName = this->deviceName().left(64);
    deviceName.replace('\n', ' '); deviceName.replace('\r', ' ');
    if (deviceName.trimmed().isEmpty()) deviceName = "DeskPort";
    // Debug detail only when the operator explicitly asked for a raw host log.
    const int logLevel = qEnvironmentVariableIsEmpty("DESKPORT_HOST_LOG") ? 2 : 1;
    config.write(QString("sunshine_name = %2\nport = %1\naddress_family = ipv4\nupnp = disabled\nsystem_tray = disabled\nmin_log_level = %3\norigin_web_ui_allowed = pc\n").arg(m_BasePort).arg(deviceName).arg(logLevel).toUtf8());
#ifdef Q_OS_MACOS
    config.write(QString("output_name = %1\n").arg(displayId).toUtf8());
    auto hostEnvironment = QProcessEnvironment::systemEnvironment();
    hostEnvironment.insert("DESKPORT_CAPTURE_DISPLAY", QString::number(displayId));
    if (!displayId) {
        QFile::remove(m_Directory + "/capture-display");
        hostEnvironment.insert("DESKPORT_CAPTURE_DISPLAY_FILE", m_Directory + "/capture-display");
    } else hostEnvironment.remove("DESKPORT_CAPTURE_DISPLAY_FILE");
    hostEnvironment.insert("DESKPORT_SMART_STREAMING", "1");
    hostEnvironment.insert("DESKPORT_HOST_OS", QSysInfo::prettyProductName());
    m_Server.setProcessEnvironment(hostEnvironment);
    m_Credentials.setProcessEnvironment(hostEnvironment);
#else
    Q_UNUSED(displayId);
    auto hostEnvironment = QProcessEnvironment::systemEnvironment();
    hostEnvironment.insert("DESKPORT_HOST_OS", QSysInfo::prettyProductName());
#ifdef Q_OS_WIN
    hostEnvironment.insert("DESKPORT_HOST_STATE_DIR", m_Directory);
    hostEnvironment.insert("DESKPORT_SMART_STREAMING", "1");
    config.write("dd_configuration_option = disabled\n");
    // The helper owns mode restoration; Sunshine must not race it.
    QFile displayState(m_Directory + "/windows-display.json");
    if (displayState.open(QIODevice::ReadOnly)) {
        const auto output = QJsonDocument::fromJson(displayState.readAll()).object()["output"].toString();
        if (!output.isEmpty() && !output.contains('\n') && !output.contains('\r'))
            config.write(QString("output_name = %1\n").arg(output).toUtf8());
    }
#endif
#ifdef Q_OS_LINUX
    if (!m_LinuxOutputName.isEmpty()) {
        hostEnvironment.insert("DESKPORT_VIRTUAL_DISPLAY", m_Directory + "/virtual-display.json");
        hostEnvironment.insert("DESKPORT_ON_DEMAND_DISPLAY", "1");
    }
    else hostEnvironment.remove("DESKPORT_VIRTUAL_DISPLAY");
#endif
    m_Server.setProcessEnvironment(hostEnvironment);
    m_Credentials.setProcessEnvironment(hostEnvironment);
#endif
#ifdef Q_OS_LINUX
    config.write(QString("output_name = %1\n").arg(m_LinuxOutputName).toUtf8());
    Diagnostics::instance().record("host", "DeskPort runtime kind=capture backend=" +
        QString(m_LinuxX11 ? "x11" : m_LinuxHyprland ? "wlr" : !m_LinuxOutputName.isEmpty() && !m_LinuxGnome ? "kwin" : "portal"));
    config.write(m_LinuxX11 ? "capture = x11\n" : m_LinuxHyprland ? "capture = wlr\n" : !m_LinuxOutputName.isEmpty() && !m_LinuxGnome ? "capture = kwin\n" : "capture = portal\n");
#endif
    if (!config.commit()) { beginStop(tr("Cannot save host configuration")); return; }
#ifdef Q_OS_WIN
    // Upstream resolves immutable assets relative to cwd, while every mutable
    // state/config path above remains absolute and private to DeskPort.
    m_Credentials.setWorkingDirectory(QFileInfo(serverPath()).absolutePath());
#else
    m_Credentials.setWorkingDirectory(m_Directory);
#endif
    m_Credentials.setStandardOutputFile(QProcess::nullDevice());
    m_Credentials.setStandardErrorFile(QProcess::nullDevice());
    m_Credentials.start(serverPath(), {m_Directory + "/sunshine.conf", "--creds", "deskport", m_Password});
    const auto generation = m_Generation;
    QTimer::singleShot(5000, this, [this, generation] {
        if (generation == m_Generation && m_Credentials.state() != QProcess::NotRunning)
            beginStop(tr("Host authentication timed out; see logs"));
    });
}

void HostManager::stop() {
    m_DesiredSharing = false; m_RecoveryTimer.stop(); m_RecoveryAttempt = 0;
    m_DisplayFailures = 0; m_PhysicalFallback = false;
    if (!m_Isolated) {
        QSettings().setValue("host/shareOnLaunch", false);
        QSettings().setValue("host/sharingDisabled", true);
    }
    beginStop(available() ? tr("Sharing is off") : tr("The bundled DeskPort host is missing. Repair the installation to enable sharing."));
}

void HostManager::beginStop(const QString &status) {
    unparkDisplay(false);
    setLinuxIdleInhibit(false);
    if(m_CaretMonitor) m_CaretMonitor->stop();
    m_DisplayAutoMaximize = false;
    if (m_WindowMaximizer) m_WindowMaximizer->stop(!m_ShuttingDown);
#ifdef Q_OS_MACOS
    m_MacCaptureDisplayId = 0;
#endif
#ifdef Q_OS_WIN
    m_WindowsCaptureOutput.clear();
#endif
#ifdef Q_OS_LINUX
    m_LinuxGnomeOutputSpec.clear();
    if (m_LinuxTouchMapper) m_LinuxTouchMapper->clear();
#endif
    m_DisplaySequence = 0; m_QueuedDisplayRequest = {}; ++m_DisplayGeneration;
    if (m_Stopping) return;
    m_Stopping = true;
    m_DisplayClosing = false;
    const auto generation = ++m_Generation;
    m_Starting = false;
    m_StopStatus = status;
    emit sessionHostStopping(m_DesiredSharing && !m_ShuttingDown);
    setStatus(tr("Stopping sharing…"));
    for (auto process : {&m_Credentials, &m_Server}) {
        if (process->state() != QProcess::NotRunning) process->terminate();
    }
    finishStop();
    QTimer::singleShot(2500, this, [this, generation] {
        if (!m_Stopping || generation != m_Generation) return;
        for (auto process : {&m_Credentials, &m_Server}) {
            if (process->state() != QProcess::NotRunning) process->kill();
        }
        finishStop();
    });
}

void HostManager::finishStop() {
    if (!m_Stopping) return;
    if (m_Credentials.state() != QProcess::NotRunning || m_Server.state() != QProcess::NotRunning) return;
    // Release the display only after the host has stopped using it.
    if (m_Display.state() != QProcess::NotRunning) {
        if (!m_DisplayClosing) {
            m_DisplayClosing = true;
            m_Display.closeWriteChannel();
            // Give layout recovery its full grace period after Sunshine exits,
            // including both pre-removal preparation and final verification.
            const auto generation = m_Generation;
            QTimer::singleShot(DisplayShutdownGraceMs, this, [this, generation] {
                if (!m_Stopping || generation != m_Generation) return;
                if (m_Display.state() != QProcess::NotRunning) m_Display.kill();
                finishStop();
            });
        }
        return;
    }
    // QProcess may emit errorOccurred and finished together. Keep cleanup active
    // through both signals so a terminated sibling cannot replace the root error.
    const auto generation = m_Generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!m_Stopping || generation != m_Generation) return;
        if (m_Credentials.state() != QProcess::NotRunning ||
            m_Server.state() != QProcess::NotRunning || m_Display.state() != QProcess::NotRunning) return;
#ifdef Q_OS_LINUX
        QFile::remove(m_Directory + "/virtual-display.json");
#endif
        m_Ports.release();
        m_HostLock.reset();
        m_Stopping = false;
        setStatus(m_StopStatus);
        scheduleRecovery();
    });
}
