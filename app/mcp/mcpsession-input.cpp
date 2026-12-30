#include "mcpsession.h"

#include "backend/clipboardprotocol.h"
#include "terminal/termkeymap.h"

#include <Limelight.h>

#include <QElapsedTimer>
#include <QJsonObject>
#include <QSslCertificate>
#include <QThread>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace DeskPortMcp {
namespace {

uint8_t parsePenTool(const QString& tool) {
    if (tool == QStringLiteral("eraser")) return LI_TOOL_TYPE_ERASER;
    if (tool == QStringLiteral("pen")) return LI_TOOL_TYPE_PEN;
    return LI_TOOL_TYPE_UNKNOWN;
}

bool textNeedsClipboardPaste(const QString& text) {
    if (text.size() > 128) return true;
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if (u > 0x7E) return true;
    }
    return false;
}

} // namespace

int LiveMcpBackend::parseMouseButton(const QString& button) {
    if (button == QStringLiteral("right")) return BUTTON_RIGHT;
    if (button == QStringLiteral("middle")) return BUTTON_MIDDLE;
    if (button == QStringLiteral("x1") || button == QStringLiteral("back")) return BUTTON_X1;
    if (button == QStringLiteral("x2") || button == QStringLiteral("forward")) return BUTTON_X2;
    if (button == QStringLiteral("left") || button.isEmpty()) return BUTTON_LEFT;
    return 0;
}

void LiveMcpBackend::mapToStream(const PointerTarget& pos, int* outX, int* outY, int* outW, int* outH) const {
    const int sw = (m_Media && m_Media->streamWidth.load() > 0) ? m_Media->streamWidth.load() : std::max(1, m_LastW);
    const int sh = (m_Media && m_Media->streamHeight.load() > 0) ? m_Media->streamHeight.load() : std::max(1, m_LastH);
    mapCoordinates(pos.x, pos.y, pos.coordWidth, pos.coordHeight, sw, sh, outX, outY);
    if (outW) *outW = sw;
    if (outH) *outH = sh;
}

void LiveMcpBackend::sendModifiers(char mods, bool down) {
    const char action = down ? KEY_ACTION_DOWN : KEY_ACTION_UP;
    const char flags = 0;
    if (down) {
        if (mods & MODIFIER_META)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLWin), action, mods, flags);
        if (mods & MODIFIER_CTRL)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLControl), action, mods, flags);
        if (mods & MODIFIER_ALT)   LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLMenu), action, mods, flags);
        if (mods & MODIFIER_SHIFT) LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLShift), action, mods, flags);
    } else {
        if (mods & MODIFIER_SHIFT) LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLShift), action, 0, flags);
        if (mods & MODIFIER_ALT)   LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLMenu), action, 0, flags);
        if (mods & MODIFIER_CTRL)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLControl), action, 0, flags);
        if (mods & MODIFIER_META)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLWin), action, 0, flags);
    }
}

void LiveMcpBackend::sendKeyTap(short vkCode, char modifiers) {
    if (modifiers != 0) {
        sendModifiers(modifiers, true);
        QThread::msleep(12);
    }
    LiSendKeyboardEvent2(short(0x8000 | vkCode), KEY_ACTION_DOWN, modifiers, 0);
    QThread::msleep(18);
    LiSendKeyboardEvent2(short(0x8000 | vkCode), KEY_ACTION_UP, modifiers, 0);
    if (modifiers != 0) {
        QThread::msleep(12);
        sendModifiers(modifiers, false);
    }
}

