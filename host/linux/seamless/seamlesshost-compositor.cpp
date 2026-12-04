// SPDX-License-Identifier: GPL-3.0-or-later
// SeamlessCompositor Wayland lifecycle, surface/popup registration and damage handling.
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

SeamlessCompositor::SeamlessCompositor(const SidecarOptions& options,
                                       JsonEmitter& emitter, QObject* parent)
    : QWaylandCompositor(parent), m_Options(options), m_Emitter(emitter),
      m_ParentWindow(std::make_unique<QWindow>())
{
    m_ParentWindow->setSurfaceType(QSurface::RasterSurface);
    m_ParentWindow->setFlags(Qt::FramelessWindowHint);
    m_ParentWindow->resize(m_Options.width, m_Options.height);
}

SeamlessCompositor::~SeamlessCompositor()
{
    if (m_XdgShell)
        QObject::disconnect(m_XdgShell, nullptr, this, nullptr);
    for (auto& [id, window] : m_Windows) {
        if (window->surface)
            QObject::disconnect(window->surface, nullptr, this, nullptr);
        if (window->toplevel)
            QObject::disconnect(window->toplevel, nullptr, this, nullptr);
        if (window->popup)
            QObject::disconnect(window->popup, nullptr, this, nullptr);
        if (window->xdgSurface)
            QObject::disconnect(window->xdgSurface, nullptr, this, nullptr);
        if (window->view)
            QObject::disconnect(window->view, nullptr, this, nullptr);
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("window-destroy")},
            {QStringLiteral("id"), static_cast<qint64>(id)},
            {QStringLiteral("reason"), QStringLiteral("compositor-shutdown")},
        });
        delete window->view;
    }
    m_Windows.clear();
    delete m_XdgShell;
    m_XdgShell = nullptr;
    delete m_Output;
    m_Output = nullptr;
    m_ParentWindow.reset();
}

bool SeamlessCompositor::start(QString* error)
{
    setSocketName(m_Options.socketName.toLocal8Bit());
    setUseHardwareIntegrationExtension(false);
    m_ParentWindow->create();

    m_Output = new QWaylandOutput(this, m_ParentWindow.get());
    m_Output->setSizeFollowsWindow(false);
    const QWaylandOutputMode outputMode(
        QSize(m_Options.width * m_Options.scale, m_Options.height * m_Options.scale), 60000);
    m_Output->addMode(outputMode, true);
    m_Output->setScaleFactor(m_Options.scale);

    QWaylandCompositor::create();
    if (!isCreated()) {
        *error = QStringLiteral("QtWaylandCompositor did not initialize");
        return false;
    }
    m_Output->setCurrentMode(outputMode);

    m_XdgShell = new QWaylandXdgShell(this);
    connect(m_XdgShell, &QWaylandXdgShell::toplevelCreated, this,
            [this](QWaylandXdgToplevel* toplevel, QWaylandXdgSurface* surface) {
                handleToplevel(toplevel, surface);
            });
    connect(m_XdgShell, &QWaylandXdgShell::popupCreated, this,
            [this](QWaylandXdgPopup* popup, QWaylandXdgSurface* surface) {
                handlePopup(popup, surface);
            });
    if (m_Options.stream) {
        // The local native window supplies the title bar and frame.
        auto* decorations = new QWaylandXdgDecorationManagerV1();
        decorations->setParent(this);
        decorations->setExtensionContainer(this);
        decorations->setPreferredMode(QWaylandXdgToplevel::ServerSideDecoration);
        decorations->initialize();
    }
    return true;
}

QString SeamlessCompositor::socketNameString() const
{
    return QString::fromLocal8Bit(socketName());
}

void SeamlessCompositor::requestClientClose()
{
    for (auto& [id, window] : m_Windows) {
        Q_UNUSED(id);
        if (window->toplevel)
            window->toplevel->sendClose();
    }
}

