#include "sessioncanvas.h"

#include <QPointingDevice>
#include <QTabletEvent>
#include <QTouchEvent>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
int normalizeDegrees(double degrees) {
    const double wrapped = std::fmod(std::fmod(degrees, 360.0) + 360.0, 360.0);
    return int(std::lround(wrapped)) % 360;
}

int penButtons(Qt::MouseButtons buttons) {
    int mask = 0;
    if (buttons.testFlag(Qt::RightButton)) mask |= 0x01;
    if (buttons.testFlag(Qt::MiddleButton)) mask |= 0x02;
    if (buttons.testFlag(Qt::BackButton) || buttons.testFlag(Qt::ExtraButton1)) mask |= 0x04;
    return mask;
}
} // namespace

void SessionCanvas::ensureTouchFeedbackDisabled() {
    if (m_TouchFeedbackDisabled || !m_Surface) return;
#ifdef Q_OS_WIN
    if (!m_Surface->handle()) return;
    const auto hwnd = reinterpret_cast<HWND>(m_Surface->winId());
    if (!hwnd) return;
    auto fnSetWindowFeedbackSetting = reinterpret_cast<decltype(SetWindowFeedbackSetting)*>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowFeedbackSetting"));
    if (fnSetWindowFeedbackSetting) {
        constexpr FEEDBACK_TYPE feedbackTypes[] = {
            FEEDBACK_TOUCH_CONTACTVISUALIZATION,
            FEEDBACK_PEN_BARRELVISUALIZATION,
            FEEDBACK_PEN_TAP,
            FEEDBACK_PEN_DOUBLETAP,
            FEEDBACK_PEN_PRESSANDHOLD,
            FEEDBACK_PEN_RIGHTTAP,
            FEEDBACK_TOUCH_TAP,
            FEEDBACK_TOUCH_DOUBLETAP,
            FEEDBACK_TOUCH_PRESSANDHOLD,
            FEEDBACK_TOUCH_RIGHTTAP,
            FEEDBACK_GESTURE_PRESSANDTAP,
        };
        for (FEEDBACK_TYPE ft : feedbackTypes) {
            BOOL val = FALSE;
            fnSetWindowFeedbackSetting(hwnd, ft, 0, sizeof(val), &val);
        }
    }
#endif
    m_TouchFeedbackDisabled = true;
}

void SessionCanvas::appTabletProximity(QTabletEvent* event) {
    if (!event) return;
    if (event->type() == QEvent::TabletEnterProximity) {
        if (event->pointerType() == QPointingDevice::PointerType::Eraser) m_PenTool = QStringLiteral("eraser");
        else if (event->pointerType() == QPointingDevice::PointerType::Pen || m_PenTool.isEmpty()) m_PenTool = QStringLiteral("pen");
    } else if (event->type() == QEvent::TabletLeaveProximity) {
        releasePen(false);
    }
}

void SessionCanvas::releasePen(bool cancel) {
    if (!m_PenDown && !m_PenHovering) return;
    const bool wasDown = m_PenDown;
    m_PenDown = false;
    m_PenHovering = false;
    emit input({{"type", "pen"}, {"phase", (cancel || wasDown) ? "cancel" : "hover-leave"},
                {"tool", m_PenTool}, {"buttons", 0},
                {"x", m_PenPosition.x()}, {"y", m_PenPosition.y()}, {"pressure", 0.0}});
}

