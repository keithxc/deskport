// SPDX-License-Identifier: GPL-3.0-or-later
// Sidecar CLI option/argument validation and known-pixel Wayland self-test client.
// Moved unchanged from seamlesshost.cpp.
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
bool validateDirectory(const QString& path, bool privateRuntime, QString* error)
{
    const QFileInfo info(path);
    const QString absolute = QDir::cleanPath(info.absoluteFilePath());
    if (!info.isAbsolute() || absolute != path) {
        *error = QStringLiteral("Directory must be an absolute, normalized path: %1").arg(path);
        return false;
    }
    if (!info.exists() || !info.isDir() || info.isSymLink()) {
        *error = QStringLiteral("Directory does not exist or is not a real directory: %1").arg(path);
        return false;
    }
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || canonical != absolute) {
        *error = QStringLiteral("Directory or one of its ancestors resolves through a symlink: %1")
                     .arg(path);
        return false;
    }
    if (info.ownerId() != static_cast<uint>(::geteuid())) {
        *error = QStringLiteral("Directory is not owned by the current user: %1").arg(path);
        return false;
    }
    const QFileDevice::Permissions permissions = info.permissions();
    if (!(permissions & QFileDevice::WriteOwner) || !(permissions & QFileDevice::ExeOwner)) {
        *error = QStringLiteral("Directory is not writable and searchable by its owner: %1")
                     .arg(path);
        return false;
    }
    const QFileDevice::Permissions groupOrOtherWrite =
        QFileDevice::WriteGroup | QFileDevice::WriteOther;
    if (permissions & groupOrOtherWrite) {
        *error = QStringLiteral("Directory is writable by another user: %1").arg(path);
        return false;
    }
    if (privateRuntime) {
        const QFileDevice::Permissions anyGroupOrOther =
            QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
            QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        if (permissions & anyGroupOrOther) {
            *error = QStringLiteral("XDG_RUNTIME_DIR must have mode 0700: %1").arg(path);
            return false;
        }
    }
    return true;
}

void paintKnownPattern(QPainter* painter, const QSize& size)
{
    const int halfWidth = size.width() / 2;
    const int halfHeight = size.height() / 2;
    painter->setCompositionMode(QPainter::CompositionMode_Source);
    painter->fillRect(QRect(QPoint(0, 0), size), QColor(17, 34, 51, 255));
    painter->fillRect(QRect(0, 0, halfWidth, halfHeight), QColor(222, 48, 64, 255));
    painter->fillRect(QRect(halfWidth, 0, size.width() - halfWidth, halfHeight),
                      QColor(30, 190, 105, 255));
    painter->fillRect(QRect(0, halfHeight, halfWidth, size.height() - halfHeight),
                      QColor(42, 91, 220, 255));
    painter->fillRect(QRect(halfWidth, halfHeight, size.width() - halfWidth,
                            size.height() - halfHeight),
                      QColor(245, 201, 48, 255));
    const QRect marker(qMax(0, size.width() / 3), qMax(0, size.height() / 3),
                       qMax(1, size.width() / 7), qMax(1, size.height() / 7));
    painter->fillRect(marker, QColor(151, 71, 255, 255));
}

class KnownPixelWindow final : public QWindow {
public:
    explicit KnownPixelWindow(const QSize& size)
        : m_BackingStore(this)
    {
        setFlags(Qt::FramelessWindowHint);
        setTitle(QStringLiteral("DeskPort Seamless known-pixel test"));
        resize(size);
    }

    void render()
    {
        if (!isExposed() || size().isEmpty())
            return;
        m_BackingStore.resize(size());
        const QRegion region(QRect(QPoint(0, 0), size()));
        m_BackingStore.beginPaint(region);
        QPainter painter(m_BackingStore.paintDevice());
        paintKnownPattern(&painter, size());
        painter.end();
        m_BackingStore.endPaint();
        m_BackingStore.flush(region, this);
        m_Painted = true;
    }

    bool painted() const { return m_Painted; }

protected:
    void exposeEvent(QExposeEvent*) override { render(); }
    void resizeEvent(QResizeEvent*) override { render(); }

private:
    QBackingStore m_BackingStore;
    bool m_Painted = false;
};

} // namespace

