// SPDX-License-Identifier: GPL-3.0-or-later
// Shared constants, ActiveWindow state and formatting helpers for seamlesshost*.cpp.
#pragma once
#include "seamlesshost.h"
#include "streamchannel.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QRegion>
#include <QSize>
#include <QString>

#include <QtWaylandCompositor/QWaylandBufferRef>
#include <QtWaylandCompositor/QWaylandSurface>
#include <QtWaylandCompositor/QWaylandSurfaceGrabber>
#include <QtWaylandCompositor/QWaylandView>
#include <QtWaylandCompositor/QWaylandXdgPopup>
#include <QtWaylandCompositor/QWaylandXdgSurface>
#include <QtWaylandCompositor/QWaylandXdgToplevel>

namespace SeamlessDetail {
constexpr qsizetype MaxJsonLine = 32768;
constexpr int MaxMetadataText = 1024;
constexpr int MaxAppIdText = 255;
constexpr int MaxDamageRectangles = 128;
constexpr int MinimumDimension = 64;
constexpr int MaximumWidth = 7680;
constexpr int MaximumHeight = 4320;
constexpr qint64 MaximumPixels = 32LL * 1024LL * 1024LL;
constexpr int ChildCleanupTimeoutMs = 4500;
// Stream mode: frames sent but not yet painted by the client.
constexpr int MaxFramesInFlight = 2;
constexpr int MaxStreamRects = 16;
constexpr size_t MaxLauncherApps = 16;
constexpr int MaxLauncherCatalog = 32;

inline QString boundedText(const QString& value, int maximumBytes = MaxMetadataText)
{
    QString result = value.left(maximumBytes);
    while (result.toUtf8().size() > maximumBytes)
        result.chop(1);
    return result;
}

inline QJsonArray damageRectangles(const QRegion& damage, bool* truncated)
{
    QJsonArray result;
    int count = 0;
    for (const QRect& rectangle : damage) {
        if (count == MaxDamageRectangles) {
            *truncated = true;
            break;
        }
        result.append(QJsonObject{
            {QStringLiteral("x"), rectangle.x()},
            {QStringLiteral("y"), rectangle.y()},
            {QStringLiteral("width"), rectangle.width()},
            {QStringLiteral("height"), rectangle.height()},
        });
        ++count;
    }
    return result;
}

inline QString bufferTypeName(const QWaylandBufferRef& buffer)
{
    switch (buffer.bufferType()) {
    case QWaylandBufferRef::BufferType_SharedMemory:
        return QStringLiteral("wl_shm");
    case QWaylandBufferRef::BufferType_Egl:
        return QStringLiteral("egl");
    case QWaylandBufferRef::BufferType_Null:
        return QStringLiteral("none");
    }
    return QStringLiteral("unknown");
}

inline QString grabErrorName(QWaylandSurfaceGrabber::Error error)
{
    switch (error) {
    case QWaylandSurfaceGrabber::InvalidSurface:
        return QStringLiteral("invalid-surface");
    case QWaylandSurfaceGrabber::NoBufferAttached:
        return QStringLiteral("no-buffer-attached");
    case QWaylandSurfaceGrabber::UnknownBufferType:
        return QStringLiteral("unsupported-buffer-type");
    case QWaylandSurfaceGrabber::RendererNotReady:
        return QStringLiteral("renderer-not-ready");
    }
    return QStringLiteral("unknown-grab-error");
}

} // namespace SeamlessDetail

struct SeamlessCompositor::ActiveWindow {
    quint64 id = 0;
    QPointer<QWaylandSurface> surface;
    QPointer<QWaylandXdgSurface> xdgSurface;
    QPointer<QWaylandXdgToplevel> toplevel;
    // Popups: the parent window ID (0 for top-levels).
    QPointer<QWaylandXdgPopup> popup;
    quint64 parentId = 0;
    QWaylandView* view = nullptr;
    quint64 nextFrameSequence = 1;
    bool captureInFlight = false;
    QRegion pendingDamage;
    // Stream mode state.
    QSize lastSentSize;
    QSize requestedSize;
    bool mapped = false;
    bool activated = false;
    bool unsupportedReported = false;
};
