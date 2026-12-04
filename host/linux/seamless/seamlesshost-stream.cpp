// SPDX-License-Identifier: GPL-3.0-or-later
// SeamlessCompositor frame streaming, client input routing and capture persistence.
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

void SeamlessCompositor::streamDamage(ActiveWindow* window, const QRegion& damage)
{
    m_Output->frameStarted();
    window->view->advance();
    // Surface damage is in surface-local (logical) coordinates.
    const int scale = qMax(1, window->surface->bufferScale());
    for (const QRect& rectangle : damage) {
        window->pendingDamage |= QRect(rectangle.x() * scale, rectangle.y() * scale,
                                       rectangle.width() * scale, rectangle.height() * scale);
    }
    if (m_FramesInFlight >= MaxFramesInFlight) {
        // The client has not painted earlier frames yet. Keep the union of
        // damage and withhold frame callbacks so the application slows down.
        m_FrameCallbacksDeferred = true;
        return;
    }
    sendStreamFrame(window);
}

void SeamlessCompositor::sendStreamFrame(ActiveWindow* window)
{
    const QWaylandBufferRef buffer = window->view->currentBuffer();
    QRegion damage = std::exchange(window->pendingDamage, QRegion());
    if (!buffer.hasBuffer()) {
        m_Output->sendFrameCallbacks();
        return;
    }
    if (!buffer.isSharedMemory()) {
        if (!window->unsupportedReported) {
            window->unsupportedReported = true;
            m_Emitter.writeEvent(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("frame-capture-failed")},
                {QStringLiteral("id"), static_cast<qint64>(window->id)},
                {QStringLiteral("sequence"), static_cast<qint64>(window->nextFrameSequence)},
                {QStringLiteral("bufferType"), bufferTypeName(buffer)},
                {QStringLiteral("error"), QStringLiteral("unsupported-buffer-type")},
            });
        }
        m_Output->sendFrameCallbacks();
        return;
    }

    QImage image = buffer.image();
    if (image.isNull() || image.width() <= 0 || image.height() <= 0 ||
        image.width() > MaximumWidth || image.height() > MaximumHeight ||
        static_cast<qint64>(image.width()) * image.height() > MaximumPixels) {
        m_Emitter.writeEvent(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("frame-capture-failed")},
            {QStringLiteral("id"), static_cast<qint64>(window->id)},
            {QStringLiteral("sequence"), static_cast<qint64>(window->nextFrameSequence)},
            {QStringLiteral("error"), QStringLiteral("unsafe-buffer-size")},
            {QStringLiteral("imageNull"), image.isNull()},
            {QStringLiteral("width"), image.width()},
            {QStringLiteral("height"), image.height()},
            {QStringLiteral("bufferWidth"), buffer.size().width()},
            {QStringLiteral("bufferHeight"), buffer.size().height()},
        });
        m_Output->sendFrameCallbacks();
        return;
    }
    const bool opaque = image.format() == QImage::Format_RGB32;
    if (!opaque && image.format() != QImage::Format_ARGB32_Premultiplied)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    const QRect full(QPoint(0, 0), image.size());
    if (image.size() != window->lastSentSize)
        damage = full;
    else
        damage = damage.intersected(full);
    if (damage.isEmpty()) {
        m_Output->sendFrameCallbacks();
        return;
    }

    QList<QRect> rectangles;
    if (damage.rectCount() > MaxStreamRects)
        rectangles.append(damage.boundingRect());
    else
        rectangles = QList<QRect>(damage.begin(), damage.end());

    const quint64 sequence = window->nextFrameSequence++;
    SeamlessStream::FrameHeader header {};
    header.sequence = qToLittleEndian(sequence);
    header.width = qToLittleEndian(static_cast<quint32>(image.width()));
    header.height = qToLittleEndian(static_cast<quint32>(image.height()));
    header.bufferScale = qToLittleEndian(static_cast<quint16>(qBound(1, window->surface->bufferScale(), 8)));
    header.rectCount = qToLittleEndian(static_cast<quint16>(rectangles.size()));
    header.encoding = SeamlessStream::EncodingZlib;
    header.pixelFormat = SeamlessStream::PixelArgb32Premultiplied;

    QByteArray payload(reinterpret_cast<const char*>(&header), sizeof(header));
    QByteArray raw;
    for (const QRect& rectangle : std::as_const(rectangles)) {
        const qsizetype rowBytes = static_cast<qsizetype>(rectangle.width()) * 4;
        raw.resize(rowBytes * rectangle.height());
        for (int row = 0; row < rectangle.height(); ++row) {
            const uchar* source = image.constScanLine(rectangle.y() + row) + rectangle.x() * 4;
            char* target = raw.data() + row * rowBytes;
            std::memcpy(target, source, static_cast<size_t>(rowBytes));
            if (opaque) {
                // XRGB padding bytes are undefined; make them opaque alpha.
                auto* pixels = reinterpret_cast<quint32*>(target);
                for (int column = 0; column < rectangle.width(); ++column)
                    pixels[column] |= 0xff000000u;
            }
        }
        const QByteArray encoded = qCompress(raw, 1);
        SeamlessStream::FrameRect rect {};
        rect.x = qToLittleEndian(static_cast<quint32>(rectangle.x()));
        rect.y = qToLittleEndian(static_cast<quint32>(rectangle.y()));
        rect.width = qToLittleEndian(static_cast<quint32>(rectangle.width()));
        rect.height = qToLittleEndian(static_cast<quint32>(rectangle.height()));
        rect.dataLength = qToLittleEndian(static_cast<quint32>(encoded.size()));
        payload.append(reinterpret_cast<const char*>(&rect), sizeof(rect));
        payload.append(encoded);
    }

    m_Stream->sendRecord(SeamlessStream::Frame, static_cast<quint32>(window->id), payload);
    ++m_FramesInFlight;
    window->lastSentSize = image.size();
    window->mapped = true;
    if (m_FramesInFlight < MaxFramesInFlight) {
        m_Output->sendFrameCallbacks();
        m_FrameCallbacksDeferred = false;
    } else {
        m_FrameCallbacksDeferred = true;
    }
}