void SeamlessCompositor::grabSurface(QWaylandSurfaceGrabber* grabber,
                                     const QWaylandBufferRef& buffer)
{
    // M2 is intentionally wl_shm-only. In particular, do not let a current GL
    // context turn an EGL/dmabuf client into an accidental GPU dependency.
    if (!buffer.isSharedMemory()) {
        emit grabber->failed(QWaylandSurfaceGrabber::UnknownBufferType);
        return;
    }
    QWaylandCompositor::grabSurface(grabber, buffer);
}

SeamlessCompositor::ActiveWindow* SeamlessCompositor::findWindow(quint64 windowId) const
{
    const auto found = m_Windows.find(windowId);
    return found == m_Windows.end() ? nullptr : found->second.get();
}

SeamlessCompositor::ActiveWindow* SeamlessCompositor::registerWindow(QWaylandSurface* surface,
                                                                     QWaylandXdgSurface* xdgSurface)
{
    if (m_NextWindowId > static_cast<quint64>(std::numeric_limits<qint32>::max())) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("error")},
            {QStringLiteral("code"), QStringLiteral("window-id-exhausted")},
            {QStringLiteral("message"), QStringLiteral("The monotonic window ID space is exhausted")},
        });
        destroyClientForSurface(surface);
        return nullptr;
    }

    auto active = std::make_unique<ActiveWindow>();
    active->id = m_NextWindowId++;
    active->surface = surface;
    active->xdgSurface = xdgSurface;
    active->view = new QWaylandView(nullptr, this);
    active->view->setOutput(m_Output);
    active->view->setSurface(surface);
    active->view->setPrimary();
    const quint64 windowId = active->id;
    ActiveWindow* window = active.get();
    m_Windows.emplace(windowId, std::move(active));

    connect(surface, &QWaylandSurface::damaged, this,
            [this, windowId](const QRegion& damage) { handleDamage(windowId, damage); });
    connect(window->view, &QWaylandView::surfaceDestroyed, this,
            [this, windowId] { handleWindowDestroyed(windowId, QStringLiteral("surface-destroyed")); });
    if (m_Options.stream) {
        connect(surface, &QWaylandSurface::hasContentChanged, this, [this, windowId] {
            ActiveWindow* changed = findWindow(windowId);
            if (!changed || !changed->surface || changed->surface->hasContent() || !changed->mapped)
                return;
            changed->mapped = false;
            changed->lastSentSize = QSize();
            m_Emitter.writeEvent(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("window-unmap")},
                {QStringLiteral("id"), static_cast<qint64>(windowId)},
            });
        });
        // XDG configure sizes refer to the window geometry, which excludes
        // client-side shadows. The client sizes and crops its native window
        // to this rectangle; following the buffer size instead makes every
        // configure round trip grow the window by the shadow margins.
        const QPointer<QWaylandXdgSurface> geometrySource(xdgSurface);
        connect(xdgSurface, &QWaylandXdgSurface::windowGeometryChanged, this,
                [this, windowId, geometrySource] {
                    if (!geometrySource || !findWindow(windowId))
                        return;
                    const QRect geometry = geometrySource->windowGeometry();
                    if (geometry.width() <= 0 || geometry.height() <= 0 ||
                        geometry.width() > MaximumWidth || geometry.height() > MaximumHeight ||
                        qAbs(geometry.x()) > MaximumWidth || qAbs(geometry.y()) > MaximumHeight)
                        return;
                    m_Emitter.writeEvent(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("window-geometry")},
                        {QStringLiteral("id"), static_cast<qint64>(windowId)},
                        {QStringLiteral("x"), geometry.x()},
                        {QStringLiteral("y"), geometry.y()},
                        {QStringLiteral("width"), geometry.width()},
                        {QStringLiteral("height"), geometry.height()},
                    });
                });
    }
    return window;
}

