// SPDX-License-Identifier: GPL-3.0-or-later
#include "seamlesshost.h"
#include "streamchannel.h"

#include <QBackingStore>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDeadlineTimer>
#include <QExposeEvent>
#include <QFileDevice>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QProcessEnvironment>
#include <QRegion>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QTemporaryFile>
#include <QTimer>
#include <QWindow>

#include <QtWaylandCompositor/QWaylandBufferRef>
#include <QtWaylandCompositor/QWaylandOutput>
#include <QtWaylandCompositor/QWaylandOutputMode>
#include <QtWaylandCompositor/QWaylandSeat>
#include <QtWaylandCompositor/QWaylandSurface>
#include <QtWaylandCompositor/QWaylandSurfaceGrabber>
#include <QtWaylandCompositor/QWaylandView>
#include <QtWaylandCompositor/QWaylandXdgDecorationManagerV1>
#include <QtWaylandCompositor/QWaylandXdgShell>

#include <vector>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <csignal>
#include <cstdio>
#include <limits>
#include <utility>

#include <sys/types.h>
#include <unistd.h>
#include "seamlesshost-internal.h"

using namespace SeamlessDetail;

namespace {
QProcessEnvironment sanitizedEnvironment()
{
    const QProcessEnvironment source = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment result;
    static const char* const allowed[] = {
        "DBUS_SESSION_BUS_ADDRESS", "FONTCONFIG_FILE", "FONTCONFIG_PATH", "HOME",
        "LANG", "LC_ALL", "LC_CTYPE", "LD_LIBRARY_PATH", "LOGNAME",
        "NIX_LD_LIBRARY_PATH", "PATH", "QML2_IMPORT_PATH", "QML_IMPORT_PATH",
        "QT_PLUGIN_PATH", "SHELL", "TERM", "USER", "XDG_CACHE_HOME",
        "XDG_CONFIG_DIRS", "XDG_CONFIG_HOME", "XDG_DATA_DIRS", "XDG_DATA_HOME",
        "XDG_RUNTIME_DIR", "XKB_CONFIG_ROOT",
    };
    for (const char* name : allowed) {
        const QString key = QString::fromLatin1(name);
        if (source.contains(key))
            result.insert(key, source.value(key));
    }
    return result;
}
} // namespace

JsonEmitter::JsonEmitter()
{
    const bool stdoutOpened = m_Stdout.open(stdout,
        QIODevice::WriteOnly | QIODevice::Unbuffered, QFileDevice::DontCloseHandle);
    const bool stderrOpened = m_Stderr.open(stderr,
        QIODevice::WriteOnly | QIODevice::Unbuffered, QFileDevice::DontCloseHandle);
    Q_UNUSED(stdoutOpened);
    Q_UNUSED(stderrOpened);
}

bool JsonEmitter::isOpen() const
{
    return m_Stdout.isOpen();
}

bool JsonEmitter::writeEvent(QJsonObject event)
{
    event.insert(QStringLiteral("version"), 1);
    if (m_Stream) {
        m_Stream->sendJson(SeamlessStream::ServerEvent, 0, event);
        return m_Stream->isOpen();
    }
    if (!m_Stdout.isOpen())
        return false;
    QByteArray line = QJsonDocument(event).toJson(QJsonDocument::Compact);
    if (line.size() + 1 > MaxJsonLine) {
        line = QJsonDocument(QJsonObject{
            {QStringLiteral("version"), 1},
            {QStringLiteral("type"), QStringLiteral("error")},
            {QStringLiteral("code"), QStringLiteral("event-too-large")},
            {QStringLiteral("message"), QStringLiteral("A sidecar event exceeded the 32 KiB limit")},
        }).toJson(QJsonDocument::Compact);
    }
    line.append('\n');
    return m_Stdout.write(line) == line.size() && m_Stdout.flush();
}

void JsonEmitter::writeStderr(const QByteArray& bytes)
{
    if (m_Stderr.isOpen()) {
        m_Stderr.write(bytes);
        m_Stderr.flush();
    }
}