void SeamlessCompositor::handleFrameAck()
{
    if (m_FramesInFlight > 0)
        --m_FramesInFlight;
    for (auto& [id, window] : m_Windows) {
        Q_UNUSED(id);
        if (m_FramesInFlight >= MaxFramesInFlight)
            break;
        if (!window->pendingDamage.isEmpty() && window->view && window->surface)
            sendStreamFrame(window.get());
    }
    if (m_FrameCallbacksDeferred && m_FramesInFlight < MaxFramesInFlight) {
        m_FrameCallbacksDeferred = false;
        m_Output->sendFrameCallbacks();
    }
}

void SeamlessCompositor::handleClientInput(quint32 windowId, const QJsonObject& input)
{
    const QString type = input.value(QStringLiteral("type")).toString();
    ActiveWindow* window = findWindow(windowId);
    if (!window || !window->surface || !window->view)
        return; // Stale input for a destroyed window is ignored.
    QWaylandSeat* seat = defaultSeat();
    if (!seat)
        return;

    const auto boundedCoordinate = [](const QJsonValue& value) {
        const double number = value.toDouble();
        return std::isfinite(number) ? qBound(-65536.0, number, 65536.0) : 0.0;
    };

    if (type == QStringLiteral("pointer-move")) {
        const QPointF position(boundedCoordinate(input.value(QStringLiteral("x"))),
                               boundedCoordinate(input.value(QStringLiteral("y"))));
        seat->sendMouseMoveEvent(window->view, position, position);
        m_PointerFocusId = windowId;
    } else if (type == QStringLiteral("pointer-button")) {
        const int button = input.value(QStringLiteral("button")).toInt();
        static const QList<int> allowed{Qt::LeftButton, Qt::RightButton, Qt::MiddleButton,
                                        Qt::BackButton, Qt::ForwardButton};
        if (!allowed.contains(button) || m_PointerFocusId != windowId)
            return;
        if (input.value(QStringLiteral("pressed")).toBool()) {
            if (!window->popup && dismissPopups(windowId))
                return;
            m_PressedButtons.insert(button);
            seat->sendMousePressEvent(static_cast<Qt::MouseButton>(button));
        } else if (m_PressedButtons.erase(button) > 0) {
            seat->sendMouseReleaseEvent(static_cast<Qt::MouseButton>(button));
        }
    } else if (type == QStringLiteral("pointer-axis")) {
        if (m_PointerFocusId != windowId)
            return;
        const int dx = qBound(-12000, input.value(QStringLiteral("dx")).toInt(), 12000);
        const int dy = qBound(-12000, input.value(QStringLiteral("dy")).toInt(), 12000);
        if (dy != 0)
            seat->sendMouseWheelEvent(Qt::Vertical, dy);
        if (dx != 0)
            seat->sendMouseWheelEvent(Qt::Horizontal, dx);
    } else if (type == QStringLiteral("pointer-leave")) {
        if (m_PointerFocusId == windowId && m_PressedButtons.empty()) {
            seat->setMouseFocus(nullptr);
            m_PointerFocusId = 0;
        }
    } else if (type == QStringLiteral("key")) {
        if (m_KeyboardFocusId != windowId)
            return;
        const qint64 code = input.value(QStringLiteral("code")).toInteger();
        const int qtKey = input.value(QStringLiteral("qtKey")).toInt();
        if (code < 0 || code > 767)
            return;
        sendKey(static_cast<quint32>(code), qtKey,
                input.value(QStringLiteral("modifiers")).toInt(),
                boundedText(input.value(QStringLiteral("text")).toString(), 64),
                input.value(QStringLiteral("pressed")).toBool());
    } else if (type == QStringLiteral("focus")) {
        if (window->popup)
            return; // Keyboard focus stays with the root top-level.
        const bool focused = input.value(QStringLiteral("focused")).toBool();
        if (!focused)
            dismissPopups(windowId);
        if (focused) {
            if (m_KeyboardFocusId != 0 && m_KeyboardFocusId != windowId)
                releaseHeldInput();
            for (auto& [id, other] : m_Windows) {
                if (id != windowId && other->activated) {
                    other->activated = false;
                    configureWindow(other.get());
                }
            }
            seat->setKeyboardFocus(window->surface);
            m_KeyboardFocusId = windowId;
            if (!window->activated) {
                window->activated = true;
                configureWindow(window);
            }
        } else if (m_KeyboardFocusId == windowId) {
            releaseHeldInput();
            seat->setKeyboardFocus(nullptr);
            m_KeyboardFocusId = 0;
            window->activated = false;
            configureWindow(window);
        }
    } else if (type == QStringLiteral("configure")) {
        const int width = input.value(QStringLiteral("width")).toInt();
        const int height = input.value(QStringLiteral("height")).toInt();
        if (width < 1 || height < 1 || width > MaximumWidth || height > MaximumHeight)
            return;
        const QSize size(width, height);
        if (window->requestedSize == size)
            return;
        window->requestedSize = size;
        configureWindow(window);
    } else if (type == QStringLiteral("close")) {
        if (window->toplevel)
            window->toplevel->sendClose();
    }
}