bool LiveMcpBackend::click(const PointerTarget& pos, const QString& button, int count,
                           char modifiers, QString* error) {
    if (!ensureConnected(error)) return false;
    const int btn = parseMouseButton(button);
    if (btn == 0) {
        if (error) *error = QStringLiteral("Unsupported mouse button '%1' (use left, right, middle, x1, or x2).").arg(button);
        return false;
    }
    int x = 0, y = 0, sw = 1, sh = 1;
    mapToStream(pos, &x, &y, &sw, &sh);
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        LiSendMousePositionEvent(short(x), short(y), short(sw), short(sh));
        QThread::msleep(15);
        if (modifiers != 0) {
            sendModifiers(modifiers, true);
            QThread::msleep(12);
        }
        for (int i = 0; i < count; ++i) {
            LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, btn);
            QThread::msleep(20);
            LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, btn);
            if (i + 1 < count) QThread::msleep(55);
        }
        if (modifiers != 0) {
            QThread::msleep(12);
            sendModifiers(modifiers, false);
        }
    }
    markInputActivity(QStringLiteral("click"),
                      QStringLiteral("click %1×%2 (%3, %4)").arg(button).arg(count).arg(x).arg(y),
                      x, y);
    return true;
}

bool LiveMcpBackend::move(const PointerTarget& pos, QString* error) {
    if (!ensureConnected(error)) return false;
    int x = 0, y = 0, sw = 1, sh = 1;
    mapToStream(pos, &x, &y, &sw, &sh);
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        LiSendMousePositionEvent(short(x), short(y), short(sw), short(sh));
    }
    markInputActivity(QStringLiteral("move"), QStringLiteral("move (%1, %2)").arg(x).arg(y), x, y);
    return true;
}

bool LiveMcpBackend::drag(const PointerTarget& from, const PointerTarget& to,
                          const QString& button, int steps, char modifiers, QString* error) {
    if (!ensureConnected(error)) return false;
    const int btn = parseMouseButton(button);
    if (btn == 0) {
        if (error) *error = QStringLiteral("Unsupported mouse button '%1'.").arg(button);
        return false;
    }
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0, sw = 1, sh = 1;
    mapToStream(from, &x1, &y1, &sw, &sh);
    mapToStream(to, &x2, &y2, &sw, &sh);
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        LiSendMousePositionEvent(short(x1), short(y1), short(sw), short(sh));
        QThread::msleep(20);
        if (modifiers != 0) {
            sendModifiers(modifiers, true);
            QThread::msleep(12);
        }
        LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, btn);
        QThread::msleep(25);
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / double(steps);
            const int ix = int(std::lround(x1 + (x2 - x1) * t));
            const int iy = int(std::lround(y1 + (y2 - y1) * t));
            LiSendMousePositionEvent(short(ix), short(iy), short(sw), short(sh));
            QThread::msleep(12);
        }
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, btn);
        if (modifiers != 0) {
            QThread::msleep(12);
            sendModifiers(modifiers, false);
        }
    }
    markInputActivity(QStringLiteral("drag"),
                      QStringLiteral("drag (%1,%2)→(%3,%4)").arg(x1).arg(y1).arg(x2).arg(y2),
                      x1, y1, x2, y2);
    return true;
}

bool LiveMcpBackend::scroll(const std::optional<PointerTarget>& pos,
                            int deltaY, int deltaX, QString* error) {
    if (!ensureConnected(error)) return false;
    int x = -1, y = -1, sw = 1, sh = 1;
    if (pos.has_value()) {
        mapToStream(*pos, &x, &y, &sw, &sh);
    }
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        if (pos.has_value()) {
            LiSendMousePositionEvent(short(x), short(y), short(sw), short(sh));
            QThread::msleep(15);
        }
        if (deltaY != 0) LiSendHighResScrollEvent(short(qBound(-32767, deltaY, 32767)));
        if (deltaX != 0) LiSendHighResHScrollEvent(short(qBound(-32767, deltaX, 32767)));
    }
    markInputActivity(QStringLiteral("scroll"),
                      QStringLiteral("scroll dy=%1 dx=%2").arg(deltaY).arg(deltaX), x, y);
    return true;
}