SidecarHost::SidecarHost(const SidecarOptions& options, JsonEmitter& emitter, QObject* parent)
    : QObject(parent), m_Options(options), m_Emitter(emitter),
      m_Compositor(std::make_unique<SeamlessCompositor>(options, emitter)),
      m_CleanupTimer(std::make_unique<QTimer>())
{
    for (const QString& entry : m_Options.apps) {
        const qsizetype separator = entry.indexOf(QLatin1Char('='));
        m_AppCatalog.emplace(entry.left(separator), QStringList{entry.mid(separator + 1)});
    }
    m_Compositor->windowCreated = [this](quint64 id) {
        if (windowCreated)
            windowCreated(id);
    };
    m_Compositor->frameCaptured = [this](const CapturedFrame& frame) {
        if (frameCaptured)
            frameCaptured(frame);
    };
    m_Compositor->windowDestroyed = [this](quint64 id) {
        if (windowDestroyed)
            windowDestroyed(id);
    };

    m_CleanupTimer->setSingleShot(true);
    m_CleanupTimer->setInterval(ChildCleanupTimeoutMs);
    connect(m_CleanupTimer.get(), &QTimer::timeout, this, [this] {
        if (ownedChildrenRunning()) {
            m_ExitCode = 1;
            m_Emitter.writeEvent(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("error")},
                {QStringLiteral("code"), QStringLiteral("child-group-cleanup-timeout")},
                {QStringLiteral("message"), QStringLiteral("The owned application supervisor did not finish within its cleanup budget")},
            });
        }
        exitWhenChildStops();
    });
    connect(&m_Child, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
                m_Emitter.writeEvent(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("child-exit")},
                    {QStringLiteral("exitCode"), code},
                    {QStringLiteral("exitStatus"), status == QProcess::NormalExit
                                                          ? QStringLiteral("normal")
                                                          : QStringLiteral("crashed")},
                });
                if (m_ShuttingDown && (code == 124 || code == 125 || status == QProcess::CrashExit))
                    m_ExitCode = 1;
                if (childFinished)
                    childFinished(code, status);
                if (!ownedChildrenRunning()) {
                    m_CleanupTimer->stop();
                }
                if (m_ShuttingDown)
                    settleChildGroup();
                else if (!m_Options.selfTest && !launcherMode())
                    beginShutdown(QStringLiteral("child-exited"),
                                  status == QProcess::NormalExit ? code : 1);
            });
    connect(&m_Child, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("error")},
            {QStringLiteral("code"), QStringLiteral("child-start-failed")},
            {QStringLiteral("message"), boundedText(m_Child.errorString())},
        });
        if (childFinished)
            childFinished(-1, QProcess::CrashExit);
        beginShutdown(QStringLiteral("child-start-failed"), 1);
    });
}

SidecarHost::~SidecarHost()
{
    // QProcess destructors may emit finished(); keep that away from members
    // that are already being destroyed.
    for (const std::unique_ptr<QProcess>& app : m_Apps)
        app->disconnect(this);
    m_Child.disconnect(this);
    requestOwnedShutdown();
    // Concurrent supervisors all begin cleanup before we wait. Each owns a
    // bounded 3 s grace + 1 s adoption/reap budget. Do not kill its anchor early.
    QDeadlineTimer deadline(ChildCleanupTimeoutMs);
    const auto wait = [&deadline](QProcess* process) {
        if (process->state() != QProcess::NotRunning)
            process->waitForFinished(static_cast<int>(deadline.remainingTime()));
    };
    wait(&m_Child);
    for (const auto& app : m_Apps)
        wait(app.get());
}

bool SidecarHost::start(QString* error)
{
    if (!m_Compositor->start(error))
        return false;
    if (!m_Options.childArgv.isEmpty() && !launchChild(m_Options.childArgv, error))
        return false;
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("ready")},
        {QStringLiteral("socket"), m_Compositor->socketNameString()},
        {QStringLiteral("width"), m_Options.width},
        {QStringLiteral("height"), m_Options.height},
        {QStringLiteral("capture"), QStringLiteral("wl_shm-only")},
        {QStringLiteral("networkStreaming"), false},
        {QStringLiteral("stream"), m_Options.stream ? QStringLiteral("stdio-debug")
                                                     : QStringLiteral("none")},
    });
    return true;
}

bool SidecarHost::launchChild(const QStringList& argv, QString* error)
{
    if (m_Child.state() != QProcess::NotRunning) {
        *error = QStringLiteral("The sidecar already owns a child process");
        return false;
    }
    if (!configureOwnedProcess(&m_Child, argv, error))
        return false;
    m_Child.start();
    if (!m_Child.waitForStarted(5000)) {
        *error = m_Child.errorString();
        return false;
    }
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("child-start")},
        {QStringLiteral("pid"), static_cast<qint64>(m_Child.processId())},
        {QStringLiteral("program"), boundedText(argv.first())},
    });
    return true;
}

bool SidecarHost::configureOwnedProcess(QProcess* process, const QStringList& argv,
                                        QString* error)
{
    if (!validateLaunchArguments(argv, error))
        return false;

    process->setProgram(QCoreApplication::applicationFilePath());
    process->setArguments(QStringList{QStringLiteral("--owned-supervisor")} + argv);
    process->setProcessEnvironment(childEnvironment());
    process->setStandardOutputFile(QStringLiteral("/dev/stderr"), QIODevice::Append);
    process->setStandardErrorFile(QStringLiteral("/dev/stderr"), QIODevice::Append);
    process->setProperty("ownedStopRequested", false);
    // QProcess stdin is the ownership handle. EOF covers parent death too.
    return true;
}