void SeamlessCompositor::sendKey(quint32 code, int qtKey, int modifiers, const QString& text,
                                 bool pressed)
{
    QWaylandSeat* seat = defaultSeat();
    if (!seat || (code == 0 && qtKey == 0))
        return;
    if (code != 0) {
        if (pressed) {
            if (!m_PressedKeys.insert(code).second)
                return; // Repeats are generated by the Wayland client itself.
        } else if (m_PressedKeys.erase(code) == 0) {
            return;
        }
    }
    QKeyEvent event(pressed ? QEvent::KeyPress : QEvent::KeyRelease, qtKey,
                    Qt::KeyboardModifiers(modifiers) & Qt::KeyboardModifierMask,
                    code != 0 ? code + 8 : 0, 0, 0, pressed ? text : QString());
    seat->sendFullKeyEvent(&event);
}

void SeamlessCompositor::releaseHeldInput()
{
    QWaylandSeat* seat = defaultSeat();
    if (!seat)
        return;
    const std::set<quint32> keys = std::exchange(m_PressedKeys, {});
    for (const quint32 code : keys) {
        QKeyEvent event(QEvent::KeyRelease, 0, Qt::NoModifier, code + 8, 0, 0);
        seat->sendFullKeyEvent(&event);
    }
    const std::set<int> buttons = std::exchange(m_PressedButtons, {});
    for (const int button : buttons)
        seat->sendMouseReleaseEvent(static_cast<Qt::MouseButton>(button));
}

