#include "input.h"
#include "streaming/canvasbridge.h"

#include <Limelight.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include "streaming/streamutils.h"

#include <QtMath>

static_assert(CanvasBridge::PenEvent::Hover == LI_TOUCH_EVENT_HOVER);
static_assert(CanvasBridge::PenEvent::Down == LI_TOUCH_EVENT_DOWN);
static_assert(CanvasBridge::PenEvent::Up == LI_TOUCH_EVENT_UP);
static_assert(CanvasBridge::PenEvent::Move == LI_TOUCH_EVENT_MOVE);
static_assert(CanvasBridge::PenEvent::Cancel == LI_TOUCH_EVENT_CANCEL);
static_assert(CanvasBridge::PenEvent::HoverLeave == LI_TOUCH_EVENT_HOVER_LEAVE);
static_assert(CanvasBridge::PenEvent::ToolUnknown == LI_TOOL_TYPE_UNKNOWN);
static_assert(CanvasBridge::PenEvent::ToolPen == LI_TOOL_TYPE_PEN);
static_assert(CanvasBridge::PenEvent::ToolEraser == LI_TOOL_TYPE_ERASER);
static_assert(CanvasBridge::PenEvent::RotationUnknown == LI_ROT_UNKNOWN);
static_assert(CanvasBridge::PenEvent::TiltUnknown == LI_TILT_UNKNOWN);

// How long the fingers must be stationary to start a right click
#define LONG_PRESS_ACTIVATION_DELAY 650

// How far the finger can move before it cancels a right click
#define LONG_PRESS_ACTIVATION_DELTA 0.01f

// How long the double tap deadzone stays in effect between touch up and touch down
#define DOUBLE_TAP_DEAD_ZONE_DELAY 250

// How far the finger can move before it can override the double tap deadzone
#define DOUBLE_TAP_DEAD_ZONE_DELTA 0.025f

Uint32 SdlInputHandler::longPressTimerCallback(Uint32, void* param)
{
    InputTimerGate::dispatch(param, [](void*, unsigned) {
        // Raise the left click and start a right click
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_LEFT);
        LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, BUTTON_RIGHT);
    });
    return 0;
}

void SdlInputHandler::disableTouchFeedback()
{
    SDL_SysWMinfo info;

    SDL_VERSION(&info.version);
    SDL_GetWindowWMInfo(m_Window, &info);

#ifdef Q_OS_WIN32
    if (info.subsystem == SDL_SYSWM_WINDOWS) {
        auto fnSetWindowFeedbackSetting = (decltype(SetWindowFeedbackSetting)*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowFeedbackSetting");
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
                fnSetWindowFeedbackSetting(info.info.win.window, ft, 0, sizeof(val), &val);
            }
        }
    }
#endif
}