void SeamlessCompositor::handleToplevel(QWaylandXdgToplevel* toplevel,
                                        QWaylandXdgSurface* xdgSurface)
{
    QWaylandSurface* surface = xdgSurface ? xdgSurface->surface() : nullptr;
    if (!surface) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("error")},
            {QStringLiteral("code"), QStringLiteral("invalid-xdg-surface")},
            {QStringLiteral("message"), QStringLiteral("An XDG top-level had no Wayland surface")},
        });
        return;
    }
    if (static_cast<int>(m_Windows.size()) >= m_Options.maxWindows) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("window-rejected")},
            {QStringLiteral("reason"), m_Options.maxWindows == 1
                                           ? QStringLiteral("m2-single-toplevel-limit")
                                           : QStringLiteral("window-limit")},
        });
        toplevel->sendClose();
        if (m_Options.maxWindows == 1) {
            const QPointer<QWaylandSurface> rejected(surface);
            QTimer::singleShot(0, this, [this, rejected] {
                if (rejected)
                    destroyClientForSurface(rejected);
            });
        }
        return;
    }

    ActiveWindow* window = registerWindow(surface, xdgSurface);
    if (!window)
        return;
    window->toplevel = toplevel;
    const quint64 windowId = window->id;

    connect(toplevel, &QWaylandXdgToplevel::titleChanged, this,
            [this, windowId] { emitTitle(windowId); });
    connect(toplevel, &QWaylandXdgToplevel::appIdChanged, this,
            [this, windowId] { emitAppId(windowId); });
    connect(toplevel, &QObject::destroyed, this,
            [this, windowId] { handleWindowDestroyed(windowId, QStringLiteral("toplevel-destroyed")); });

    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("window-create")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("title"), boundedText(toplevel->title())},
        {QStringLiteral("appId"), boundedText(toplevel->appId(), MaxAppIdText)},
        {QStringLiteral("width"), m_Options.width},
        {QStringLiteral("height"), m_Options.height},
    });
    if (windowCreated)
        windowCreated(windowId);

    if (m_Options.stream) {
        // Let the application choose its natural size; the client follows it
        // and later requests local resizes explicitly.
        configureWindow(window);
        return;
    }
    const QList<QWaylandXdgToplevel::State> states{
        QWaylandXdgToplevel::ActivatedState,
    };
    toplevel->sendConfigure(QSize(m_Options.width, m_Options.height), states);
}

void SeamlessCompositor::handlePopup(QWaylandXdgPopup* popup, QWaylandXdgSurface* xdgSurface)
{
    QWaylandSurface* surface = xdgSurface ? xdgSurface->surface() : nullptr;
    ActiveWindow* parent = popup ? findWindowForXdgSurface(popup->parentXdgSurface()) : nullptr;
    // Popups are stream-only: the M2 lifecycle contract has no parent field.
    if (!m_Options.stream || !surface || !parent ||
        static_cast<int>(m_Windows.size()) >= m_Options.maxWindows) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("popup-rejected")},
            {QStringLiteral("reason"), !m_Options.stream ? QStringLiteral("m2-single-toplevel-only")
                                       : !parent         ? QStringLiteral("unknown-parent")
                                                         : QStringLiteral("window-limit")},
        });
        if (popup)
            popup->sendPopupDone();
        return;
    }
    const quint64 parentId = parent->id;
    ActiveWindow* window = registerWindow(surface, xdgSurface);
    if (!window)
        return;
    window->popup = popup;
    window->parentId = parentId;
    const quint64 windowId = window->id;

    connect(popup, &QObject::destroyed, this,
            [this, windowId] { handleWindowDestroyed(windowId, QStringLiteral("popup-destroyed")); });
    connect(popup, &QWaylandXdgPopup::configuredGeometryChanged, this,
            [this, windowId] { emitPopupPosition(windowId); });

    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("window-create")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("parent"), static_cast<qint64>(parentId)},
        {QStringLiteral("popup"), true},
        {QStringLiteral("title"), QString()},
        {QStringLiteral("appId"), QString()},
        {QStringLiteral("width"), m_Options.width},
        {QStringLiteral("height"), m_Options.height},
    });
    // There is no output edge to constrain against: every popup is a separate
    // local window, so the unconstrained position is the final one.
    popup->sendConfigure(QRect(popup->unconstrainedPosition(), popup->positionerSize()));
    emitPopupPosition(windowId);
}

