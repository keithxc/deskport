#include "streaming/canvasbridge.h"
#include "inputrelease.h"
#include <Limelight.h>
#include "../../../host/common/keyrepeat.h"
#include <SDL.h>
#include "streaming/session.h"
#include "settings/mappingmanager.h"
#include "path.h"
#include "utils.h"

#include <QtGlobal>
#include <QDir>
#include <QGuiApplication>

SdlInputHandler::SdlInputHandler(StreamingPreferences& prefs, int streamWidth, int streamHeight)
    : m_LocalTextInput(prefs.localTextInput,
          [this](const QByteArray& text) {
              raiseAllKeys();
              if (LiSendUtf8TextEvent(text.constData(), static_cast<unsigned int>(text.size())) != 0)
                  SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "Local text commit could not be queued");
          },
          [](const QString& text, int start, int length) {
              Session::get()->getOverlayManager().updateTextInput(text, start, length);
          }),
      m_InputTimerGate(this),
      m_RemoteInputEnabled(prefs.remoteInput),
      m_MultiController(prefs.multiController),
      m_GamepadMouse(prefs.gamepadMouse),
      m_SwapMouseButtons(prefs.swapMouseButtons),
      m_ReverseScrollDirection(prefs.reverseScrollDirection),
      m_SwapFaceButtons(prefs.swapFaceButtons),
      m_MouseWasInVideoRegion(false),
      m_PendingMouseButtonsAllUpOnVideoRegionLeave(false),
      m_PointerRegionLockActive(false),
      m_PointerRegionLockToggledByUser(false),
      m_FakeCaptureActive(false),
      m_CaptureSystemKeysMode(prefs.captureSysKeysMode),
      m_MouseCursorCapturedVisibilityState(prefs.showLocalCursor ? SDL_ENABLE : SDL_DISABLE),
      m_LongPressTimer(0),
      m_StreamWidth(streamWidth),
      m_StreamHeight(streamHeight),
      m_AbsoluteMouseMode(prefs.absoluteMouseMode),
      m_AbsoluteTouchMode(prefs.absoluteTouchMode),
      m_DisabledTouchFeedback(false),
      m_LeftButtonReleaseTimer(0),
      m_RightButtonReleaseTimer(0),
      m_DragTimer(0),
      m_DragButton(0),
      m_NumFingersDown(0)
{
    m_LocalTextInput.setNativeInput(!CanvasBridge::enabled());
    // System keys are always captured when running without a DE
    if (!WMUtils::isRunningDesktopEnvironment()) {
        m_CaptureSystemKeysMode = StreamingPreferences::CSK_ALWAYS;
    }

    // Allow gamepad input when the app doesn't have focus if requested
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, prefs.backgroundGamepad ? "1" : "0");

#if !SDL_VERSION_ATLEAST(2, 0, 15)
    // For older versions of SDL (2.0.14 and earlier), use SDL_HINT_GRAB_KEYBOARD
    SDL_SetHintWithPriority(SDL_HINT_GRAB_KEYBOARD,
                            m_CaptureSystemKeysMode != StreamingPreferences::CSK_OFF ? "1" : "0",
                            SDL_HINT_OVERRIDE);
