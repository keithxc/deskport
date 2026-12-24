// SPDX-License-Identifier: GPL-3.0-or-later
// Embedded into libvirtualhid macos_backend.cpp by host/overlays/patch-host-macos-virtualhid.py.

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