bool LiveMcpBackend::pressKey(const KeySpec& key, int repeat, const QString& action, QString* error) {
    if (!ensureConnected(error)) return false;
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        if (action == QStringLiteral("down")) {
            if (key.modifiers != 0) sendModifiers(key.modifiers, true);
            LiSendKeyboardEvent2(short(0x8000 | key.vkCode), KEY_ACTION_DOWN, key.modifiers, 0);
            m_HeldKeys.insert(key.vkCode);
        } else if (action == QStringLiteral("up")) {
            LiSendKeyboardEvent2(short(0x8000 | key.vkCode), KEY_ACTION_UP, 0, 0);
            m_HeldKeys.remove(key.vkCode);
            if (key.modifiers != 0) sendModifiers(key.modifiers, false);
        } else {
            for (int i = 0; i < repeat; ++i) {
                sendKeyTap(key.vkCode, key.modifiers);
                if (i + 1 < repeat) QThread::msleep(25);
            }
        }
    }
    markInputActivity(QStringLiteral("key"), QStringLiteral("key %1 (vk=0x%2)").arg(action).arg(key.vkCode, 0, 16));
    return true;
}

bool LiveMcpBackend::typeText(const QString& text, bool submit, const QString& method, QString* error) {
    if (!ensureConnected(error)) return false;

    const bool wantPaste = (method == QStringLiteral("paste")) ||
                           (method == QStringLiteral("auto") && textNeedsClipboardPaste(text));
    if (wantPaste) {
        QString clipErr;
        QString previousClip;
        const bool hadBackup = clipboardGet(&previousClip, &clipErr);
        if (clipboardSet(text, &clipErr)) {
            const char pasteMod = isRemoteMacOs() ? MODIFIER_META : MODIFIER_CTRL;
            {
                std::lock_guard<std::mutex> lock(m_InputMutex);
                sendKeyTap(short('V'), pasteMod);
                QThread::msleep(65);
                if (submit) sendKeyTap(DeskPortTerm::kVkReturn, 0);
            }
            if (hadBackup && previousClip != text) {
                QString ignored;
                clipboardSet(previousClip, &ignored);
            }
            markInputActivity(QStringLiteral("type"),
                              QStringLiteral("paste text (%1 chars)").arg(text.size()));
            return true;
        }
        if (method == QStringLiteral("paste")) {
            if (error) *error = clipErr.isEmpty() ? QStringLiteral("Clipboard paste failed.") : clipErr;
            return false;
        }
        // In 'auto' mode, gracefully fall back to direct UTF-8 typing if clipboard is unavailable.
    }

    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        QString chunk;
        auto flushChunk = [&]() {
            if (chunk.isEmpty()) return;
            const QByteArray utf8 = chunk.toUtf8();
            LiSendUtf8TextEvent(utf8.constData(), static_cast<unsigned int>(utf8.size()));
            chunk.clear();
            QThread::msleep(15);
        };
        for (int i = 0; i < text.size(); ++i) {
            const QChar ch = text.at(i);
            if (ch == QLatin1Char('\r')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n')) ++i;
                flushChunk();
                sendKeyTap(DeskPortTerm::kVkReturn, 0);
            } else if (ch == QLatin1Char('\n')) {
                flushChunk();
                sendKeyTap(DeskPortTerm::kVkReturn, 0);
            } else if (ch == QLatin1Char('\t')) {
                flushChunk();
                sendKeyTap(DeskPortTerm::kVkTab, 0);
            } else {
                chunk.append(ch);
                if (chunk.size() >= 128) flushChunk();
            }
        }
        flushChunk();
        if (submit) sendKeyTap(DeskPortTerm::kVkReturn, 0);
    }
    markInputActivity(QStringLiteral("type"), QStringLiteral("type text (%1 chars)").arg(text.size()));
    return true;
}

