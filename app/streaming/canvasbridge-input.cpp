// CanvasBridge input queueing, coalescing, envelope decoding and SDL dispatch.
// Keep this file free of Limelight.h so standalone canvas harnesses compile
// without moonlight-common-c.
#include "canvasbridge-internal.h"
#include <QByteArray>
#include <QMutexLocker>
#include <QString>
#include <cmath>
#include <cstdint>

namespace {
using namespace CanvasBridgeDetail;

float boundedUnit(const QJsonObject& object, const char* key, float fallback = 0.0f) {
    if (!object.contains(key)) return fallback;
    const auto value = object.value(key).toDouble(-1.0);
    return std::isfinite(value) && value >= 0.0 && value <= 1.0 ? float(value) : fallback;
}

uint16_t boundedRotation(const QJsonObject& object) {
    if (!object.contains("rotation")) return CanvasBridge::PenEvent::RotationUnknown;
    const auto value = object.value("rotation").toDouble(-1.0);
    if (!std::isfinite(value)) return CanvasBridge::PenEvent::RotationUnknown;
    const int degrees = int(std::lround(value));
    if (degrees == int(CanvasBridge::PenEvent::RotationUnknown)) return CanvasBridge::PenEvent::RotationUnknown;
    if (degrees < 0 || degrees > 359) return CanvasBridge::PenEvent::RotationUnknown;
    return uint16_t(degrees);
}

uint8_t boundedTilt(const QJsonObject& object) {
    if (!object.contains("tilt")) return CanvasBridge::PenEvent::TiltUnknown;
    const auto value = object.value("tilt").toDouble(-1.0);
    if (!std::isfinite(value)) return CanvasBridge::PenEvent::TiltUnknown;
    const int degrees = int(std::lround(value));
    if (degrees == int(CanvasBridge::PenEvent::TiltUnknown)) return CanvasBridge::PenEvent::TiltUnknown;
    if (degrees < 0 || degrees > 90) return CanvasBridge::PenEvent::TiltUnknown;
    return uint8_t(degrees);
}
}

void CanvasBridge::inputEnabled(bool enabled) {
    bool notify = false;
    {
        QMutexLocker lock(&stateMutex);
        if (enabled && wanted) acceptsInput = true;
        else notify = disableInput();
    }
    if (notify) wakeSdl();
}