bool validateSidecarOptions(SidecarOptions* options, QString* error)
{
    if (options->width < MinimumDimension || options->height < MinimumDimension ||
        options->width > MaximumWidth || options->height > MaximumHeight ||
        static_cast<qint64>(options->width) * options->height > MaximumPixels) {
        *error = QStringLiteral("Width must be 64..7680 and height 64..4320 with at most 33554432 pixels");
        return false;
    }
    if (options->scale < 1 || options->scale > 4) {
        *error = QStringLiteral("Scale must be 1..4");
        return false;
    }
    if (options->stream && options->selfTest) {
        *error = QStringLiteral("--stream cannot be combined with --self-test");
        return false;
    }
    options->maxWindows = options->stream ? 16 : 1;
    if (options->testClient)
        return options->childArgv.isEmpty();

    const QString runtimeDir = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR"));
    if (runtimeDir.isEmpty()) {
        *error = QStringLiteral("XDG_RUNTIME_DIR is required");
        return false;
    }
    if (!validateDirectory(runtimeDir, true, error))
        return false;

    if (options->socketName.isEmpty()) {
        options->socketName = QStringLiteral("deskport-seamless-%1")
                                  .arg(QCoreApplication::applicationPid());
    }
    static const QRegularExpression socketSyntax(
        QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,63}$"));
    if (!socketSyntax.match(options->socketName).hasMatch()) {
        *error = QStringLiteral("Socket name must match [A-Za-z0-9][A-Za-z0-9_.-]{0,63}");
        return false;
    }
    const QByteArray socketPath = QDir(runtimeDir).filePath(options->socketName).toLocal8Bit();
    if (socketPath.size() >= 104) {
        *error = QStringLiteral("The Wayland socket path is too long");
        return false;
    }
    if (QFileInfo::exists(QString::fromLocal8Bit(socketPath))) {
        *error = QStringLiteral("The requested Wayland socket already exists");
        return false;
    }

    if (!options->captureDir.isEmpty() &&
        !validateDirectory(options->captureDir, false, error)) {
        return false;
    }
    if (options->selfTest && !options->childArgv.isEmpty()) {
        *error = QStringLiteral("--self-test cannot be combined with an application after --");
        return false;
    }
    if (!options->apps.isEmpty() && !options->stream) {
        *error = QStringLiteral("--app requires --stream");
        return false;
    }
    if (options->apps.size() > MaxLauncherCatalog) {
        *error = QStringLiteral("At most 32 --app entries are allowed");
        return false;
    }
    static const QRegularExpression appId(QStringLiteral("^[a-z0-9][a-z0-9._-]{0,31}$"));
    QStringList seenIds;
    for (const QString& entry : options->apps) {
        const qsizetype separator = entry.indexOf(QLatin1Char('='));
        const QString id = entry.left(separator);
        if (separator <= 0 || !appId.match(id).hasMatch() || seenIds.contains(id)) {
            *error = QStringLiteral("--app requires a unique ID=PROGRAM with ID matching [a-z0-9][a-z0-9._-]{0,31}");
            return false;
        }
        seenIds.append(id);
        if (!validateLaunchArguments(QStringList{entry.mid(separator + 1)}, error))
            return false;
    }
    return options->childArgv.isEmpty() || validateLaunchArguments(options->childArgv, error);
}

bool validateLaunchArguments(const QStringList& argv, QString* error)
{
    if (argv.isEmpty()) {
        *error = QStringLiteral("An application is required after --");
        return false;
    }
    if (argv.size() > 256) {
        *error = QStringLiteral("At most 256 application arguments are allowed");
        return false;
    }
    qsizetype total = 0;
    for (const QString& argument : argv) {
        if (argument.contains(QChar::Null) || argument.size() > 16384) {
            *error = QStringLiteral("An application argument is invalid or too long");
            return false;
        }
        total += argument.size();
        if (total > 131072) {
            *error = QStringLiteral("Application arguments exceed the 128 KiB limit");
            return false;
        }
    }
    const QString program = argv.first();
    if (program.isEmpty()) {
        *error = QStringLiteral("The application program is empty");
        return false;
    }
    if (program.contains(QLatin1Char('/'))) {
        const QFileInfo executable(program);
        if (!executable.isAbsolute() || !executable.isFile() || !executable.isExecutable()) {
            *error = QStringLiteral("An application path containing / must name an absolute executable");
            return false;
        }
    } else {
        static const QRegularExpression bareProgram(
            QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.+:-]{0,255}$"));
        if (!bareProgram.match(program).hasMatch()) {
            *error = QStringLiteral("The application program name contains unsafe characters");
            return false;
        }
    }
    return true;
}

QByteArray normalizedImageSha256(const QImage& image)
{
    const QImage normalized = image.format() == QImage::Format_RGBA8888_Premultiplied
        ? image
        : image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    const qsizetype rowBytes = static_cast<qsizetype>(normalized.width()) * 4;
    for (int row = 0; row < normalized.height(); ++row) {
        digest.addData(QByteArrayView(
            reinterpret_cast<const char*>(normalized.constScanLine(row)), rowBytes));
    }
    return digest.result().toHex();
}

QByteArray knownPatternSha256(const QSize& size)
{
    QImage image(size, QImage::Format_RGBA8888_Premultiplied);
    QPainter painter(&image);
    paintKnownPattern(&painter, size);
    painter.end();
    return normalizedImageSha256(image);
}

int runKnownPixelTestClient(const SidecarOptions& options)
{
    QGuiApplication::setApplicationName(QStringLiteral("deskport-seamless-test-client"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.deskport.SeamlessSelfTest"));
    auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    if (!app)
        return 2;
    app->setQuitOnLastWindowClosed(false);

    KnownPixelWindow window(QSize(options.width, options.height));
    window.show();
    QTimer::singleShot(100, &window, [&window] { window.render(); });
    QTimer::singleShot(1500, app, [&window, app] {
        const bool painted = window.painted();
        window.close();
        app->exit(painted ? 0 : 1);
    });
    return app->exec();
}