void SeamlessCompositor::emitPopupPosition(quint64 windowId)
{
    ActiveWindow* window = findWindow(windowId);
    if (!window || !window->popup)
        return;
    const QRect geometry = window->popup->configuredGeometry();
    if (qAbs(geometry.x()) > MaximumWidth || qAbs(geometry.y()) > MaximumHeight)
        return;
    // Relative to the parent's window geometry, which is the parent's local
    // native window origin on the client.
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("popup-position")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("parent"), static_cast<qint64>(window->parentId)},
        {QStringLiteral("x"), geometry.x()},
        {QStringLiteral("y"), geometry.y()},
    });
}

SeamlessCompositor::ActiveWindow* SeamlessCompositor::findWindowForXdgSurface(
    QWaylandXdgSurface* xdgSurface) const
{
    if (!xdgSurface)
        return nullptr;
    for (const auto& [id, window] : m_Windows) {
        Q_UNUSED(id);
        if (window->xdgSurface == xdgSurface)
            return window.get();
    }
    return nullptr;
}

quint64 SeamlessCompositor::rootWindowId(const ActiveWindow* window) const
{
    // Parents always have lower IDs, so this walk terminates.
    while (window && window->parentId != 0)
        window = findWindow(window->parentId);
    return window ? window->id : 0;
}

bool SeamlessCompositor::dismissPopups(quint64 rootId)
{
    // Highest IDs are the innermost popups; xdg-shell dismisses them first.
    std::vector<QPointer<QWaylandXdgPopup>> popups;
    for (auto it = m_Windows.rbegin(); it != m_Windows.rend(); ++it) {
        if (it->second->popup && rootWindowId(it->second.get()) == rootId)
            popups.emplace_back(it->second->popup);
    }
    for (const QPointer<QWaylandXdgPopup>& popup : popups) {
        if (popup)
            popup->sendPopupDone();
    }
    return !popups.empty();
}

void SeamlessCompositor::configureWindow(ActiveWindow* window)
{
    if (!window || !window->toplevel)
        return;
    QList<QWaylandXdgToplevel::State> states;
    if (window->activated)
        states.append(QWaylandXdgToplevel::ActivatedState);
    const QSize size = window->requestedSize.isValid() ? window->requestedSize : QSize(0, 0);
    window->toplevel->sendConfigure(size, states);
}