void CanvasBridge::input(const QJsonObject& event) {
    if (!enabled()) return;
    bool notify = false;
    {
        QMutexLocker lock(&stateMutex);
        // Check admission under the same lock as disable/clear. An input
        // producer that raced a disable must not refill the cleared queue.
        if (!wanted || !acceptsInput || overflowPaused || !viewport["visible"].toBool() || !viewport["focused"].toBool()) return;
        const auto eventType = event.value("type").toString();
        if (eventType == "motion") {
            const int x = bounded(event, "x", MaxWidth), y = bounded(event, "y", MaxHeight);
            if (x >= 0 && y >= 0) {
                viewport["x"] = x;
                viewport["y"] = y;
                if (!pendingInput.isEmpty() && pendingInput.back().value("type").toString() == "motion") {
                    auto& tail = pendingInput.back();
                    tail["x"] = x;
                    tail["y"] = y;
                    tail["dx"] = qBound(-32767, tail.value("dx").toInt() + event.value("dx").toInt(), 32767);
                    tail["dy"] = qBound(-32767, tail.value("dy").toInt() + event.value("dy").toInt(), 32767);
                    notify = true;
                }
            }
        } else if (eventType == "wheel") {
            const double x = event.value("x").toDouble(), y = event.value("y").toDouble();
            if (!std::isfinite(x) || !std::isfinite(y) || (x == 0.0 && y == 0.0)) return;
            if (!pendingInput.isEmpty() && pendingInput.back().value("type").toString() == "wheel") {
                auto& tail = pendingInput.back();
                tail["x"] = qBound(-120.0, tail.value("x").toDouble() + x, 120.0);
                tail["y"] = qBound(-120.0, tail.value("y").toDouble() + y, 120.0);
                notify = true;
            }
        } else if (eventType == "touch") {
            const int finger = bounded(event, "id", 65535);
            const auto x = event.value("x").toDouble(-1), y = event.value("y").toDouble(-1);
            const auto dx = event.value("dx").toDouble(), dy = event.value("dy").toDouble();
            const auto pressure = event.value("pressure").toDouble(1);
            if (finger < 0 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(dx) || !std::isfinite(dy) ||
                !std::isfinite(pressure) || x < 0 || x > 1 || y < 0 || y > 1 ||
                dx < -1 || dx > 1 || dy < -1 || dy > 1 || pressure < 0 || pressure > 1) return;
            if (event.value("phase").toString() == "move") {
                for (qsizetype idx = pendingInput.size() - 1; idx >= 0; --idx) {
                    auto& candidate = pendingInput[idx];
                    if (candidate.value("type").toString() != "touch" ||
                        candidate.value("phase").toString() != "move") break;
                    if (candidate.value("id").toInt(-1) != finger) continue;
                    candidate["x"] = x;
                    candidate["y"] = y;
                    candidate["dx"] = qBound(-1.0, candidate.value("dx").toDouble() + dx, 1.0);
                    candidate["dy"] = qBound(-1.0, candidate.value("dy").toDouble() + dy, 1.0);
                    candidate["pressure"] = pressure;
                    if (event.contains("major")) candidate["major"] = event.value("major");
                    if (event.contains("minor")) candidate["minor"] = event.value("minor");
                    if (event.contains("rotation")) candidate["rotation"] = event.value("rotation");
                    notify = true;
                    break;
                }
            }
        } else if (eventType == "pen") {
            const auto phase = event.value("phase").toString();
            const auto x = event.value("x").toDouble(-1), y = event.value("y").toDouble(-1);
            const auto pressure = event.value("pressure").toDouble(0);
            const int buttons = bounded(event, "buttons", 7);
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(pressure) ||
                x < 0 || x > 1 || y < 0 || y > 1 || pressure < 0 || pressure > 1 || buttons < 0) return;
            if ((phase == "move" || phase == "hover") && !pendingInput.isEmpty() &&
                pendingInput.back().value("type").toString() == "pen" &&
                pendingInput.back().value("phase").toString() == phase &&
                pendingInput.back().value("tool").toString() == event.value("tool").toString() &&
                pendingInput.back().value("buttons").toInt(-1) == buttons) {
                pendingInput.back() = event;
                notify = true;
            }
        }
        if (!notify) {
            if (pendingInput.size() >= 256) {
                // Never replay a backlog after the user has released control.
                pendingInput.clear(); overflowPaused = true;
                releaseInput();
                if (details.value("grab") != QJsonValue(false)) { details["grab"] = false; descriptionChanged(); }
                notify = true;
            } else {
                pendingInput.enqueue(event);
                notify = true;
            }
        }
    }
    if (notify) wakeSdl();
}

bool CanvasBridge::decodeTextEvent(SDL_Event& event) {
    if (event.type != SDL_USEREVENT || event.user.code != CanvasTextCode) return false;
    SDL_Event text{};
    text.type = SDL_TEXTINPUT;
    text.text.windowID = event.user.windowID;
    text.text.timestamp = event.user.timestamp;
    SDL_memcpy(text.text.text, &event.user.data1, TextPayloadSize);
    text.text.text[TextPayloadSize - 1] = '\0';
    event = text;
    return true;
}

bool CanvasBridge::decodeWheelEvent(SDL_Event& event) {
    if (event.type != SDL_USEREVENT || event.user.code != CanvasWheelCode) return false;
    float preciseX = 0.0f, preciseY = 0.0f;
    SDL_memcpy(&preciseX, &event.user.data1, sizeof(preciseX));
    SDL_memcpy(&preciseY, &event.user.data2, sizeof(preciseY));
    SDL_Event wheel{};
    wheel.type = SDL_MOUSEWHEEL;
    wheel.wheel.windowID = event.user.windowID;
    wheel.wheel.timestamp = event.user.timestamp;
    wheel.wheel.x = qBound(-120, int(std::trunc(preciseX)), 120);
    wheel.wheel.y = qBound(-120, int(std::trunc(preciseY)), 120);
    wheel.wheel.preciseX = preciseX;
    wheel.wheel.preciseY = preciseY;
    event = wheel;
    return true;
}

bool CanvasBridge::decodePenEvent(const SDL_Event& event, PenEvent& out) {
    if (event.type != SDL_USEREVENT || event.user.code != CanvasPenCode) return false;
    uint32_t seq = 0, slot = 0;
    SDL_memcpy(&seq, &event.user.data1, sizeof(seq));
    SDL_memcpy(&slot, &event.user.data2, sizeof(slot));
    if (!seq || slot >= PenRingSize) return false;
    QMutexLocker lock(&stateMutex);
    if (penRing[slot].seq != seq) return false;
    out = penRing[slot].data;
    return true;
}

