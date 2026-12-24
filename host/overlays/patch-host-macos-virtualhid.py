#!/usr/bin/env python3
"""Wire macOS CoreHID touchscreen/gamepad helper and Quartz tablet pen into libvirtualhid."""
from pathlib import Path
import sys

root = Path(sys.argv[1])


def patch(relative: str, old: str, new: str, count: int = 1) -> None:
    path = root / relative
    source = path.read_text()
    if new in source:
        return
    if source.count(old) != count:
        raise SystemExit(f"macOS virtualhid anchor mismatch: {relative}: {old[:80]!r}")
    path.write_text(source.replace(old, new))


hid = "third-party/libvirtualhid/src/platform/macos/macos_backend.cpp"

patch(
    hid,
    '#include "core/backend.hpp"',
    '#include "core/backend.hpp"\n'
    '#include "deskport-virtualhid-client.h"\n'
    '#include <libvirtualhid/profiles.hpp>\n'
    '#include <libvirtualhid/report.hpp>',
)

backend_classes = '''
    inline std::optional<CGDirectDisplayID> resolve_target_display(const std::shared_ptr<MacosInputState> &state) {
      if (const auto *path = std::getenv("DESKPORT_CAPTURE_DISPLAY_FILE")) {
        std::ifstream target(path);
        std::uint64_t ident = 0;
        if (!(target >> ident) || !ident || ident > UINT32_MAX ||
            !CGDisplayIsActive(static_cast<CGDirectDisplayID>(ident))) {
          return std::nullopt;
        }
        int width = 0, height = 0, scale = 0;
        if (!dp_admitted_display_mode(static_cast<CGDirectDisplayID>(ident), &width, &height, &scale)) {
          return std::nullopt;
        }
        return static_cast<CGDirectDisplayID>(ident);
      }
      if (!state) {
        return std::nullopt;
      }
      return state->display;
    }

    /**
     * @brief Backend touchscreen backed by the signed DeskPortVirtualHID CoreHID helper.
     */
    class MacosTouchscreen final: public BackendTouchscreen {
    public:
      explicit MacosTouchscreen(std::shared_ptr<MacosInputState> state):
          state_ {std::move(state)},
          epoch_ {std::chrono::steady_clock::now()} {
        std::lock_guard lock {mutex_};
        static_cast<void>(ensure_attached_locked());
      }

      ~MacosTouchscreen() override {
        static_cast<void>(close());
      }

      OperationStatus place_contact(const TouchContact &contact) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS touchscreen is closed");
        }
        if (!ensure_attached_locked()) {
          return OperationStatus::failure(ErrorCode::backend_failure, "macOS virtual touchscreen display is unavailable");
        }

        deskport::virtual_hid::TouchSlotUpdate update;
        update.client_id = contact.id;
        update.x = contact.x;
        update.y = contact.y;
        update.contact_width = contact.contact_major_axis;
        update.contact_height = contact.contact_minor_axis;
        update.viewport_width = contact.viewport.width;
        update.viewport_height = contact.viewport.height;
        update.touching = contact.touching;

        const auto report = tracker_.place(update, scan_time_100us());
        if (!report) {
          return OperationStatus::success();
        }
        if (!deskport::virtual_hid::Client::get().sendTouchReport(*report)) {
          return OperationStatus::failure(ErrorCode::backend_failure, "send macOS virtual touch report");
        }
        return OperationStatus::success();
      }

      OperationStatus release_contact(std::int32_t contact_id, PointerTransition transition) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS touchscreen is closed");
        }
        const bool canceled = transition == PointerTransition::cancel;
        const auto report = tracker_.release(contact_id, canceled, scan_time_100us());
        if (!report) {
          return OperationStatus::success();
        }
        if (!deskport::virtual_hid::Client::get().sendTouchReport(*report)) {
          return OperationStatus::failure(ErrorCode::backend_failure, "send macOS virtual touch release report");
        }
        return OperationStatus::success();
      }

      OperationStatus close() override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::success();
        }
        open_ = false;
        for (const auto &report : tracker_.cancelAll(scan_time_100us())) {
          static_cast<void>(deskport::virtual_hid::Client::get().sendTouchReport(report, false));
        }
        if (!attached_uuid_.empty()) {
          deskport::virtual_hid::Client::get().detachTouch();
          attached_uuid_.clear();
          attached_display_ = 0;
        }
        return OperationStatus::success();
      }

    private:
      std::uint16_t scan_time_100us() const {
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - epoch_
        ).count();
        return static_cast<std::uint16_t>((static_cast<std::uint64_t>(elapsed) / 100U) & 0xFFFFU);
      }

      bool ensure_attached_locked() {
        const auto display = resolve_target_display(state_);
        if (!display) {
          return false;
        }
        if (*display == attached_display_ && !attached_uuid_.empty()) {
          return true;
        }
        const auto uuid = deskport::virtual_hid::displayUuidString(*display);
        if (uuid.empty()) {
          return false;
        }
        if (!deskport::virtual_hid::Client::get().attachTouch(uuid)) {
          return false;
        }
        attached_display_ = *display;
        attached_uuid_ = uuid;
        return true;
      }

      std::shared_ptr<MacosInputState> state_;
      std::chrono::steady_clock::time_point epoch_;
      deskport::virtual_hid::TouchReportTracker tracker_;
      CGDirectDisplayID attached_display_ = 0;
      std::string attached_uuid_;
      std::mutex mutex_;
      bool open_ = true;
    };

    /**
     * @brief Backend DualShock 4 gamepad backed by the signed DeskPortVirtualHID CoreHID helper.
     */
    class MacosGamepad final: public BackendGamepad {
    public:
      MacosGamepad(DeviceProfile profile, std::uint8_t slot):
          profile_ {std::move(profile)},
          slot_ {slot},
          callback_state_ {std::make_shared<CallbackState>(profile_)} {
        auto cb_state = callback_state_;
        deskport::virtual_hid::Client::get().setGamepadOutputHandler(
          slot_,
          [cb_state = std::move(cb_state)](const std::vector<std::uint8_t> &raw_report) {
            OutputCallback cb;
            DeviceProfile profile;
            {
              std::lock_guard lock {cb_state->mutex};
              if (!cb_state->alive || !cb_state->callback) {
                return;
              }
              cb = cb_state->callback;
              profile = cb_state->profile;
            }
            for (const auto &output : reports::parse_output_reports(profile, raw_report)) {
              cb(output);
            }
          }
        );
      }

      ~MacosGamepad() override {
        static_cast<void>(close());
      }

      OperationStatus submit(const GamepadState &state, const std::vector<std::uint8_t> &report) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS gamepad is closed");
        }

        const std::vector<std::uint8_t> *payload = &report;
        std::vector<std::uint8_t> repacked;
        if (report.size() != deskport::virtual_hid::kDualShock4InputReportBytes || report[0] != 0x01U) {
          repacked = reports::pack_input_report(profile_, state);
          if (repacked.size() != deskport::virtual_hid::kDualShock4InputReportBytes) {
            return OperationStatus::failure(ErrorCode::backend_failure, "pack macOS DS4 gamepad report");
          }
          payload = &repacked;
        }

        if (!deskport::virtual_hid::Client::get().sendGamepadReport(slot_, payload->data(), payload->size())) {
          return OperationStatus::failure(ErrorCode::backend_failure, "send macOS virtual gamepad report");
        }
        return OperationStatus::success();
      }

      void set_output_callback(OutputCallback callback) override {
        std::lock_guard lock {callback_state_->mutex};
        callback_state_->callback = std::move(callback);
      }

      OperationStatus close() override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::success();
        }
        open_ = false;
        {
          std::lock_guard cb_lock {callback_state_->mutex};
          callback_state_->alive = false;
          callback_state_->callback = nullptr;
        }
        const auto neutral = reports::pack_input_report(profile_, GamepadState {});
        if (neutral.size() == deskport::virtual_hid::kDualShock4InputReportBytes) {
          static_cast<void>(deskport::virtual_hid::Client::get().sendGamepadReport(slot_, neutral.data(), neutral.size(), false));
        }
        deskport::virtual_hid::Client::get().releaseGamepadSlot(slot_);
        return OperationStatus::success();
      }

    private:
      struct CallbackState {
        explicit CallbackState(DeviceProfile p): profile {std::move(p)} {}
        std::mutex mutex;
        OutputCallback callback;
        bool alive = true;
        DeviceProfile profile;
      };

      DeviceProfile profile_;
      std::uint8_t slot_ = 0;
      std::shared_ptr<CallbackState> callback_state_;
      std::mutex mutex_;
      bool open_ = true;
    };

    /**
     * @brief Backend pen tablet backed by Quartz CGEvent tablet proximity and point events.
     */
    class MacosPenTablet final: public BackendPenTablet {
    public:
      explicit MacosPenTablet(std::shared_ptr<MacosInputState> state):
          state_ {std::move(state)} {}

      ~MacosPenTablet() override {
        static_cast<void>(close());
      }

      OperationStatus place_tool(const PenToolState &tool) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS pen tablet is closed");
        }
        if (!state_->source) {
          return OperationStatus::failure(ErrorCode::backend_failure, "macOS event source is unavailable");
        }
        const auto display = resolve_target_display(state_);
        if (!display) {
          return OperationStatus::failure(ErrorCode::backend_failure, "DeskPort pen display is unavailable");
        }

        const CGRect bounds = CGDisplayBounds(*display);
        const double nx = std::isfinite(tool.x) ? std::clamp(static_cast<double>(tool.x), 0.0, 1.0) : 0.0;
        const double ny = std::isfinite(tool.y) ? std::clamp(static_cast<double>(tool.y), 0.0, 1.0) : 0.0;
        const CGPoint location {
          bounds.origin.x + nx * std::max(0.0, bounds.size.width - 1.0),
          bounds.origin.y + ny * std::max(0.0, bounds.size.height - 1.0),
        };
        const double tilt_x = std::isfinite(tool.tilt_x) ? std::clamp(static_cast<double>(tool.tilt_x) / 90.0, -1.0, 1.0) : 0.0;
        const double tilt_y = std::isfinite(tool.tilt_y) ? std::clamp(static_cast<double>(tool.tilt_y) / 90.0, -1.0, 1.0) : 0.0;
        const std::int32_t rotation = tool.rotation >= 0 ? (tool.rotation % 360) : -1;

        int next_pointer_type = pointer_type_;
        if (tool.tool == PenToolType::eraser) {
          next_pointer_type = 3;  // NX_TABLET_POINTER_ERASER
        } else if (tool.tool != PenToolType::unchanged) {
          next_pointer_type = 1;  // NX_TABLET_POINTER_PEN
        }

        if (tool.transition == PointerTransition::leave || tool.transition == PointerTransition::cancel) {
          if (touching_) {
            post_pen_mouse(kCGEventLeftMouseUp, kCGMouseButtonLeft, location, 0.0, tilt_x, tilt_y, rotation, drag_click_count_);
            touching_ = false;
          }
          if (in_proximity_) {
            post_proximity(false, pointer_type_);
            in_proximity_ = false;
          }
          last_location_ = location;
          last_tilt_x_ = tilt_x;
          last_tilt_y_ = tilt_y;
          last_rotation_ = rotation;
          has_location_ = true;
          return OperationStatus::success();
        }

        if (!in_proximity_) {
          pointer_type_ = next_pointer_type;
          entered_via_hover_ = (tool.transition == PointerTransition::update && tool.pressure < 0.0F);
          post_proximity(true, pointer_type_);
          in_proximity_ = true;
        } else if (next_pointer_type != pointer_type_) {
          if (touching_) {
            post_pen_mouse(kCGEventLeftMouseUp, kCGMouseButtonLeft, location, 0.0, tilt_x, tilt_y, rotation, drag_click_count_);
            touching_ = false;
          }
          post_proximity(false, pointer_type_);
          pointer_type_ = next_pointer_type;
          entered_via_hover_ = (tool.transition == PointerTransition::update && tool.pressure < 0.0F);
          post_proximity(true, pointer_type_);
        }

        if (tool.transition == PointerTransition::release) {
          if (touching_) {
            post_pen_mouse(kCGEventLeftMouseUp, kCGMouseButtonLeft, location, 0.0, tilt_x, tilt_y, rotation, drag_click_count_);
            touching_ = false;
          }
          // Non-hover clients (e.g. touch-to-pen or iPads without Pencil Hover)
          // never send a trailing HOVER_LEAVE; exit proximity cleanly on lift so
          // macOS apps do not stay stuck in permanent tablet proximity.
          if (in_proximity_ && !entered_via_hover_) {
            post_proximity(false, pointer_type_);
            in_proximity_ = false;
          }
          last_location_ = location;
          last_tilt_x_ = tilt_x;
          last_tilt_y_ = tilt_y;
          last_rotation_ = rotation;
          has_location_ = true;
          return OperationStatus::success();
        }

        const bool is_touching = tool.pressure >= 0.0F;
        if (is_touching) {
          const double pressure = std::clamp(static_cast<double>(tool.pressure), 0.001, 1.0);
          if (!touching_) {
            const auto now = std::chrono::steady_clock::now();
            const bool close_in_space = has_location_ &&
              std::hypot(location.x - last_location_.x, location.y - last_location_.y) <= 12.0;
            const int click_count = (close_in_space && now < last_down_time_ + multi_click_delay) ? 2 : 1;
            last_down_time_ = now;
            drag_click_count_ = click_count;
            touching_ = true;
            post_pen_mouse(kCGEventLeftMouseDown, kCGMouseButtonLeft, location, pressure, tilt_x, tilt_y, rotation, click_count);
          } else {
            post_pen_mouse(kCGEventLeftMouseDragged, kCGMouseButtonLeft, location, pressure, tilt_x, tilt_y, rotation, drag_click_count_);
          }
        } else {
          if (touching_) {
            post_pen_mouse(kCGEventLeftMouseUp, kCGMouseButtonLeft, location, 0.0, tilt_x, tilt_y, rotation, drag_click_count_);
            touching_ = false;
          }
          post_pen_mouse(kCGEventMouseMoved, kCGMouseButtonLeft, location, 0.0, tilt_x, tilt_y, rotation, 0);
        }

        last_location_ = location;
        last_tilt_x_ = tilt_x;
        last_tilt_y_ = tilt_y;
        last_rotation_ = rotation;
        has_location_ = true;
        return OperationStatus::success();
      }

      OperationStatus button(PenButton button, bool pressed) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS pen tablet is closed");
        }
        if (!state_->source) {
          return OperationStatus::failure(ErrorCode::backend_failure, "macOS event source is unavailable");
        }

        std::uint32_t mask_bit = 0;
        CGMouseButton cg_button = kCGMouseButtonRight;
        CGEventType down_type = kCGEventRightMouseDown;
        CGEventType up_type = kCGEventRightMouseUp;
        switch (button) {
          case PenButton::primary:
            mask_bit = 0x02U;
            cg_button = kCGMouseButtonRight;
            down_type = kCGEventRightMouseDown;
            up_type = kCGEventRightMouseUp;
            break;
          case PenButton::secondary:
            mask_bit = 0x04U;
            cg_button = kCGMouseButtonCenter;
            down_type = kCGEventOtherMouseDown;
            up_type = kCGEventOtherMouseUp;
            break;
          case PenButton::tertiary:
            mask_bit = 0x08U;
            cg_button = static_cast<CGMouseButton>(3);
            down_type = kCGEventOtherMouseDown;
            up_type = kCGEventOtherMouseUp;
            break;
        }

        if (pressed) {
          barrel_buttons_ |= mask_bit;
        } else {
          barrel_buttons_ &= ~mask_bit;
        }

        if (has_location_) {
          post_pen_mouse(pressed ? down_type : up_type, cg_button, last_location_, touching_ ? 0.5 : 0.0, last_tilt_x_, last_tilt_y_, last_rotation_, 1);
        }
        return OperationStatus::success();
      }

      OperationStatus close() override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::success();
        }
        open_ = false;
        if (state_->source && has_location_) {
          if (touching_) {
            post_pen_mouse(kCGEventLeftMouseUp, kCGMouseButtonLeft, last_location_, 0.0, 0.0, 0.0, -1, drag_click_count_);
            touching_ = false;
          }
          if (barrel_buttons_ & 0x02U) {
            post_pen_mouse(kCGEventRightMouseUp, kCGMouseButtonRight, last_location_, 0.0, 0.0, 0.0, -1, 1);
          }
          if (barrel_buttons_ & 0x04U) {
            post_pen_mouse(kCGEventOtherMouseUp, kCGMouseButtonCenter, last_location_, 0.0, 0.0, 0.0, -1, 1);
          }
          if (barrel_buttons_ & 0x08U) {
            post_pen_mouse(kCGEventOtherMouseUp, static_cast<CGMouseButton>(3), last_location_, 0.0, 0.0, 0.0, -1, 1);
          }
          barrel_buttons_ = 0;
          if (in_proximity_) {
            post_proximity(false, pointer_type_);
            in_proximity_ = false;
          }
        }
        return OperationStatus::success();
      }

    private:
      void post_proximity(bool entering, int pointer_type) const {
        const auto event = CGEventCreate(state_->source);
        if (!event) {
          return;
        }
        CGEventSetType(event, kCGEventTabletProximity);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventEnterProximity, entering ? 1 : 0);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventPointerType, pointer_type);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventDeviceID, 1);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventSystemTabletID, 1);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventVendorID, 0x4450);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventTabletID, 1);
        CGEventSetIntegerValueField(event, kCGTabletProximityEventPointerID, pointer_type);
        // DeviceID | AbsX | AbsY | Buttons | TiltX | TiltY | Pressure | Rotation (IOLLEvent.h).
        CGEventSetIntegerValueField(event, kCGTabletProximityEventCapabilityMask, 0x25C7);
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
      }

      void post_pen_mouse(
        CGEventType type,
        CGMouseButton button,
        CGPoint location,
        double pressure,
        double tilt_x,
        double tilt_y,
        std::int32_t rotation,
        int click_count
      ) const {
        const auto event = CGEventCreateMouseEvent(state_->source, type, location, button);
        if (!event) {
          return;
        }
        const std::uint32_t button_mask = (touching_ ? 0x01U : 0x00U) | barrel_buttons_;
        CGEventSetIntegerValueField(event, kCGMouseEventSubtype, kCGEventMouseSubtypeTabletPoint);
        CGEventSetIntegerValueField(event, kCGMouseEventClickState, click_count);
        CGEventSetDoubleValueField(event, kCGMouseEventPressure, pressure);
        CGEventSetDoubleValueField(event, kCGTabletEventPointPressure, pressure);
        CGEventSetDoubleValueField(event, kCGTabletEventTiltX, tilt_x);
        CGEventSetDoubleValueField(event, kCGTabletEventTiltY, tilt_y);
        if (rotation >= 0) {
          CGEventSetDoubleValueField(event, kCGTabletEventRotation, static_cast<double>(rotation % 360));
        }
        CGEventSetIntegerValueField(event, kCGTabletEventDeviceID, 1);
        CGEventSetIntegerValueField(event, kCGTabletEventPointButtons, static_cast<std::int64_t>(button_mask));
        {
          std::lock_guard lock {state_->keyboard_mutex};
          CGEventSetFlags(event, state_->keyboard_flags);
        }
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
      }

      std::shared_ptr<MacosInputState> state_;
      std::mutex mutex_;
      bool open_ = true;
      bool in_proximity_ = false;
      bool entered_via_hover_ = false;
      bool touching_ = false;
      int pointer_type_ = 1;
      std::uint32_t barrel_buttons_ = 0;
      CGPoint last_location_ {};
      double last_tilt_x_ = 0.0;
      double last_tilt_y_ = 0.0;
      std::int32_t last_rotation_ = -1;
      bool has_location_ = false;
      int drag_click_count_ = 1;
      std::chrono::steady_clock::time_point last_down_time_ {};
    };
'''