void SdlInputHandler::handleAbsoluteFingerEvent(SDL_TouchFingerEvent* event)
{
    SDL_Rect src, dst;
    int windowWidth, windowHeight;

    SDL_GetWindowSize(m_Window, &windowWidth, &windowHeight);
    if (windowWidth <= 0 || windowHeight <= 0) {
        return;
    }

    src.x = src.y = 0;
    src.w = m_StreamWidth;
    src.h = m_StreamHeight;

    dst.x = dst.y = 0;
    dst.w = windowWidth;
    dst.h = windowHeight;

    // Scale window-relative events to be video-relative and clamp to video region
    StreamUtils::scaleSourceToDestinationSurface(&src, &dst);
    if (dst.w <= 0 || dst.h <= 0) {
        return;
    }
    const float vidrelx = qBound(0.0f, event->x * float(windowWidth) - float(dst.x), float(dst.w));
    const float vidrely = qBound(0.0f, event->y * float(windowHeight) - float(dst.y), float(dst.h));

    uint8_t eventType;
    switch (event->type) {
    case SDL_FINGERDOWN:
        eventType = LI_TOUCH_EVENT_DOWN;
        break;
    case SDL_FINGERMOTION:
        eventType = LI_TOUCH_EVENT_MOVE;
        break;
    case SDL_FINGERUP:
        eventType = LI_TOUCH_EVENT_UP;
        break;
    default:
        return;
    }

    uint32_t pointerId;

    // If the pointer ID is larger than we can fit, just CRC it and use that as the ID.
    if ((uint64_t)event->fingerId > UINT32_MAX) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        QByteArrayView bav((char*)&event->fingerId, sizeof(event->fingerId));
        pointerId = qChecksum(bav);
#else
        pointerId = qChecksum((char*)&event->fingerId, sizeof(event->fingerId));
#endif
    }
    else {
        pointerId = (uint32_t)event->fingerId;
    }

    // Try to send it as a native pen/touch event, otherwise fall back to our touch emulation
    if (LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) {
        float areaMajor = 0.0f;
        float areaMinor = 0.0f;
        uint16_t rotation = LI_ROT_UNKNOWN;
        if (event->touchId == CanvasBridge::SyntheticTouchId) {
            const auto geometry = CanvasBridge::touchGeometry(event->fingerId);
            const float areaScale = qMax(float(windowWidth) / float(dst.w), float(windowHeight) / float(dst.h));
            areaMajor = qBound(0.0f, geometry.areaMajor * areaScale, 1.0f);
            areaMinor = qBound(0.0f, geometry.areaMinor * areaScale, 1.0f);
            rotation = geometry.rotation;
        }
#if SDL_VERSION_ATLEAST(2, 0, 22)
        bool isPen = false;

        if (event->touchId != CanvasBridge::SyntheticTouchId) {
            int numTouchDevices = SDL_GetNumTouchDevices();
            for (int i = 0; i < numTouchDevices; i++) {
                if (event->touchId == SDL_GetTouchDevice(i)) {
                    const char* touchName = SDL_GetTouchName(i);

                    // SDL will report "pen" as the name of pen input devices on Windows.
                    // https://github.com/libsdl-org/SDL/pull/5926
                    isPen = touchName && SDL_strcmp(touchName, "pen") == 0;
                    break;
                }
            }
        }

        if (isPen) {
            LiSendPenEvent(eventType, LI_TOOL_TYPE_PEN, 0, vidrelx / float(dst.w), vidrely / float(dst.h), event->pressure,
                           areaMajor, areaMinor, rotation, LI_TILT_UNKNOWN);
        }
        else
#endif
        {
            LiSendTouchEvent(eventType, pointerId, vidrelx / float(dst.w), vidrely / float(dst.h), event->pressure,
                             areaMajor, areaMinor, rotation);
        }

        if (!m_DisabledTouchFeedback) {
            // Disable touch feedback when passing touch natively
            disableTouchFeedback();
            m_DisabledTouchFeedback = true;
        }
    }
    else {
        emulateAbsoluteFingerEvent(event);
    }
}

void SdlInputHandler::handlePenEvent(const CanvasBridge::PenEvent& event)
{
    if (!m_RemoteInputEnabled || !m_Window) {
        return;
    }

    SDL_Rect src, dst;
    int windowWidth, windowHeight;
    SDL_GetWindowSize(m_Window, &windowWidth, &windowHeight);
    if (windowWidth <= 0 || windowHeight <= 0) {
        return;
    }

    src.x = src.y = 0;
    src.w = m_StreamWidth;
    src.h = m_StreamHeight;

    dst.x = dst.y = 0;
    dst.w = windowWidth;
    dst.h = windowHeight;

    StreamUtils::scaleSourceToDestinationSurface(&src, &dst);
    if (dst.w <= 0 || dst.h <= 0) {
        return;
    }

    const float vidrelx = qBound(0.0f, event.x * float(windowWidth) - float(dst.x), float(dst.w));
    const float vidrely = qBound(0.0f, event.y * float(windowHeight) - float(dst.y), float(dst.h));

    if (event.eventType == LI_TOUCH_EVENT_DOWN || event.eventType == LI_TOUCH_EVENT_MOVE) {
        m_CanvasPenActive = true;
        m_CanvasPenDown = true;
    } else if (event.eventType == LI_TOUCH_EVENT_HOVER || event.eventType == LI_TOUCH_EVENT_UP) {
        m_CanvasPenActive = true;
        m_CanvasPenDown = false;
    } else {
        m_CanvasPenActive = false;
        m_CanvasPenDown = false;
    }

    if (LiGetHostFeatureFlags() & LI_FF_PEN_TOUCH_EVENTS) {
        const float areaScale = qMax(float(windowWidth) / float(dst.w), float(windowHeight) / float(dst.h));
        const float areaMajor = qBound(0.0f, event.areaMajor * areaScale, 1.0f);
        const float areaMinor = qBound(0.0f, event.areaMinor * areaScale, 1.0f);
        LiSendPenEvent(event.eventType, event.toolType, event.buttons,
                       vidrelx / float(dst.w), vidrely / float(dst.h), event.pressureOrDistance,
                       areaMajor, areaMinor, event.rotation, event.tilt);
        if (!m_DisabledTouchFeedback) {
            disableTouchFeedback();
            m_DisabledTouchFeedback = true;
        }
        return;
    }

    if (event.eventType == LI_TOUCH_EVENT_HOVER || event.eventType == LI_TOUCH_EVENT_DOWN ||
        event.eventType == LI_TOUCH_EVENT_MOVE || event.eventType == LI_TOUCH_EVENT_UP) {
        LiSendMousePositionEvent(short(qRound(vidrelx)), short(qRound(vidrely)), short(dst.w), short(dst.h));
    }
    if (event.eventType == LI_TOUCH_EVENT_DOWN) {
        const int button = (event.buttons & LI_PEN_BUTTON_PRIMARY) ? BUTTON_RIGHT : BUTTON_LEFT;
        if (m_EmulatedPenButton && m_EmulatedPenButton != button) {
            LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, m_EmulatedPenButton);
        }
        m_EmulatedPenButton = button;
        LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, button);
    } else if ((event.eventType == LI_TOUCH_EVENT_UP || event.eventType == LI_TOUCH_EVENT_CANCEL ||
                event.eventType == LI_TOUCH_EVENT_HOVER_LEAVE) && m_EmulatedPenButton) {
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, m_EmulatedPenButton);
        m_EmulatedPenButton = 0;
    }
}