#endif

    // Opt-out of SDL's built-in Alt+Tab handling while keyboard grab is enabled
    SDL_SetHint("SDL_ALLOW_ALT_TAB_WHILE_GRABBED", "0");

    // Allow clicks to pass through to us when focusing the window. If we're in
    // absolute mouse mode, this will avoid the user having to click twice to
    // trigger a click on the host if the Moonlight window is not focused. In
    // relative mode, the click event will trigger the mouse to be recaptured.
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

    // Enabling extended input reports allows rumble to function on Bluetooth PS4/PS5
    // controllers, but breaks DirectInput applications. We will enable it because
    // it's likely that working rumble is what the user is expecting. If they don't
    // want this behavior, they can override it with the environment variable.
    SDL_SetHint("SDL_JOYSTICK_HIDAPI_PS4_RUMBLE", "1");
    SDL_SetHint("SDL_JOYSTICK_HIDAPI_PS5_RUMBLE", "1");

    // Populate special key combo configuration
    m_SpecialKeyCombos[KeyComboQuit].keyCombo = KeyComboQuit;
    m_SpecialKeyCombos[KeyComboQuit].keyCode = SDLK_q;
    m_SpecialKeyCombos[KeyComboQuit].scanCode = SDL_SCANCODE_Q;
    m_SpecialKeyCombos[KeyComboQuit].enabled = true;

    m_SpecialKeyCombos[KeyComboUngrabInput].keyCombo = KeyComboUngrabInput;
    m_SpecialKeyCombos[KeyComboUngrabInput].keyCode = SDLK_z;
    m_SpecialKeyCombos[KeyComboUngrabInput].scanCode = SDL_SCANCODE_Z;
    m_SpecialKeyCombos[KeyComboUngrabInput].enabled = QGuiApplication::platformName() != "eglfs";

    m_SpecialKeyCombos[KeyComboToggleFullScreen].keyCombo = KeyComboToggleFullScreen;
    m_SpecialKeyCombos[KeyComboToggleFullScreen].keyCode = SDLK_x;
    m_SpecialKeyCombos[KeyComboToggleFullScreen].scanCode = SDL_SCANCODE_X;
    m_SpecialKeyCombos[KeyComboToggleFullScreen].enabled = QGuiApplication::platformName() != "eglfs";

    m_SpecialKeyCombos[KeyComboToggleStatsOverlay].keyCombo = KeyComboToggleStatsOverlay;
    m_SpecialKeyCombos[KeyComboToggleStatsOverlay].keyCode = SDLK_s;
    m_SpecialKeyCombos[KeyComboToggleStatsOverlay].scanCode = SDL_SCANCODE_S;
    m_SpecialKeyCombos[KeyComboToggleStatsOverlay].enabled = true;

    m_SpecialKeyCombos[KeyComboToggleMouseMode].keyCombo = KeyComboToggleMouseMode;
    m_SpecialKeyCombos[KeyComboToggleMouseMode].keyCode = SDLK_m;
    m_SpecialKeyCombos[KeyComboToggleMouseMode].scanCode = SDL_SCANCODE_M;
    m_SpecialKeyCombos[KeyComboToggleMouseMode].enabled = true;

    m_SpecialKeyCombos[KeyComboToggleCursorHide].keyCombo = KeyComboToggleCursorHide;
    m_SpecialKeyCombos[KeyComboToggleCursorHide].keyCode = SDLK_c;
    m_SpecialKeyCombos[KeyComboToggleCursorHide].scanCode = SDL_SCANCODE_C;
    m_SpecialKeyCombos[KeyComboToggleCursorHide].enabled = true;

    m_SpecialKeyCombos[KeyComboToggleMinimize].keyCombo = KeyComboToggleMinimize;
    m_SpecialKeyCombos[KeyComboToggleMinimize].keyCode = SDLK_d;
    m_SpecialKeyCombos[KeyComboToggleMinimize].scanCode = SDL_SCANCODE_D;
    m_SpecialKeyCombos[KeyComboToggleMinimize].enabled = QGuiApplication::platformName() != "eglfs";

    m_SpecialKeyCombos[KeyComboPasteText].keyCombo = KeyComboPasteText;
    m_SpecialKeyCombos[KeyComboPasteText].keyCode = SDLK_v;
    m_SpecialKeyCombos[KeyComboPasteText].scanCode = SDL_SCANCODE_V;
    m_SpecialKeyCombos[KeyComboPasteText].enabled = true;

    m_SpecialKeyCombos[KeyComboTogglePointerRegionLock].keyCombo = KeyComboTogglePointerRegionLock;
    m_SpecialKeyCombos[KeyComboTogglePointerRegionLock].keyCode = SDLK_l;
    m_SpecialKeyCombos[KeyComboTogglePointerRegionLock].scanCode = SDL_SCANCODE_L;
    m_SpecialKeyCombos[KeyComboTogglePointerRegionLock].enabled = true;

    m_SpecialKeyCombos[KeyComboNextSession].keyCombo = KeyComboNextSession;
    m_SpecialKeyCombos[KeyComboNextSession].keyCode = SDLK_n;
    m_SpecialKeyCombos[KeyComboNextSession].scanCode = SDL_SCANCODE_N;
    m_SpecialKeyCombos[KeyComboNextSession].enabled = true;

    m_OldIgnoreDevices = SDL_GetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES);
    m_OldIgnoreDevicesExcept = SDL_GetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT);

    QString streamIgnoreDevices = qgetenv("STREAM_GAMECONTROLLER_IGNORE_DEVICES");
    QString streamIgnoreDevicesExcept = qgetenv("STREAM_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT");

    if (!streamIgnoreDevices.isEmpty() && !streamIgnoreDevices.endsWith(',')) {
        streamIgnoreDevices += ',';
    }
    streamIgnoreDevices += m_OldIgnoreDevices;

    // STREAM_IGNORE_DEVICE_GUIDS allows to specify additional devices to be ignored when starting
    // the stream in case the scope of STREAM_GAMECONTROLLER_IGNORE_DEVICES is too broad. One such
    // case is "Steam Virtual Gamepad" where everything is under the same VID/PID, but different GUIDs.
    // Multiple GUIDs can be provided, but need to be separated by commas:
    //
    //     <GUID>,<GUID>,<GUID>,...
    //
    QString streamIgnoreDeviceGuids = qgetenv("STREAM_IGNORE_DEVICE_GUIDS");
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    m_IgnoreDeviceGuids = streamIgnoreDeviceGuids.split(',', Qt::SkipEmptyParts);
#else
    m_IgnoreDeviceGuids = streamIgnoreDeviceGuids.split(',', QString::SkipEmptyParts);