old_backend = '''    class MacosBackend final: public Backend {
    public:
      MacosBackend() {
        capabilities_.backend_name = "macos-coregraphics";
        capabilities_.supports_keyboard = true;
        capabilities_.supports_mouse = true;
      }

      const BackendCapabilities &capabilities() const override {
        return capabilities_;
      }

      BackendGamepadCreationResult create_gamepad(DeviceId /*id*/, const CreateGamepadOptions & /*options*/) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS gamepad backend is not implemented"), nullptr};
      }

      BackendKeyboardCreationResult create_keyboard(DeviceId /*id*/, const CreateKeyboardOptions &options) override {
        if (options.profile.device_type != DeviceType::keyboard) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a keyboard"), nullptr};
        }
        if (!state_->keyboard_source) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS keyboard event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosKeyboard>(state_)};
      }

      BackendMouseCreationResult create_mouse(DeviceId /*id*/, const CreateMouseOptions &options) override {
        if (options.profile.device_type != DeviceType::mouse) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a mouse"), nullptr};
        }
        if (!state_->source || !state_->mouse_event) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS mouse event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosMouse>(state_)};
      }

      BackendTouchscreenCreationResult create_touchscreen(
        DeviceId /*id*/,
        const CreateTouchscreenOptions & /*options*/
      ) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS touchscreen backend is not implemented"), nullptr};
      }

      BackendTrackpadCreationResult create_trackpad(DeviceId /*id*/, const CreateTrackpadOptions & /*options*/) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS trackpad backend is not implemented"), nullptr};
      }

      BackendPenTabletCreationResult create_pen_tablet(
        DeviceId /*id*/,
        const CreatePenTabletOptions & /*options*/
      ) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS pen tablet backend is not implemented"), nullptr};
      }

    private:
      BackendCapabilities capabilities_;
      std::shared_ptr<MacosInputState> state_ {std::make_shared<MacosInputState>()};
    };'''