bool LiveMcpBackend::touch(const TouchParams& params, QString* error) {
    if (!ensureConnected(error)) return false;
    if ((LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) == 0) {
        if (error) *error = QStringLiteral("Remote host does not advertise native touch/pen input support (LI_FF_PEN_TOUCH_EVENTS).");
        return false;
    }

    const int sw = (m_Media && m_Media->streamWidth.load() > 0) ? m_Media->streamWidth.load() : std::max(1, m_LastW);
    const int sh = (m_Media && m_Media->streamHeight.load() > 0) ? m_Media->streamHeight.load() : std::max(1, m_LastH);
    const auto toNorm = [&](const TouchPoint& tp, float* nx, float* ny) {
        mapNormalizedCoordinates(tp.x, tp.y, tp.coordWidth, tp.coordHeight, sw, sh, nx, ny);
    };
    const uint32_t baseId = params.pointerId % 16u;
    const float pressure = qBound(0.0f, params.point.pressure, 1.0f);
    const float areaMaj = qBound(0.0f, params.point.contactAreaMajor, 1.0f);
    const float areaMin = qBound(0.0f, params.point.contactAreaMinor, 1.0f);
    const uint16_t rot = params.point.rotation;

    int markX = -1, markY = -1, markX2 = -1, markY2 = -1;
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        if (params.action == QStringLiteral("cancel_all")) {
            LiSendTouchEvent(LI_TOUCH_EVENT_CANCEL_ALL, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN);
        } else if (params.action == QStringLiteral("cancel")) {
            LiSendTouchEvent(LI_TOUCH_EVENT_CANCEL, baseId, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN);
        } else if (params.action == QStringLiteral("tap")) {
            float nx = 0.0f, ny = 0.0f;
            toNorm(params.point, &nx, &ny);
            markX = int(std::lround(nx * sw));
            markY = int(std::lround(ny * sh));
            for (int i = 0; i < params.count; ++i) {
                LiSendTouchEvent(LI_TOUCH_EVENT_DOWN, baseId, nx, ny, pressure, areaMaj, areaMin, rot);
                QThread::msleep(25);
                LiSendTouchEvent(LI_TOUCH_EVENT_UP, baseId, nx, ny, 0.0f, areaMaj, areaMin, rot);
                if (i + 1 < params.count) QThread::msleep(55);
            }
        } else if (params.action == QStringLiteral("long_press")) {
            float nx = 0.0f, ny = 0.0f;
            toNorm(params.point, &nx, &ny);
            markX = int(std::lround(nx * sw));
            markY = int(std::lround(ny * sh));
            LiSendTouchEvent(LI_TOUCH_EVENT_DOWN, baseId, nx, ny, pressure, areaMaj, areaMin, rot);
            QThread::msleep(static_cast<unsigned long>(qBound(100, params.durationMs, 5000)));
            LiSendTouchEvent(LI_TOUCH_EVENT_UP, baseId, nx, ny, 0.0f, areaMaj, areaMin, rot);
        } else if (params.action == QStringLiteral("swipe")) {
            float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;
            toNorm(params.point, &x1, &y1);
            toNorm(params.to, &x2, &y2);
            markX = int(std::lround(x1 * sw));
            markY = int(std::lround(y1 * sh));
            markX2 = int(std::lround(x2 * sw));
            markY2 = int(std::lround(y2 * sh));

            const int fingers = qBound(1, params.fingers, 5);
            const int steps = qBound(2, params.steps, 60);
            const unsigned long stepDelay = static_cast<unsigned long>(std::max(4, params.durationMs / steps));
            const float dx = x2 - x1;
            const float dy = y2 - y1;
            const float len = std::hypot(dx, dy);
            const float perpX = (len > 1e-4f) ? (-dy / len) : 0.0f;
            const float perpY = (len > 1e-4f) ? (dx / len) : 1.0f;
            const float spacing = 0.025f;

            for (int f = 0; f < fingers; ++f) {
                const float offset = (float(f) - 0.5f * float(fingers - 1)) * spacing;
                const float fx = qBound(0.0f, x1 + perpX * offset, 1.0f);
                const float fy = qBound(0.0f, y1 + perpY * offset, 1.0f);
                LiSendTouchEvent(LI_TOUCH_EVENT_DOWN, (baseId + uint32_t(f)) % 16u, fx, fy, pressure, areaMaj, areaMin, rot);
            }
            QThread::msleep(16);
            for (int s = 1; s <= steps; ++s) {
                const float t = float(s) / float(steps);
                for (int f = 0; f < fingers; ++f) {
                    const float offset = (float(f) - 0.5f * float(fingers - 1)) * spacing;
                    const float fx = qBound(0.0f, x1 + dx * t + perpX * offset, 1.0f);
                    const float fy = qBound(0.0f, y1 + dy * t + perpY * offset, 1.0f);
                    LiSendTouchEvent(LI_TOUCH_EVENT_MOVE, (baseId + uint32_t(f)) % 16u, fx, fy, pressure, areaMaj, areaMin, rot);
                }
                QThread::msleep(stepDelay);
            }
            for (int f = 0; f < fingers; ++f) {
                const float offset = (float(f) - 0.5f * float(fingers - 1)) * spacing;
                const float fx = qBound(0.0f, x2 + perpX * offset, 1.0f);
                const float fy = qBound(0.0f, y2 + perpY * offset, 1.0f);
                LiSendTouchEvent(LI_TOUCH_EVENT_UP, (baseId + uint32_t(f)) % 16u, fx, fy, 0.0f, areaMaj, areaMin, rot);
            }
        } else if (params.action == QStringLiteral("pinch")) {
            float cx = 0.0f, cy = 0.0f;
            toNorm(params.point, &cx, &cy);
            markX = int(std::lround(cx * sw));
            markY = int(std::lround(cy * sh));
            const double refMin = double(std::min(params.point.coordWidth > 1 ? params.point.coordWidth : sw,
                                                  params.point.coordHeight > 1 ? params.point.coordHeight : sh));
            const auto normDist = [&](double d) -> float {
                const double v = (d > 1.0 && refMin > 1.0) ? (d / refMin) : d;
                return float(qBound(0.01, v, 0.95));
            };
            const float d0 = normDist(params.startDistance) * 0.5f;
            const float d1 = normDist(params.endDistance) * 0.5f;
            const int steps = qBound(2, params.steps, 60);
            const unsigned long stepDelay = static_cast<unsigned long>(std::max(4, params.durationMs / steps));
            const uint32_t idA = baseId;
            const uint32_t idB = (baseId + 1u) % 16u;

            LiSendTouchEvent(LI_TOUCH_EVENT_DOWN, idA, qBound(0.0f, cx - d0, 1.0f), cy, pressure, areaMaj, areaMin, rot);
            LiSendTouchEvent(LI_TOUCH_EVENT_DOWN, idB, qBound(0.0f, cx + d0, 1.0f), cy, pressure, areaMaj, areaMin, rot);
            QThread::msleep(16);
            for (int s = 1; s <= steps; ++s) {
                const float t = float(s) / float(steps);
                const float half = d0 + (d1 - d0) * t;
                LiSendTouchEvent(LI_TOUCH_EVENT_MOVE, idA, qBound(0.0f, cx - half, 1.0f), cy, pressure, areaMaj, areaMin, rot);
                LiSendTouchEvent(LI_TOUCH_EVENT_MOVE, idB, qBound(0.0f, cx + half, 1.0f), cy, pressure, areaMaj, areaMin, rot);
                QThread::msleep(stepDelay);
            }
            LiSendTouchEvent(LI_TOUCH_EVENT_UP, idA, qBound(0.0f, cx - d1, 1.0f), cy, 0.0f, areaMaj, areaMin, rot);
            LiSendTouchEvent(LI_TOUCH_EVENT_UP, idB, qBound(0.0f, cx + d1, 1.0f), cy, 0.0f, areaMaj, areaMin, rot);
        } else {
            uint8_t evType = LI_TOUCH_EVENT_DOWN;
            if (params.action == QStringLiteral("move")) evType = LI_TOUCH_EVENT_MOVE;
            else if (params.action == QStringLiteral("up")) evType = LI_TOUCH_EVENT_UP;
            else if (params.action == QStringLiteral("hover")) evType = LI_TOUCH_EVENT_HOVER;
            else if (params.action == QStringLiteral("hover_leave")) evType = LI_TOUCH_EVENT_HOVER_LEAVE;
            float nx = 0.0f, ny = 0.0f;
            toNorm(params.point, &nx, &ny);
            markX = int(std::lround(nx * sw));
            markY = int(std::lround(ny * sh));
            const float p = (evType == LI_TOUCH_EVENT_UP || evType == LI_TOUCH_EVENT_HOVER_LEAVE) ? 0.0f : pressure;
            LiSendTouchEvent(evType, baseId, nx, ny, p, areaMaj, areaMin, rot);
        }
    }

    markInputActivity(QStringLiteral("touch"), QStringLiteral("touch %1").arg(params.action),
                      markX, markY, markX2, markY2);
    return true;
}