bool SidecarHost::launchApp(const QString& id, QString* error)
{
    const auto entry = m_AppCatalog.find(id);
    if (!m_Options.stream || entry == m_AppCatalog.end()) {
        *error = QStringLiteral("unknown-app");
        return false;
    }
    if (m_ShuttingDown) {
        *error = QStringLiteral("shutting-down");
        return false;
    }
    if (m_Apps.size() >= MaxLauncherApps) {
        *error = QStringLiteral("app-limit");
        return false;
    }
    auto process = std::make_unique<QProcess>();
    if (!configureOwnedProcess(process.get(), entry->second, error))
        return false;
    QProcess* started = process.get();
    connect(started, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, started, id](int code, QProcess::ExitStatus status) {
                m_Emitter.writeEvent(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("app-exit")},
                    {QStringLiteral("app"), id},
                    {QStringLiteral("exitCode"), code},
                    {QStringLiteral("exitStatus"), status == QProcess::NormalExit
                                                          ? QStringLiteral("normal")
                                                          : QStringLiteral("crashed")},
                });
                if (m_ShuttingDown && (code == 124 || code == 125 || status == QProcess::CrashExit))
                    m_ExitCode = 1;
                for (auto it = m_Apps.begin(); it != m_Apps.end(); ++it) {
                    if (it->get() == started) {
                        it->release()->deleteLater();
                        m_Apps.erase(it);
                        break;
                    }
                }
                if (m_ShuttingDown)
                    settleChildGroup();
            });
    started->start();
    if (!started->waitForStarted(5000)) {
        *error = QStringLiteral("start-failed");
        return false;
    }
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("app-start")},
        {QStringLiteral("app"), id},
        {QStringLiteral("pid"), static_cast<qint64>(started->processId())},
    });
    m_Apps.push_back(std::move(process));
    return true;
}

void SidecarHost::handleSessionInput(const QJsonObject& input)
{
    if (input.value(QStringLiteral("type")).toString() != QStringLiteral("launch"))
        return;
    const QString id = input.value(QStringLiteral("app")).toString().left(64);
    QString error;
    if (!launchApp(id, &error)) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("launch-rejected")},
            {QStringLiteral("app"), boundedText(id, 64)},
            {QStringLiteral("reason"), boundedText(error, 256)},
        });
    }
}

void SidecarHost::beginShutdown(const QString& reason, int exitCode)
{
    if (m_ShuttingDown)
        return;
    m_ShuttingDown = true;
    m_ExitCode = exitCode;
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("stopping")},
        {QStringLiteral("reason"), boundedText(reason)},
    });
    m_Compositor->requestClientClose();
    if (m_Child.state() != QProcess::NotRunning || ownedChildrenRunning()) {
        requestOwnedShutdown();
        m_CleanupTimer->setInterval(ChildCleanupTimeoutMs);
        m_CleanupTimer->start();
        return;
    }
    exitWhenChildStops();
}

void SidecarHost::requestOwnedShutdown()
{
    // The supervisor enforces TERM/grace/KILL itself; repeated requests cannot
    // skip its ownership checks. Never signal a remembered process/group ID.
    const auto stop = [](QProcess* process) {
        if (process->state() != QProcess::NotRunning &&
            !process->property("ownedStopRequested").toBool()) {
            process->setProperty("ownedStopRequested", true);
            process->write("T", 1);
            process->closeWriteChannel();
        }
    };
    stop(&m_Child);
    for (const auto& app : m_Apps)
        stop(app.get());
}

bool SidecarHost::ownedChildrenRunning() const
{
    if (m_Child.state() != QProcess::NotRunning)
        return true;
    for (const auto& app : m_Apps) {
        if (app->state() != QProcess::NotRunning)
            return true;
    }
    return false;
}

void SidecarHost::settleChildGroup()
{
    if (!ownedChildrenRunning()) {
        m_CleanupTimer->stop();
        exitWhenChildStops();
        return;
    }
    if (!m_CleanupTimer->isActive()) {
        requestOwnedShutdown();
        m_CleanupTimer->setInterval(ChildCleanupTimeoutMs);
        m_CleanupTimer->start();
    }
}

void SidecarHost::exitWhenChildStops()
{
    QTimer::singleShot(0, QCoreApplication::instance(), [this] {
        if (m_Stream)
            m_Stream->drain(1000);
        QCoreApplication::exit(m_ExitCode);
    });
}

QProcessEnvironment SidecarHost::childEnvironment() const
{
    QProcessEnvironment environment = sanitizedEnvironment();
    environment.insert(QStringLiteral("WAYLAND_DISPLAY"), m_Compositor->socketNameString());
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
    environment.insert(QStringLiteral("QT_WAYLAND_DISABLE_WINDOWDECORATION"), QStringLiteral("1"));
    environment.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("wayland"));
    environment.insert(QStringLiteral("SDL_VIDEODRIVER"), QStringLiteral("wayland"));
    environment.insert(QStringLiteral("MOZ_ENABLE_WAYLAND"), QStringLiteral("1"));
    environment.insert(QStringLiteral("XDG_SESSION_TYPE"), QStringLiteral("wayland"));
    return environment;
}