new_backend = backend_classes + '''
    class MacosBackend final: public Backend {
    public:
      MacosBackend() {
        capabilities_.backend_name = "macos-coregraphics";
        capabilities_.supports_keyboard = true;
        capabilities_.supports_mouse = true;
        capabilities_.supports_pen_tablet = true;
        if (deskport::virtual_hid::Client::isAvailable()) {
          capabilities_.backend_name = "macos-corehid";
          capabilities_.supports_virtual_hid = true;
          capabilities_.supports_touchscreen = true;
          capabilities_.supports_gamepad = true;
          capabilities_.supports_output_reports = true;
        }
      }

      const BackendCapabilities &capabilities() const override {
        return capabilities_;
      }

      BackendGamepadCreationResult create_gamepad(DeviceId /*id*/, const CreateGamepadOptions &options) override {
        if (options.profile.device_type != DeviceType::gamepad) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a gamepad"), nullptr};
        }
        if (!deskport::virtual_hid::Client::isAvailable()) {
          return {OperationStatus::failure(ErrorCode::backend_unavailable, "macOS virtual HID helper is unavailable"), nullptr};
        }
        const auto slot = deskport::virtual_hid::Client::get().allocateGamepadSlot();
        if (!slot) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "allocate macOS virtual gamepad slot"), nullptr};
        }
        auto effective = profiles::dualshock4_usb();
        effective.product_id = 0x09CC;
        effective.name = options.profile.name;
        return {
          OperationStatus::success(),
          std::make_unique<MacosGamepad>(effective, *slot),
          effective
        };
      }

      BackendKeyboardCreationResult create_keyboard(DeviceId /*id*/, const CreateKeyboardOptions &options) override {
        if (options.profile.device_type != DeviceType::keyboard) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a keyboard"), nullptr};
        }
        if (!state_->keyboard_source) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS keyboard event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosKeyboard>(state_)};
      }

      BackendMouseCreationResult create_mouse(DeviceId /*id*/, const CreateMouseOptions &options) override {
        if (options.profile.device_type != DeviceType::mouse) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a mouse"), nullptr};
        }
        if (!state_->source || !state_->mouse_event) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS mouse event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosMouse>(state_)};
      }

      BackendTouchscreenCreationResult create_touchscreen(
        DeviceId /*id*/,
        const CreateTouchscreenOptions &options
      ) override {
        if (options.profile.device_type != DeviceType::touchscreen) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a touchscreen"), nullptr};
        }
        if (!deskport::virtual_hid::Client::isAvailable()) {
          return {OperationStatus::failure(ErrorCode::backend_unavailable, "macOS virtual HID helper is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosTouchscreen>(state_)};
      }

      BackendTrackpadCreationResult create_trackpad(DeviceId /*id*/, const CreateTrackpadOptions & /*options*/) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS trackpad backend is not implemented"), nullptr};
      }

      BackendPenTabletCreationResult create_pen_tablet(
        DeviceId /*id*/,
        const CreatePenTabletOptions &options
      ) override {
        if (options.profile.device_type != DeviceType::pen_tablet) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a pen tablet"), nullptr};
        }
        if (!state_->source) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosPenTablet>(state_)};
      }

    private:
      BackendCapabilities capabilities_;
      std::shared_ptr<MacosInputState> state_ {std::make_shared<MacosInputState>()};
    };'''