void SessionCanvas::tablet(QTabletEvent* event) {
    if (m_LocalWindowDrag || width() <= 0 || height() <= 0) { releasePen(true); event->accept(); return; }
    ensureTouchFeedbackDisabled();
    const QPointF current(qBound(0.0, event->position().x() / width(), 1.0),
                          qBound(0.0, event->position().y() / height(), 1.0));
    m_PenPosition = current;
    if (event->pointerType() == QPointingDevice::PointerType::Eraser) m_PenTool = QStringLiteral("eraser");
    else if (event->pointerType() == QPointingDevice::PointerType::Pen || m_PenTool.isEmpty()) m_PenTool = QStringLiteral("pen");
    if (event->type() == QEvent::TabletEnterProximity) {
        m_PenHovering = true;
        event->accept();
        return;
    }
    if (event->type() == QEvent::TabletLeaveProximity) {
        releasePen(false);
        event->accept();
        return;
    }
    QString phase;
    const bool tipDown = event->buttons().testFlag(Qt::LeftButton) || event->pressure() > 0.0;
    if (event->type() == QEvent::TabletPress) {
        activateCanvas();
        m_Hovered = true; refresh();
        m_PenDown = true; m_PenHovering = true;
        phase = QStringLiteral("down");
    } else if (event->type() == QEvent::TabletRelease) {
        m_PenDown = false; m_PenHovering = true;
        phase = QStringLiteral("up");
    } else if (event->type() == QEvent::TabletMove) {
        if (m_PenDown || tipDown) {
            if (!m_PenDown) {
                activateCanvas();
                m_Hovered = true; refresh();
                m_PenDown = true; m_PenHovering = true;
                phase = QStringLiteral("down");
            } else {
                phase = QStringLiteral("move");
            }
        } else {
            m_PenHovering = true;
            phase = QStringLiteral("hover");
        }
    } else {
        event->ignore();
        return;
    }
    const double pressure = (phase == "down" || phase == "move") ? qBound(0.0, double(event->pressure()), 1.0) : 0.0;
    QJsonObject payload{{"type", "pen"}, {"phase", phase}, {"tool", m_PenTool},
                        {"buttons", penButtons(event->buttons())},
                        {"x", current.x()}, {"y", current.y()}, {"pressure", pressure}};
    const auto caps = event->pointingDevice() ? event->pointingDevice()->capabilities() : QInputDevice::Capabilities{};
    const bool hasTilt = caps.testFlag(QInputDevice::Capability::XTilt) || caps.testFlag(QInputDevice::Capability::YTilt) ||
                         event->xTilt() != 0.0 || event->yTilt() != 0.0;
    if (hasTilt) {
        constexpr double kPi = 3.14159265358979323846;
        const double xTiltDeg = qBound(-89.0, double(event->xTilt()), 89.0);
        const double yTiltDeg = qBound(-89.0, double(event->yTilt()), 89.0);
        const double tx = std::tan(xTiltDeg * kPi / 180.0);
        const double ty = std::tan(yTiltDeg * kPi / 180.0);
        const double tanTilt = std::hypot(tx, ty);
        const int tilt = qBound(0, int(std::lround(std::atan(tanTilt) * 180.0 / kPi)), 90);
        const int rotation = tanTilt > 1e-6 ? normalizeDegrees(std::atan2(-tx, ty) * 180.0 / kPi) : 0;
        payload["tilt"] = tilt;
        payload["rotation"] = rotation;
    } else if (caps.testFlag(QInputDevice::Capability::Rotation) && std::isfinite(event->rotation())) {
        payload["rotation"] = normalizeDegrees(event->rotation());
    }
    touchInput(payload);
    event->accept();
}