#endif

    // For SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, we use the union of SDL_GAMECONTROLLER_IGNORE_DEVICES
    // and STREAM_GAMECONTROLLER_IGNORE_DEVICES while streaming. STREAM_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT
    // overrides SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT while streaming.
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, streamIgnoreDevices.toUtf8());
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, streamIgnoreDevicesExcept.toUtf8());

    // An adaptive resize can keep the subsystems initialized between sessions,
    // because joystick initialization alone takes about half a second on Linux.
    // SDL then reports no arrival events, so present gamepads are re-announced.
    const bool retained = SDL_WasInit(SDL_INIT_JOYSTICK) && SDL_WasInit(SDL_INIT_GAMECONTROLLER);

    // We must initialize joystick explicitly before gamecontroller in order
    // to ensure we receive gamecontroller attach events for gamepads where
    // SDL doesn't have a built-in mapping. By starting joystick first, we
    // can allow mapping manager to update the mappings before GC attach
    // events are generated.
    SDL_assert(retained || !SDL_WasInit(SDL_INIT_JOYSTICK));
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_JOYSTICK) failed: %s",
                     SDL_GetError());
    }

    MappingManager mappingManager;
    mappingManager.applyMappings();

    // Flush gamepad arrival and departure events which may be queued before
    // starting the gamecontroller subsystem again. This prevents us from
    // receiving duplicate arrival and departure events for the same gamepad.
    SDL_FlushEvent(SDL_CONTROLLERDEVICEADDED);
    SDL_FlushEvent(SDL_CONTROLLERDEVICEREMOVED);

    // We need to reinit this each time, since you only get
    // an initial set of gamepad arrival events once per init.
    SDL_assert(retained || !SDL_WasInit(SDL_INIT_GAMECONTROLLER));
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) failed: %s",
                     SDL_GetError());
    }
    else if (retained) {
        // Duplicate arrivals of an already opened gamepad are ignored.
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (!SDL_IsGameController(i)) continue;
            SDL_Event event = {};
            event.type = SDL_CONTROLLERDEVICEADDED;
            event.cdevice.type = SDL_CONTROLLERDEVICEADDED;
            event.cdevice.which = i;
            SDL_PushEvent(&event);
        }
    }