# Normalize CRLF before patching macos_backend.cpp if vendored file uses CRLF.
hid_path = root / hid
hid_text = hid_path.read_text()
if "\r\n" in hid_text:
    hid_text = hid_text.replace("\r\n", "\n")
    hid_path.write_text(hid_text)

patch(hid, old_backend, new_backend)

# Gate platform_caps::pen_touch on supports_touchscreen so unsigned builds
# without DeskPortVirtualHID.app do not advertise native touch and drop packets.
# Also advertise platform_caps::controller_touch whenever supports_gamepad is true
# because MacosBackend always exposes DualShock 4 over CoreHID regardless of the
# default gamepad config string.
input_cpp = root / "src/platform/macos/input.cpp"
input_text = input_cpp.read_text()
if "\r\n" in input_text:
    input_cpp.write_text(input_text.replace("\r\n", "\n"))

patch(
    "src/platform/macos/input.cpp",
    "if (capabilities.supports_gamepad && virtualhid::configured_gamepad_supports_controller_extensions()) {",
    "if (capabilities.supports_gamepad) {",
)
patch(
    "src/platform/macos/input.cpp",
    "if (config::input.native_pen_touch && (capabilities.supports_touchscreen || capabilities.supports_pen_tablet)) {",
    "if (config::input.native_pen_touch && capabilities.supports_touchscreen) {",
)

# Upstream Sunshine's input_t aggregate initializer in src/config.cpp omits
# key_rightalt_to_key_win (field 6 in src/config.h), shifting every later bool
# and zero-initializing native_pen_touch to false by default.
config_cpp = root / "src/config.cpp"
if config_cpp.exists():
    config_text = config_cpp.read_text()
    if "\r\n" in config_text:
        config_cpp.write_text(config_text.replace("\r\n", "\n"))
    patch(
        "src/config.cpp",
        "    true,  // keyboard enabled\n"
        "    true,  // mouse enabled\n"
        "    true,  // controller enabled\n"
        "    true,  // always send scancodes\n"
        "    true,  // high resolution scrolling\n"
        "    true,  // native pen/touch support\n",
        "    true,  // keyboard enabled\n"
        "    false,  // map right alt to win\n"
        "    true,  // mouse enabled\n"
        "    true,  // controller enabled\n"
        "    true,  // always send scancodes\n"
        "    true,  // high resolution scrolling\n"
        "    true,  // native pen/touch support\n",
    )