void SessionCanvas::touchEvent(QTouchEvent* event) {
    if (!event->pointingDevice() || event->pointingDevice()->type() != QInputDevice::DeviceType::TouchScreen) { event->ignore(); return; }
    if (m_LocalWindowDrag || width() <= 0 || height() <= 0) { m_Touches.clear(); m_PendingTouches.clear(); event->accept(); return; }
    ensureTouchFeedbackDisabled();
    if (event->type() == QEvent::TouchCancel) {
        if (!m_Touches.isEmpty()) emit input({{"type", "touch-cancel"}});
        m_Touches.clear(); m_PendingTouches.clear(); event->accept(); return;
    }
    if (event->type() == QEvent::TouchBegin) {
        if (!m_Touches.isEmpty()) emit input({{"type", "touch-cancel"}});
        m_Touches.clear(); m_PendingTouches.clear();
        activateCanvas();
        m_Hovered = true; refresh();
    }
    const auto caps = event->pointingDevice()->capabilities();
    const bool hasArea = caps.testFlag(QInputDevice::Capability::Area);
    const bool hasPressure = caps.testFlag(QInputDevice::Capability::Pressure);
    const bool hasRotation = caps.testFlag(QInputDevice::Capability::Rotation);
    for (const auto& point : event->points()) {
        const auto state = point.state();
        if (state == QEventPoint::State::Stationary) continue;
        const QPointF current(qBound(0.0, point.position().x() / width(), 1.0),
                              qBound(0.0, point.position().y() / height(), 1.0));
        QString phase;
        if (state == QEventPoint::State::Pressed) phase = "down";
        else if (state == QEventPoint::State::Updated) phase = "move";
        else if (state == QEventPoint::State::Released) phase = "up";
        else continue;
        // Platform touch IDs can be ever-increasing sequence numbers. Send a
        // small slot that stays stable for the lifetime of each contact.
        auto touch = m_Touches.find(point.id());
        if (phase == "down") {
            if (touch != m_Touches.end()) continue;
            int slot = 0;
            while (std::any_of(m_Touches.cbegin(), m_Touches.cend(), [slot](const Touch& t) { return t.slot == slot; })) slot++;
            if (slot >= MaxTouches) continue;
            touch = m_Touches.insert(point.id(), {slot, current});
        } else if (touch == m_Touches.end()) continue;
        const auto previous = touch->position;
        const double pressure = (phase == "up") ? 0.0
            : (hasPressure && point.pressure() > 0.0 ? qBound(0.0, double(point.pressure()), 1.0) : 1.0);
        QJsonObject payload{{"type", "touch"}, {"phase", phase}, {"id", touch->slot},
                            {"x", current.x()}, {"y", current.y()}, {"dx", current.x() - previous.x()},
                            {"dy", current.y() - previous.y()}, {"pressure", pressure}};
        if (hasArea) {
            const QSizeF ellipse = point.ellipseDiameters();
            if (std::isfinite(ellipse.width()) && std::isfinite(ellipse.height()) && (ellipse.width() > 0.0 || ellipse.height() > 0.0)) {
                const double normW = qBound(0.0, ellipse.width() / width(), 1.0);
                const double normH = qBound(0.0, ellipse.height() / height(), 1.0);
                payload["major"] = qMax(normW, normH);
                payload["minor"] = qMin(normW, normH);
            }
        }
        if (hasRotation && std::isfinite(point.rotation())) {
            payload["rotation"] = normalizeDegrees(point.rotation());
        }
        touchInput(payload);
        if (phase == "up") m_Touches.erase(touch); else touch->position = current;
    }
    if (event->type() == QEvent::TouchEnd && !m_Touches.isEmpty()) {
        for (auto it = m_Touches.cbegin(); it != m_Touches.cend(); ++it) {
            touchInput({{"type", "touch"}, {"phase", "up"}, {"id", it->slot},
                        {"x", it->position.x()}, {"y", it->position.y()},
                        {"dx", 0.0}, {"dy", 0.0}, {"pressure", 0.0}});
        }
        m_Touches.clear();
    }
    event->accept();
}

void SessionCanvas::touchInput(const QJsonObject& event) {
    // The first contact on an inactive window arrives before activation. The
    // worker ignores unfocused input, so hold the gesture briefly instead of
    // losing its down event and with it every following move and release.
    if (m_LastState.value("focused").toBool() && m_PendingTouches.isEmpty()) { emit input(event); return; }
    if (m_PendingTouches.isEmpty()) m_PendingTouchAge.start();
    if (m_PendingTouches.size() < MaxPendingTouches) m_PendingTouches.append(event);
    flushPendingTouches();
}

void SessionCanvas::flushPendingTouches() {
    if (m_PendingTouches.isEmpty()) return;
    if (m_PendingTouchAge.elapsed() > PendingTouchMs) { m_PendingTouches.clear(); return; }
    if (!m_LastState.value("focused").toBool()) return;
    const auto pending = std::exchange(m_PendingTouches, {});
    for (const auto& event : pending) emit input(event);
}