CanvasBridge::TouchGeometry CanvasBridge::touchGeometry(SDL_FingerID fingerId) {
    const auto slot = fingerId - 1;
    if (slot < 0 || size_t(slot) >= MaxTouchSlots) return {};
    QMutexLocker lock(&stateMutex);
    return touchMeta[size_t(slot)];
}

bool CanvasBridge::isTouchCancel(const SDL_Event& event) {
    return event.type == SDL_USEREVENT && event.user.code == CanvasTouchCancelCode;
}

void CanvasBridgeDetail::dispatchInputBatch(SDL_Window* window, const QQueue<QJsonObject>& input, quint64 generation) {
    for (const auto& value : input) {
        // A disable/focus loss after the snapshot must also invalidate this
        // batch, even if input has already been enabled again on another thread.
        if (generation != inputGeneration.load(std::memory_order_acquire)) return;
        SDL_Event event{};
        const auto type = value["type"].toString();
        if (type == "key") {
            const int scan = bounded(value, "scan", SDL_NUM_SCANCODES - 1);
            const int symbol = bounded(value, "symbol", SDLK_SCANCODE_MASK + SDL_NUM_SCANCODES);
            const int modifiers = bounded(value, "modifiers", 65535);
            if (scan < 0 || symbol < 0 || modifiers < 0) continue;
            event.type = value["down"].toBool() ? SDL_KEYDOWN : SDL_KEYUP;
            event.key.windowID = SDL_GetWindowID(window); event.key.state = value["down"].toBool() ? SDL_PRESSED : SDL_RELEASED;
            event.key.repeat = value["repeat"].toBool(); event.key.keysym.scancode = SDL_Scancode(scan);
            event.key.keysym.sym = symbol; event.key.keysym.mod = modifiers;
        } else if (type == "motion" || type == "button") {
            const int x = bounded(value, "x", MaxWidth), y = bounded(value, "y", MaxHeight);
            if (x < 0 || y < 0) continue;
            if (type == "motion") {
                event.type = SDL_MOUSEMOTION; event.motion.windowID = SDL_GetWindowID(window);
                event.motion.x = x; event.motion.y = y;
                event.motion.xrel = qBound(-32767, value["dx"].toInt(), 32767);
                event.motion.yrel = qBound(-32767, value["dy"].toInt(), 32767);
            } else {
                const int button = bounded(value, "button", 5); if (button < 1) continue;
                event.type = value["down"].toBool() ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
                event.button.windowID = SDL_GetWindowID(window); event.button.button = button;
                event.button.state = value["down"].toBool() ? SDL_PRESSED : SDL_RELEASED;
                event.button.x = x; event.button.y = y;
            }
        } else if (type == "touch") {
            const int finger = bounded(value, "id", 65535);
            const auto x = value.value("x").toDouble(-1), y = value.value("y").toDouble(-1);
            const auto dx = value.value("dx").toDouble(), dy = value.value("dy").toDouble();
            const auto pressure = value.value("pressure").toDouble(1);
            const auto phase = value.value("phase").toString();
            if (finger < 0 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(dx) || !std::isfinite(dy) ||
                !std::isfinite(pressure) || x < 0 || x > 1 || y < 0 || y > 1 ||
                dx < -1 || dx > 1 || dy < -1 || dy > 1 || pressure < 0 || pressure > 1) continue;
            if (phase == "down") event.type = SDL_FINGERDOWN;
            else if (phase == "move") event.type = SDL_FINGERMOTION;
            else if (phase == "up") event.type = SDL_FINGERUP;
            else continue;
            if (phase != "up" && size_t(finger) < MaxTouchSlots) {
                QMutexLocker lock(&stateMutex);
                touchMeta[size_t(finger)] = {boundedUnit(value, "major"), boundedUnit(value, "minor"), boundedRotation(value)};
            }
            event.tfinger.touchId = CanvasBridge::SyntheticTouchId; event.tfinger.fingerId = finger + 1;
            event.tfinger.timestamp = SDL_GetTicks();
            event.tfinger.x = float(x); event.tfinger.y = float(y);
            event.tfinger.dx = float(dx); event.tfinger.dy = float(dy); event.tfinger.pressure = float(pressure);
            event.tfinger.windowID = SDL_GetWindowID(window);
        } else if (type == "touch-cancel") {
            { QMutexLocker lock(&stateMutex); clearTouchGeometryLocked(); }
            event.type = SDL_USEREVENT; event.user.code = CanvasTouchCancelCode;
            event.user.windowID = SDL_GetWindowID(window);
        } else if (type == "pen") {
            const auto phase = value.value("phase").toString();
            const auto x = value.value("x").toDouble(-1), y = value.value("y").toDouble(-1);
            const auto pressure = value.value("pressure").toDouble(0);
            const int buttons = bounded(value, "buttons", 7);
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(pressure) ||
                x < 0 || x > 1 || y < 0 || y > 1 || pressure < 0 || pressure > 1 || buttons < 0) continue;
            CanvasBridge::PenEvent pen{};
            if (phase == "down") pen.eventType = CanvasBridge::PenEvent::Down;
            else if (phase == "move") pen.eventType = CanvasBridge::PenEvent::Move;
            else if (phase == "up") pen.eventType = CanvasBridge::PenEvent::Up;
            else if (phase == "hover") pen.eventType = CanvasBridge::PenEvent::Hover;
            else if (phase == "hover-leave") pen.eventType = CanvasBridge::PenEvent::HoverLeave;
            else if (phase == "cancel") pen.eventType = CanvasBridge::PenEvent::Cancel;
            else continue;
            const auto tool = value.value("tool").toString();
            if (tool == "pen") pen.toolType = CanvasBridge::PenEvent::ToolPen;
            else if (tool == "eraser") pen.toolType = CanvasBridge::PenEvent::ToolEraser;
            else pen.toolType = CanvasBridge::PenEvent::ToolUnknown;
            pen.buttons = uint8_t(buttons);
            pen.x = float(x); pen.y = float(y);
            pen.pressureOrDistance = float(pressure);
            pen.areaMajor = boundedUnit(value, "major");
            pen.areaMinor = boundedUnit(value, "minor");
            pen.rotation = boundedRotation(value);
            pen.tilt = boundedTilt(value);
            uint32_t seq = 0, slot = 0;
            {
                QMutexLocker lock(&stateMutex);
                if (++nextPenSeq == 0) ++nextPenSeq;
                seq = nextPenSeq;
                slot = seq % uint32_t(PenRingSize);
                penRing[slot] = {seq, pen};
            }
            event.type = SDL_USEREVENT; event.user.code = CanvasPenCode;
            event.user.windowID = SDL_GetWindowID(window); event.user.timestamp = SDL_GetTicks();
            SDL_memcpy(&event.user.data1, &seq, sizeof(seq));
            SDL_memcpy(&event.user.data2, &slot, sizeof(slot));
        } else if (type == "text") {
            const auto text = value["text"].toString();
            if (text.size() > 4096) continue;
            QByteArray chunk;
            const auto flush = [&] {
                if (chunk.isEmpty()) return;
                if (generation != inputGeneration.load(std::memory_order_acquire)) { chunk.clear(); return; }
                // sdl2-compat 2.32.68 rejects pushed SDL_TEXTINPUT events and
                // forwards a null event to SDL3. Carry owned inline bytes in a
                // user event instead; no allocation can leak on queue flushes.
                SDL_Event commit{}; commit.type = SDL_USEREVENT;
                commit.user.code = CanvasTextCode;
                commit.user.windowID = SDL_GetWindowID(window); commit.user.timestamp = SDL_GetTicks();
                SDL_memcpy(&commit.user.data1, chunk.constData(), size_t(chunk.size()));
                SDL_PushEvent(&commit); chunk.clear();
            };
            for (char32_t scalar : text.toUcs4()) {
                const auto encoded = QString::fromUcs4(&scalar, 1).toUtf8();
                if (size_t(chunk.size() + encoded.size()) >= TextPayloadSize) flush();
                chunk += encoded;
            }
            flush(); continue;
        } else if (type == "wheel") {
            const double rawX = value.value("x").toDouble(), rawY = value.value("y").toDouble();
            if (!std::isfinite(rawX) || !std::isfinite(rawY)) continue;
            const float preciseX = float(qBound(-120.0, rawX, 120.0));
            const float preciseY = float(qBound(-120.0, rawY, 120.0));
            if (preciseX == 0.0f && preciseY == 0.0f) continue;
            // sdl2-compat 2.32.68 ignores preciseX/preciseY in Event2to3 when
            // pushing SDL_MOUSEWHEEL, dropping fractional touchpad deltas.
            // Carry both floats inline in a user event and restore on poll.
            event.type = SDL_USEREVENT; event.user.code = CanvasWheelCode;
            event.user.windowID = SDL_GetWindowID(window); event.user.timestamp = SDL_GetTicks();
            SDL_memcpy(&event.user.data1, &preciseX, sizeof(preciseX));
            SDL_memcpy(&event.user.data2, &preciseY, sizeof(preciseY));
        } else continue;
        SDL_PushEvent(&event);
    }
}
