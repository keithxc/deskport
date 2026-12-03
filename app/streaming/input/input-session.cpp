#include "input.h"
#include "inputrelease.h"
#include "streaming/canvasbridge.h"
#include "streaming/session.h"

#include <Limelight.h>
#include <SDL.h>

void SdlInputHandler::cancelTouchInput()
{
    const bool nativePenTouch = m_RemoteInputEnabled && (LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS);
    if (nativePenTouch) {
        if (!m_CanvasFingers.isEmpty() && m_AbsoluteTouchMode) {
            LiSendTouchEvent(LI_TOUCH_EVENT_CANCEL_ALL, 0, 0, 0, 0, 0, 0, LI_ROT_UNKNOWN);
        }
        if (m_CanvasPenActive) {
            LiSendPenEvent(LI_TOUCH_EVENT_CANCEL, LI_TOOL_TYPE_UNKNOWN, 0, 0, 0, 0, 0, 0, LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
        }
    }
    const bool emulatedTouchTimers = m_DragButton || m_LongPressTimer || m_LeftButtonReleaseTimer || m_RightButtonReleaseTimer;
    if (emulatedTouchTimers) {
        SDL_RemoveTimer(m_LongPressTimer); SDL_RemoveTimer(m_DragTimer);
        SDL_RemoveTimer(m_LeftButtonReleaseTimer); SDL_RemoveTimer(m_RightButtonReleaseTimer);
        m_LongPressTimer = m_DragTimer = m_LeftButtonReleaseTimer = m_RightButtonReleaseTimer = 0;
    }
    if (m_RemoteInputEnabled && (m_EmulatedTouchActive || emulatedTouchTimers)) {
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_LEFT);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_RIGHT);
    }
    if (m_RemoteInputEnabled && m_EmulatedPenButton) {
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, m_EmulatedPenButton);
    }
    m_CanvasFingers.clear(); m_NumFingersDown = 0; m_DragButton = 0;
    m_EmulatedTouchActive = false;
    m_CanvasPenActive = false; m_CanvasPenDown = false; m_EmulatedPenButton = 0;
    SDL_zero(m_TouchDownEvent); SDL_zero(m_LastTouchDownEvent); SDL_zero(m_LastTouchUpEvent);
}

void SdlInputHandler::releaseRemoteInput(bool cancelText)
{
    if (CanvasBridge::owns(m_Window)) {
        cancelTouchInput();
    }
    if (cancelText) m_LocalTextInput.setActive(false);
    raiseAllKeys();
    for (int button : m_ButtonsDown) LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, button);
    m_ButtonsDown.clear();
    SDL_CaptureMouse(SDL_FALSE);
    m_PendingMouseButtonsAllUpOnVideoRegionLeave = false;
}

void SdlInputHandler::suspendInput()
{
    m_InputTimerGate.suspend();
    for (auto timer : {m_LongPressTimer, m_LeftButtonReleaseTimer, m_RightButtonReleaseTimer, m_DragTimer})
        if (timer) SDL_RemoveTimer(timer);
    m_LongPressTimer = m_LeftButtonReleaseTimer = m_RightButtonReleaseTimer = m_DragTimer = 0;
    setCaptureActive(false);
    if (m_RemoteInputEnabled) {
        // Touch and controller mouse emulation also send buttons outside the
        // keyboard/mouse pressed-state sets. Release those after fencing timers.
        for (int button : {BUTTON_LEFT, BUTTON_RIGHT, BUTTON_MIDDLE, BUTTON_X1, BUTTON_X2})
            LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, button);
        if (LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) {
            LiSendTouchEvent(LI_TOUCH_EVENT_CANCEL_ALL, 0, 0, 0, 0, 0, 0, LI_ROT_UNKNOWN);
            LiSendPenEvent(LI_TOUCH_EVENT_CANCEL, LI_TOOL_TYPE_UNKNOWN, 0, 0, 0, 0, 0, 0, LI_ROT_UNKNOWN, LI_TILT_UNKNOWN);
        }
    }
    SDL_zero(m_LastTouchDownEvent); SDL_zero(m_LastTouchUpEvent); SDL_zero(m_TouchDownEvent);
    m_CanvasFingers.clear();
    m_NumFingersDown = 0; m_DragButton = 0;
    m_EmulatedTouchActive = false;
    m_CanvasPenActive = false; m_CanvasPenDown = false; m_EmulatedPenButton = 0;
    const int stopped = releaseGamepadInput(m_GamepadState, m_GamepadMask, m_RemoteInputEnabled);
    for (int i = 0; i < stopped; ++i) if (auto session = Session::get()) session->notifyMouseEmulationMode(false);
}

void SdlInputHandler::handleTouchFingerEvent(SDL_TouchFingerEvent* event)
{
    if (event->touchId == CanvasBridge::SyntheticTouchId) {
        if (!m_RemoteInputEnabled) return;
        if (event->type == SDL_FINGERDOWN) {
            if (m_CanvasFingers.contains(event->fingerId) || m_CanvasFingers.size() >= MAX_CANVAS_FINGERS) return;
            m_CanvasFingers.insert(event->fingerId);
        } else if (!m_CanvasFingers.contains(event->fingerId)) return;
        if (event->type == SDL_FINGERUP) m_CanvasFingers.remove(event->fingerId);
        m_NumFingersDown = m_CanvasFingers.size();
        if (m_AbsoluteTouchMode) handleAbsoluteFingerEvent(event);
        else handleRelativeFingerEvent(event);
        return;
    }
#if SDL_VERSION_ATLEAST(2, 0, 10)
    if (SDL_GetTouchDeviceType(event->touchId) != SDL_TOUCH_DEVICE_DIRECT) {
        // Ignore anything that isn't a touchscreen. We may get callbacks
        // for trackpads, but we want to handle those in the mouse path.
        return;
    }
#elif defined(Q_OS_DARWIN)
    // SDL2 sends touch events from trackpads by default on
    // macOS. This totally screws our actual mouse handling,
    // so we must explicitly ignore touch events on macOS
    // until SDL 2.0.10 where we have SDL_GetTouchDeviceType()
    // to tell them apart.
    return;
#endif

    if (m_AbsoluteTouchMode) {
        handleAbsoluteFingerEvent(event);
    }
    else {
        handleRelativeFingerEvent(event);
    }
}