void SeamlessCompositor::completeCapture(quint64 windowId, QWaylandSurface* surface)
{
    ActiveWindow* window = findWindow(windowId);
    if (!window || window->surface != surface)
        return;
    window->captureInFlight = false;
    finishFrame(surface);
    const QRegion pending = std::exchange(window->pendingDamage, QRegion());
    if (!pending.isEmpty()) {
        const QPointer<QWaylandSurface> expected(surface);
        QTimer::singleShot(0, this, [this, windowId, expected, pending] {
            ActiveWindow* current = findWindow(windowId);
            if (expected && current && current->surface == expected)
                handleDamage(windowId, pending);
        });
    }
}

void SeamlessCompositor::finishFrame(QWaylandSurface*)
{
    if (m_Output)
        m_Output->sendFrameCallbacks();
}

void SeamlessCompositor::handleWindowDestroyed(quint64 windowId, const QString& reason)
{
    const auto found = m_Windows.find(windowId);
    if (found == m_Windows.end())
        return;
    std::unique_ptr<ActiveWindow> window = std::move(found->second);
    m_Windows.erase(found);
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
    if (m_KeyboardFocusId == windowId) {
        releaseHeldInput();
        m_KeyboardFocusId = 0;
    }
    if (m_PointerFocusId == windowId) {
        m_PressedButtons.clear();
        m_PointerFocusId = 0;
    }
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("window-destroy")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("reason"), reason},
    });
    if (window->view)
        window->view->deleteLater();
    if (windowDestroyed)
        windowDestroyed(windowId);
}

void SeamlessCompositor::emitTitle(quint64 windowId)
{
    ActiveWindow* window = findWindow(windowId);
    if (!window || !window->toplevel)
        return;
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("window-title")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("title"), boundedText(window->toplevel->title())},
    });
}

void SeamlessCompositor::emitAppId(quint64 windowId)
{
    ActiveWindow* window = findWindow(windowId);
    if (!window || !window->toplevel)
        return;
    m_Emitter.writeEvent(QJsonObject{
        {QStringLiteral("type"), QStringLiteral("window-app-id")},
        {QStringLiteral("id"), static_cast<qint64>(windowId)},
        {QStringLiteral("appId"), boundedText(window->toplevel->appId(), MaxAppIdText)},
    });
}

bool SeamlessCompositor::saveCapture(const QImage& image, quint64 windowId, quint64 sequence,
                                     QString* fileName, QString* error) const
{
    const QString pattern = QDir(m_Options.captureDir).filePath(
        QStringLiteral("deskport-window-%1-frame-%2-XXXXXX.png").arg(windowId).arg(sequence));
    QTemporaryFile output(pattern);
    output.setAutoRemove(true);
    if (!output.open()) {
        *error = output.errorString();
        return false;
    }
    output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!image.save(&output, "PNG") || !output.flush()) {
        *error = output.errorString().isEmpty() ? QStringLiteral("PNG encoding failed")
                                                : output.errorString();
        return false;
    }
    *fileName = QFileInfo(output.fileName()).fileName();
    output.setAutoRemove(false);
    output.close();
    return true;
}