#if !SDL_VERSION_ATLEAST(2, 0, 9)
    SDL_assert(!SDL_WasInit(SDL_INIT_HAPTIC));
    if (SDL_InitSubSystem(SDL_INIT_HAPTIC) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "SDL_InitSubSystem(SDL_INIT_HAPTIC) failed: %s",
                     SDL_GetError());
    }
#endif

    // Initialize the gamepad mask with currently attached gamepads to avoid
    // causing gamepads to unexpectedly disappear and reappear on the host
    // during stream startup as we detect currently attached gamepads one at a time.
    m_GamepadMask = getAttachedGamepadMask();

    SDL_zero(m_GamepadState);
    SDL_zero(m_LastTouchDownEvent);
    SDL_zero(m_LastTouchUpEvent);
    SDL_zero(m_TouchDownEvent);
}

SdlInputHandler::~SdlInputHandler()
{
    m_LocalTextInput.setActive(false);
    m_InputTimerGate.suspend();
    for (int i = 0; i < MAX_GAMEPADS; i++) {
        if (m_GamepadState[i].mouseEmulationTimer != 0) {
            Session::get()->notifyMouseEmulationMode(false);
            SDL_RemoveTimer(m_GamepadState[i].mouseEmulationTimer);
        }
#if !SDL_VERSION_ATLEAST(2, 0, 9)
        if (m_GamepadState[i].haptic != nullptr) {
            SDL_HapticClose(m_GamepadState[i].haptic);
        }
#endif
        if (m_GamepadState[i].controller != nullptr) {
            SDL_GameControllerClose(m_GamepadState[i].controller);
        }
    }

    SDL_RemoveTimer(m_LongPressTimer);
    SDL_RemoveTimer(m_LeftButtonReleaseTimer);
    SDL_RemoveTimer(m_RightButtonReleaseTimer);
    SDL_RemoveTimer(m_DragTimer);

#if !SDL_VERSION_ATLEAST(2, 0, 9)
    SDL_QuitSubSystem(SDL_INIT_HAPTIC);
    SDL_assert(!SDL_WasInit(SDL_INIT_HAPTIC));
#endif

    // The session may hold its own reference across an adaptive resize.
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);

    // Return background event handling to off
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");

    // Restore the ignored devices
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, m_OldIgnoreDevices.toUtf8());
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, m_OldIgnoreDevicesExcept.toUtf8());

#ifdef STEAM_LINK
    // Hide SDL's cursor on Steam Link after quitting the stream.
    // FIXME: We should also do this for other situations where SDL
    // and Qt will draw their own mouse cursors like KMSDRM or RPi
    // video backends.
    SDL_ShowCursor(SDL_DISABLE);
#endif
}

void SdlInputHandler::setWindow(SDL_Window *window)
{
    m_LocalTextInput.setActive(false);
    m_Window = window;
}

void SdlInputHandler::raiseAllKeys()
{
    if (m_KeysDown.isEmpty()) {
        return;
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "Raising %d keys",
                (int)m_KeysDown.count());

    for (auto keyDown : m_KeysDown) {
        LiSendKeyboardEvent2(0x8000 | keyDown, KEY_ACTION_UP, 0, char(deskport::key_repeat::kClientDriven));
    }

    m_KeysDown.clear();
}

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
    for (int i=0; i<stopped; ++i) if (auto session = Session::get()) session->notifyMouseEmulationMode(false);
}

bool SdlInputHandler::keyboardRoutingActive()
{
    const auto flags = CanvasBridge::flags(m_Window);
    return isCaptureActive() && (flags & SDL_WINDOW_INPUT_FOCUS) &&
        !(flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)) &&
        (!m_AbsoluteMouseMode || m_PointerInside || m_LocalTextInput.enabled());
}

void SdlInputHandler::notifyPointerPosition()
{
    int x, y;
    if (CanvasBridge::owns(m_Window)) CanvasBridge::mouseState(&x, &y);
    else SDL_GetMouseState(&x, &y);
    const bool inside = (CanvasBridge::flags(m_Window) & SDL_WINDOW_MOUSE_FOCUS) && isMouseInVideoRegion(x, y);
    if (m_PointerInside && !inside && m_AbsoluteMouseMode) releaseRemoteInput(!m_LocalTextInput.enabled());
    m_PointerInside = inside;
    updateKeyboardGrabState();
}