void SdlInputHandler::emulateAbsoluteFingerEvent(SDL_TouchFingerEvent* event)
{
    // Observations on Windows 10: x and y appear to be relative to 0,0 of the window client area.
    // Although SDL documentation states they are 0.0 - 1.0 float values, they can actually be higher
    // or lower than those values as touch events continue for touches started within the client area that
    // leave the client area during a drag motion.
    // dx and dy are deltas from the last touch event, not the first touch down.

    // Ignore touch down events with more than one finger
    if (event->type == SDL_FINGERDOWN &&
        (event->touchId == CanvasBridge::SyntheticTouchId ? m_NumFingersDown : SDL_GetNumTouchFingers(event->touchId)) > 1) {
        return;
    }

    // Ignore touch move and touch up events from the non-primary finger
    if (event->type != SDL_FINGERDOWN && event->fingerId != m_LastTouchDownEvent.fingerId) {
        return;
    }

    SDL_Rect src, dst;
    int windowWidth, windowHeight;

    SDL_GetWindowSize(m_Window, &windowWidth, &windowHeight);

    src.x = src.y = 0;
    src.w = m_StreamWidth;
    src.h = m_StreamHeight;

    dst.x = dst.y = 0;
    dst.w = windowWidth;
    dst.h = windowHeight;

    // Use the stream and window sizes to determine the video region
    StreamUtils::scaleSourceToDestinationSurface(&src, &dst);

    if (qSqrt(qPow(event->x - m_LastTouchDownEvent.x, 2) + qPow(event->y - m_LastTouchDownEvent.y, 2)) > LONG_PRESS_ACTIVATION_DELTA) {
        // Moved too far since touch down. Cancel the long press timer.
        SDL_RemoveTimer(m_LongPressTimer);
        m_LongPressTimer = 0;
    }

    // Don't reposition for finger down events within the deadzone. This makes double-clicking easier.
    if (event->type != SDL_FINGERDOWN ||
            event->timestamp - m_LastTouchUpEvent.timestamp > DOUBLE_TAP_DEAD_ZONE_DELAY ||
            qSqrt(qPow(event->x - m_LastTouchUpEvent.x, 2) + qPow(event->y - m_LastTouchUpEvent.y, 2)) > DOUBLE_TAP_DEAD_ZONE_DELTA) {
        // Scale window-relative events to be video-relative and clamp to video region
        short x = qMin(qMax((int)(event->x * windowWidth), dst.x), dst.x + dst.w);
        short y = qMin(qMax((int)(event->y * windowHeight), dst.y), dst.y + dst.h);

        // Update the cursor position relative to the video region
        LiSendMousePositionEvent(x - dst.x, y - dst.y, dst.w, dst.h);
    }

    if (event->type == SDL_FINGERDOWN) {
        m_LastTouchDownEvent = *event;
        m_EmulatedTouchActive = true;

        // Start/restart the long press timer
        SDL_RemoveTimer(m_LongPressTimer);
        m_LongPressTimer = SDL_AddTimer(LONG_PRESS_ACTIVATION_DELAY,
                                        longPressTimerCallback,
                                        m_InputTimerGate.context());

        // Left button down on finger down
        LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, BUTTON_LEFT);
    }
    else if (event->type == SDL_FINGERUP) {
        m_LastTouchUpEvent = *event;
        m_EmulatedTouchActive = false;

        // Cancel the long press timer
        SDL_RemoveTimer(m_LongPressTimer);
        m_LongPressTimer = 0;

        // Left button up on finger up
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_LEFT);

        // Raise right button too in case we triggered a long press gesture
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, BUTTON_RIGHT);
    }
}