void SeamlessCompositor::handleDamage(quint64 windowId, const QRegion& damage)
{
    ActiveWindow* window = findWindow(windowId);
    if (!window || !window->surface || !window->view)
        return;
    if (m_Stream) {
        streamDamage(window, damage);
        return;
    }

    // QWaylandSurfaceGrabber is asynchronous. Keep at most one readback alive
    // per surface and collapse a burst of commits to one bounded follow-up
    // capture. This keeps frame sequences ordered and prevents a fast client
    // from allocating an unbounded number of full-size QImages.
    if (window->captureInFlight) {
        if (!damage.isEmpty())
            window->pendingDamage |= damage.boundingRect();
        return;
    }
    window->captureInFlight = true;

    QWaylandSurface* surface = window->surface;
    m_Output->frameStarted();
    const bool advanced = window->view->advance();
    const QWaylandBufferRef buffer = window->view->currentBuffer();

    if (damage.isEmpty()) {
        completeCapture(windowId, surface);
        return;
    }
    const quint64 sequence = window->nextFrameSequence++;
    if (!advanced || !buffer.hasBuffer()) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("frame-capture-failed")},
            {QStringLiteral("id"), static_cast<qint64>(windowId)},
            {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
            {QStringLiteral("error"), QStringLiteral("view-buffer-not-ready")},
        });
        completeCapture(windowId, surface);
        return;
    }
    const QSize bufferSize = buffer.size();
    if (bufferSize.width() <= 0 || bufferSize.height() <= 0 ||
        bufferSize.width() > m_Options.width || bufferSize.height() > m_Options.height ||
        static_cast<qint64>(bufferSize.width()) * bufferSize.height() > MaximumPixels) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("frame-capture-failed")},
            {QStringLiteral("id"), static_cast<qint64>(windowId)},
            {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
            {QStringLiteral("error"), QStringLiteral("unsafe-buffer-size")},
            {QStringLiteral("width"), bufferSize.width()},
            {QStringLiteral("height"), bufferSize.height()},
        });
        completeCapture(windowId, surface);
        return;
    }

    const QRegion boundedDamage = damage.intersected(QRect(QPoint(0, 0), bufferSize));
    bool damageTruncated = false;
    const QJsonArray rectangles = damageRectangles(boundedDamage, &damageTruncated);
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("window-damage")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
        {QStringLiteral("bufferType"), bufferTypeName(buffer)},
        {QStringLiteral("rectangles"), rectangles},
        {QStringLiteral("rectanglesTruncated"), damageTruncated},
    });

    auto* grabber = new QWaylandSurfaceGrabber(surface, this);
    connect(grabber, &QWaylandSurfaceGrabber::success, this,
            [this, grabber, surface = QPointer<QWaylandSurface>(surface), windowId, sequence,
             rectangles, damageTruncated](const QImage& grabbed) {
                ActiveWindow* current = findWindow(windowId);
                if (!current || current->surface != surface) {
                    grabber->deleteLater();
                    return;
                }
                if (grabbed.width() <= 0 || grabbed.height() <= 0 ||
                    grabbed.width() > m_Options.width || grabbed.height() > m_Options.height ||
                    static_cast<qint64>(grabbed.width()) * grabbed.height() > MaximumPixels) {
                    m_Emitter.writeEvent(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("frame-capture-failed")},
                        {QStringLiteral("id"), static_cast<qint64>(windowId)},
                        {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
                        {QStringLiteral("error"), QStringLiteral("unsafe-grab-size")},
                    });
                } else {
                    const QImage normalized = grabbed.convertToFormat(
                        QImage::Format_RGBA8888_Premultiplied);
                    const QByteArray digest = normalizedImageSha256(normalized);
                    QString captureFile;
                    QString captureError;
                    if (!m_Options.captureDir.isEmpty() &&
                        !saveCapture(normalized, windowId, sequence, &captureFile, &captureError)) {
                        m_Emitter.writeEvent(QJsonObject{
                            {QStringLiteral("type"), QStringLiteral("capture-file-error")},
                            {QStringLiteral("id"), static_cast<qint64>(windowId)},
                            {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
                            {QStringLiteral("message"), boundedText(captureError)},
                        });
                    }
                    QJsonObject metadata{
                        {QStringLiteral("type"), QStringLiteral("frame-metadata")},
                        {QStringLiteral("id"), static_cast<qint64>(windowId)},
                        {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
                        {QStringLiteral("width"), normalized.width()},
                        {QStringLiteral("height"), normalized.height()},
                        {QStringLiteral("pixelFormat"), QStringLiteral("rgba8888-premultiplied")},
                        {QStringLiteral("sha256"), QString::fromLatin1(digest)},
                        {QStringLiteral("damage"), rectangles},
                        {QStringLiteral("damageTruncated"), damageTruncated},
                    };
                    if (!captureFile.isEmpty())
                        metadata.insert(QStringLiteral("captureFile"), captureFile);
                    m_Emitter.writeEvent(metadata);
                    if (frameCaptured) {
                        frameCaptured(CapturedFrame{
                            windowId,
                            sequence,
                            normalized.size(),
                            digest,
                        });
                    }
                }
                if (surface)
                    completeCapture(windowId, surface);
                grabber->deleteLater();
            });
    connect(grabber, &QWaylandSurfaceGrabber::failed, this,
            [this, grabber, surface = QPointer<QWaylandSurface>(surface), windowId, sequence,
             bufferType = bufferTypeName(buffer)](QWaylandSurfaceGrabber::Error error) {
                ActiveWindow* current = findWindow(windowId);
                if (!current || current->surface != surface) {
                    grabber->deleteLater();
                    return;
                }
                m_Emitter.writeEvent(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("frame-capture-failed")},
                    {QStringLiteral("id"), static_cast<qint64>(windowId)},
                    {QStringLiteral("sequence"), static_cast<qint64>(sequence)},
                    {QStringLiteral("bufferType"), bufferType},
                    {QStringLiteral("error"), grabErrorName(error)},
                });
                if (surface)
                    completeCapture(windowId, surface);
                grabber->deleteLater();
            });
    grabber->grab();
}