void SdlInputHandler::notifyMouseLeave()
{
    m_PointerInside = false;
    if (m_AbsoluteMouseMode) releaseRemoteInput(!m_LocalTextInput.enabled());
    updateKeyboardGrabState();
    SDL_ShowCursor(SDL_ENABLE);
}

void SdlInputHandler::notifyFocusLost()
{
    // Release mouse cursor when another window is activated (e.g. by using ALT+TAB).
    // This lets user to interact with our window's title bar and with the buttons in it.
    // Doing this while the window is full-screen breaks the transition out of FS
    // (desktop and exclusive), so we must check for that before releasing mouse capture.
    if (!(CanvasBridge::flags(m_Window) & SDL_WINDOW_FULLSCREEN) && !m_AbsoluteMouseMode) {
        setCaptureActive(false);
    }

    // Focus loss must restore a usable local pointer and release compositor shortcuts.
    SDL_ShowCursor(SDL_ENABLE);
#if SDL_VERSION_ATLEAST(2, 0, 15)
    SDL_SetWindowKeyboardGrab(m_Window, SDL_FALSE);
#endif

    // Raise all keys that are currently pressed. If we don't do this, certain keys
    // used in shortcuts that cause focus loss (such as Alt+Tab) may get stuck down.
    releaseRemoteInput();
}

void SdlInputHandler::notifyFocusGained()
{
    // Reattach Cocoa's field editor after SDL establishes keyboard focus.
    m_LocalTextInput.setActive(false);
    // Desktop mode only routes input while the pointer is over the picture,
    // so a viewer that comes back into focus (recalled from the tray, a new
    // connection, Alt+Tab) takes input again without a click that would be
    // swallowed. Relative mode still waits for a click before it grabs the
    // pointer, and an explicit release stays in effect.
    if (m_AbsoluteMouseMode && !isCaptureActive() && !m_CaptureReleasedByUser)
        setCaptureActive(true);
    notifyPointerPosition();
    if (m_AbsoluteMouseMode && isCaptureActive())
        SDL_ShowCursor(m_MouseCursorCapturedVisibilityState);
}

bool SdlInputHandler::isCaptureActive()
{
    if (!m_RemoteInputEnabled) return false;
    if (!CanvasBridge::owns(m_Window) && SDL_GetRelativeMouseMode()) {
        return true;
    }

    // Some platforms don't support SDL_SetRelativeMouseMode
    return m_FakeCaptureActive;
}

void SdlInputHandler::updateKeyboardGrabState()
{
    m_LocalTextInput.setActive(keyboardRoutingActive());
    Uint32 windowFlags = CanvasBridge::flags(m_Window);
    bool shouldGrab = !m_LocalTextInput.enabled() && keyboardRoutingActive() && m_CaptureSystemKeysMode != StreamingPreferences::CSK_OFF;
    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_FULLSCREEN &&
            !(windowFlags & SDL_WINDOW_FULLSCREEN)) {
        // Ungrab if it's fullscreen only and we left fullscreen
        shouldGrab = false;
    }

    if (CanvasBridge::owns(m_Window)) {
        CanvasBridge::textInput(m_LocalTextInput.active());
        CanvasBridge::capture(shouldGrab, keyboardRoutingActive() && m_MouseCursorCapturedVisibilityState == SDL_DISABLE,
                              isCaptureActive() && !m_AbsoluteMouseMode);
        return;
    }
    if (m_AbsoluteMouseMode) {
        const QString title = keyboardRoutingActive()
            ? (shouldGrab ? QCoreApplication::translate("SdlInputHandler", "DeskPort — Remote keyboard · Ctrl+Alt+Shift+Z releases") : QCoreApplication::translate("SdlInputHandler", "DeskPort — Remote typing · system shortcuts local"))
            : QCoreApplication::translate("SdlInputHandler", "DeskPort — Local keyboard · click inside to focus");
        if (QString::fromUtf8(SDL_GetWindowTitle(m_Window)) != title)
            SDL_SetWindowTitle(m_Window, title.toUtf8().constData());
    }

    // Don't close the window on Alt+F4 when keyboard grab is enabled
    SDL_SetHint(SDL_HINT_WINDOWS_NO_CLOSE_ON_ALT_F4, shouldGrab ? "1" : "0");