bool LiveMcpBackend::pen(const PenParams& params, QString* error) {
    if (!ensureConnected(error)) return false;
    if ((LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) == 0) {
        if (error) *error = QStringLiteral("Remote host does not advertise native touch/pen input support (LI_FF_PEN_TOUCH_EVENTS).");
        return false;
    }

    const int sw = (m_Media && m_Media->streamWidth.load() > 0) ? m_Media->streamWidth.load() : std::max(1, m_LastW);
    const int sh = (m_Media && m_Media->streamHeight.load() > 0) ? m_Media->streamHeight.load() : std::max(1, m_LastH);
    const uint8_t tool = parsePenTool(params.tool);
    const auto toNorm = [&](const PenPoint& pt, float* nx, float* ny) {
        mapNormalizedCoordinates(pt.x, pt.y, params.coordWidth, params.coordHeight, sw, sh, nx, ny);
    };

    int markX = -1, markY = -1, markX2 = -1, markY2 = -1;
    {
        std::lock_guard<std::mutex> lock(m_InputMutex);
        if (params.action == QStringLiteral("cancel")) {
            LiSendPenEvent(LI_TOUCH_EVENT_CANCEL, tool, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
        } else if (params.action == QStringLiteral("button_only")) {
            LiSendPenEvent(LI_TOUCH_EVENT_BUTTON_ONLY, tool, params.buttons,
                           0.0f, 0.0f, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
        } else if (params.action == QStringLiteral("tap")) {
            float nx = 0.0f, ny = 0.0f;
            toNorm(params.point, &nx, &ny);
            markX = int(std::lround(nx * sw));
            markY = int(std::lround(ny * sh));
            LiSendPenEvent(LI_TOUCH_EVENT_HOVER, tool, params.buttons, nx, ny, 0.0f, 0.0f, 0.0f, params.point.rotation, params.point.tilt);
            QThread::msleep(10);
            LiSendPenEvent(LI_TOUCH_EVENT_DOWN, tool, params.buttons, nx, ny, params.point.pressure, 0.0f, 0.0f, params.point.rotation, params.point.tilt);
            QThread::msleep(25);
            LiSendPenEvent(LI_TOUCH_EVENT_UP, tool, params.buttons, nx, ny, 0.0f, 0.0f, 0.0f, params.point.rotation, params.point.tilt);
            QThread::msleep(10);
            LiSendPenEvent(LI_TOUCH_EVENT_HOVER_LEAVE, tool, 0, nx, ny, 0.0f, 0.0f, 0.0f, LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
        } else if (params.action == QStringLiteral("stroke")) {
            std::vector<PenPoint> samples;
            if (params.points.size() == 2) {
                const PenPoint& a = params.points.at(0);
                const PenPoint& b = params.points.at(1);
                const int steps = qBound(2, params.steps, 80);
                samples.reserve(size_t(steps) + 1u);
                for (int i = 0; i <= steps; ++i) {
                    const double t = double(i) / double(steps);
                    PenPoint p;
                    p.x = a.x + (b.x - a.x) * t;
                    p.y = a.y + (b.y - a.y) * t;
                    p.pressure = float(a.pressure + (b.pressure - a.pressure) * t);
                    p.tilt = (a.tilt != LI_TILT_UNKNOWN && b.tilt != LI_TILT_UNKNOWN)
                        ? uint8_t(std::lround(a.tilt + (b.tilt - a.tilt) * t)) : a.tilt;
                    p.rotation = (a.rotation != LI_ROT_UNKNOWN && b.rotation != LI_ROT_UNKNOWN)
                        ? uint16_t(std::lround(a.rotation + (b.rotation - a.rotation) * t)) : a.rotation;
                    samples.push_back(p);
                }
            } else {
                samples = params.points;
            }
            if (samples.size() >= 2) {
                float sx = 0.0f, sy = 0.0f, ex = 0.0f, ey = 0.0f;
                toNorm(samples.front(), &sx, &sy);
                toNorm(samples.back(), &ex, &ey);
                markX = int(std::lround(sx * sw));
                markY = int(std::lround(sy * sh));
                markX2 = int(std::lround(ex * sw));
                markY2 = int(std::lround(ey * sh));
                const unsigned long stepDelay = static_cast<unsigned long>(
                    std::max(3, params.durationMs / int(samples.size() - 1)));

                LiSendPenEvent(LI_TOUCH_EVENT_HOVER, tool, params.buttons, sx, sy, 0.0f, 0.0f, 0.0f,
                               samples.front().rotation, samples.front().tilt);
                QThread::msleep(10);
                LiSendPenEvent(LI_TOUCH_EVENT_DOWN, tool, params.buttons, sx, sy, samples.front().pressure, 0.0f, 0.0f,
                               samples.front().rotation, samples.front().tilt);
                QThread::msleep(stepDelay);
                for (size_t i = 1; i < samples.size(); ++i) {
                    float nx = 0.0f, ny = 0.0f;
                    toNorm(samples[i], &nx, &ny);
                    LiSendPenEvent(LI_TOUCH_EVENT_MOVE, tool, params.buttons, nx, ny, samples[i].pressure, 0.0f, 0.0f,
                                   samples[i].rotation, samples[i].tilt);
                    QThread::msleep(stepDelay);
                }
                LiSendPenEvent(LI_TOUCH_EVENT_UP, tool, params.buttons, ex, ey, 0.0f, 0.0f, 0.0f,
                               samples.back().rotation, samples.back().tilt);
                QThread::msleep(10);
                LiSendPenEvent(LI_TOUCH_EVENT_HOVER_LEAVE, tool, 0, ex, ey, 0.0f, 0.0f, 0.0f,
                               LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
            }
        } else {
            uint8_t evType = LI_TOUCH_EVENT_DOWN;
            if (params.action == QStringLiteral("hover")) evType = LI_TOUCH_EVENT_HOVER;
            else if (params.action == QStringLiteral("move")) evType = LI_TOUCH_EVENT_MOVE;
            else if (params.action == QStringLiteral("up")) evType = LI_TOUCH_EVENT_UP;
            else if (params.action == QStringLiteral("hover_leave")) evType = LI_TOUCH_EVENT_HOVER_LEAVE;
            float nx = 0.0f, ny = 0.0f;
            toNorm(params.point, &nx, &ny);
            markX = int(std::lround(nx * sw));
            markY = int(std::lround(ny * sh));
            const float p = (evType == LI_TOUCH_EVENT_DOWN || evType == LI_TOUCH_EVENT_MOVE) ? params.point.pressure : 0.0f;
            LiSendPenEvent(evType, tool, params.buttons, nx, ny, p, 0.0f, 0.0f, params.point.rotation, params.point.tilt);
        }
    }

    markInputActivity(QStringLiteral("pen"), QStringLiteral("pen %1 (%2)").arg(params.action, params.tool),
                      markX, markY, markX2, markY2);
    return true;
}

bool LiveMcpBackend::ensureClipboard(QString* error) {
    if (!ensureConnected(error)) return false;
    if (m_Host.bindingCertPem.isEmpty()) {
        if (error) *error = QStringLiteral("Clipboard channel requires a DeskPort binding certificate.");
        return false;
    }
    if (!m_Clipboard || !m_Clipboard->error().isEmpty()) {
        m_Clipboard.reset(new ClipboardChannel(
            m_Host.address, m_Host.bindingPort, QSslCertificate(m_Host.bindingCertPem),
            m_ClientCert, m_ClientKey, false /* nativeSharing */));
        m_ClipSeq = 0;
        m_ClipRev = 0;
    }
    QElapsedTimer deadline;
    deadline.start();
    while (!m_Clipboard->ready() && m_Clipboard->error().isEmpty() && deadline.elapsed() < 3500) {
        QThread::msleep(25);
    }
    if (!m_Clipboard->ready()) {
        if (error) {
            const QString ce = m_Clipboard->error();
            *error = ce.isEmpty() ? QStringLiteral("Timed out connecting to remote DeskPort clipboard channel.") : ce;
        }
        return false;
    }
    return true;
}

bool LiveMcpBackend::clipboardGet(QString* outText, QString* error) {
    if (!ensureClipboard(error)) return false;
    const int targetSeq = ++m_ClipSeq;
    const QJsonObject req{
        {QStringLiteral("type"), QStringLiteral("clipboard-poll")},
        {QStringLiteral("seq"), targetSeq},
        {QStringLiteral("rev"), 0},
    };
    if (!m_Clipboard->submit(req)) {
        if (error) *error = QStringLiteral("Could not submit remote clipboard read request.");
        return false;
    }
    QJsonObject reply;
    QElapsedTimer deadline;
    deadline.start();
    while (m_Clipboard->error().isEmpty() && deadline.elapsed() < 4000) {
        QJsonObject candidate;
        if (m_Clipboard->take(candidate)) {
            if (!candidate.contains(QStringLiteral("seq")) || candidate.value(QStringLiteral("seq")).toInt() == targetSeq) {
                reply = candidate;
                break;
            }
            continue;
        }
        QThread::msleep(20);
    }
    if (reply.isEmpty()) {
        if (error) *error = QStringLiteral("Timed out waiting for remote clipboard contents.");
        return false;
    }
    m_ClipRev = reply.value(QStringLiteral("rev")).toInt(m_ClipRev);
    if (reply.contains(QStringLiteral("error"))) {
        if (error) *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    QString decoded;
    if (reply.contains(QStringLiteral("text")) &&
        !DeskPortClipboard::decode(reply.value(QStringLiteral("text")), decoded, m_Clipboard->maxText())) {
        if (error) *error = QStringLiteral("Remote host returned invalid clipboard payload.");
        return false;
    }
    if (outText) *outText = decoded;
    return true;
}

bool LiveMcpBackend::clipboardSet(const QString& text, QString* error) {
    if (!ensureClipboard(error)) return false;
    QString encoded;
    if (!DeskPortClipboard::encode(text, encoded, m_Clipboard->maxText())) {
        if (error) *error = QStringLiteral("Clipboard text exceeds remote host limit or contains NUL bytes.");
        return false;
    }
    const int targetSeq = ++m_ClipSeq;
    const QJsonObject req{
        {QStringLiteral("type"), QStringLiteral("clipboard-poll")},
        {QStringLiteral("seq"), targetSeq},
        {QStringLiteral("rev"), m_ClipRev},
        {QStringLiteral("text"), encoded},
    };
    if (!m_Clipboard->submit(req)) {
        if (error) *error = QStringLiteral("Could not submit remote clipboard write request.");
        return false;
    }
    QJsonObject reply;
    QElapsedTimer deadline;
    deadline.start();
    while (m_Clipboard->error().isEmpty() && deadline.elapsed() < 4000) {
        QJsonObject candidate;
        if (m_Clipboard->take(candidate)) {
            if (!candidate.contains(QStringLiteral("seq")) || candidate.value(QStringLiteral("seq")).toInt() == targetSeq) {
                reply = candidate;
                break;
            }
            continue;
        }
        QThread::msleep(20);
    }
    if (reply.isEmpty()) {
        if (error) *error = QStringLiteral("Timed out waiting for remote clipboard confirmation.");
        return false;
    }
    m_ClipRev = reply.value(QStringLiteral("rev")).toInt(m_ClipRev);
    if (reply.contains(QStringLiteral("error"))) {
        if (error) *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    return true;
}

} // namespace DeskPortMcp