#if SDL_VERSION_ATLEAST(2, 0, 15)
    // On SDL 2.0.15+, we can get keyboard-only grab on Win32, X11, and Wayland.
    // SDL 2.0.18 adds keyboard grab on macOS (if built with non-AppStore APIs).
    SDL_SetWindowKeyboardGrab(m_Window, shouldGrab ? SDL_TRUE : SDL_FALSE);
#endif
}

bool SdlInputHandler::isSystemKeyCaptureActive()
{
    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_OFF) {
        return false;
    }

    if (m_Window == nullptr) {
        return false;
    }

    Uint32 windowFlags = CanvasBridge::flags(m_Window);
    if (!(windowFlags & SDL_WINDOW_INPUT_FOCUS)
#if SDL_VERSION_ATLEAST(2, 0, 15)
            || !(windowFlags & SDL_WINDOW_KEYBOARD_GRABBED)
#else
            || !(windowFlags & SDL_WINDOW_INPUT_GRABBED)
#endif
            )
    {
        return false;
    }

    if (m_CaptureSystemKeysMode == StreamingPreferences::CSK_FULLSCREEN &&
            !(windowFlags & SDL_WINDOW_FULLSCREEN)) {
        return false;
    }

    return true;
}

void SdlInputHandler::setCaptureActive(bool active)
{
    active = active && m_RemoteInputEnabled;
    if (CanvasBridge::owns(m_Window)) {
        m_FakeCaptureActive = active;
        if (!active) releaseRemoteInput();
        updatePointerRegionLock();
        notifyPointerPosition();
        return;
    }
    if (active) {
        // If we're in relative mode, try to activate SDL's relative mouse mode
        if (m_AbsoluteMouseMode || SDL_SetRelativeMouseMode(SDL_TRUE) < 0) {
            // Relative mouse mode didn't work or was disabled, so we'll just hide the cursor
            SDL_ShowCursor(m_MouseCursorCapturedVisibilityState);
            m_FakeCaptureActive = true;
        }

        // Synchronize the client and host cursor when activating absolute capture
        if (m_AbsoluteMouseMode) {
            int mouseX, mouseY;
            int windowX, windowY;

            // We have to use SDL_GetGlobalMouseState() because macOS may not reflect
            // the new position of the mouse when outside the window.
            SDL_GetGlobalMouseState(&mouseX, &mouseY);

            // Convert global mouse state to window-relative
            SDL_GetWindowPosition(m_Window, &windowX, &windowY);
            mouseX -= windowX;
            mouseY -= windowY;

            if (isMouseInVideoRegion(mouseX, mouseY)) {
                // Synthesize a mouse event to synchronize the cursor
                SDL_MouseMotionEvent motionEvent = {};
                motionEvent.type = SDL_MOUSEMOTION;
                motionEvent.timestamp = SDL_GetTicks();
                motionEvent.windowID = SDL_GetWindowID(m_Window);
                motionEvent.x = mouseX;
                motionEvent.y = mouseY;
                handleMouseMotionEvent(&motionEvent);
            }
        }
    }
    else {
        releaseRemoteInput();
        if (m_FakeCaptureActive) {
            // Display the cursor again
            SDL_ShowCursor(SDL_ENABLE);
            m_FakeCaptureActive = false;
        }
        else {
            SDL_SetRelativeMouseMode(SDL_FALSE);
        }
    }

    // Update mouse pointer region constraints
    updatePointerRegionLock();

    // Refresh pointer scope after explicit capture or window recreation.
    notifyPointerPosition();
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
