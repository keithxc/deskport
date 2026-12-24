#!/usr/bin/env python3
"""Propagate pen barrel rotation, proximity-out, eraser inversion, and independent barrel buttons."""
from pathlib import Path
import sys


def replace_once(path: Path, old: str, new: str) -> None:
    source = path.read_text()
    if '\r\n' in source:
        source = source.replace('\r\n', '\n')
    if new in source:
        return
    if source.count(old) != 1:
        raise SystemExit(f'Pen fidelity anchor mismatch: {path.name}: {old[:80]!r}')
    path.write_text(source.replace(old, new, 1))


def patch_pen_fidelity(root: Path) -> None:
    types_hpp = root / 'third-party/libvirtualhid/src/include/libvirtualhid/types.hpp'
    vhid_input = root / 'src/platform/virtualhid_input.cpp'
    win_backend = root / 'third-party/libvirtualhid/src/platform/windows/windows_backend.cpp'
    linux_backend = root / 'third-party/libvirtualhid/src/platform/linux/uhid_backend.cpp'

    replace_once(
        types_hpp,
        '''    /**
     * @brief Y-axis tilt in degrees.
     */
    float tilt_y = 0.0F;

    /**
     * @brief Pointer transition represented by this tool state.
     */''',
        '''    /**
     * @brief Y-axis tilt in degrees.
     */
    float tilt_y = 0.0F;

    /**
     * @brief Barrel rotation in degrees `[0, 359]`, or negative when unknown.
     */
    std::int32_t rotation = -1;

    /**
     * @brief Pointer transition represented by this tool state.
     */''',
    )

    replace_once(
        vhid_input,
        '    if (pen.eventType == LI_TOUCH_EVENT_CANCEL_ALL) {',
        '    if (pen.eventType == LI_TOUCH_EVENT_CANCEL || pen.eventType == LI_TOUCH_EVENT_CANCEL_ALL) {',
    )
    replace_once(
        vhid_input,
        '''    state.tilt_x = tilt_x;
    state.tilt_y = tilt_y;
    state.transition = transition;''',
        '''    state.tilt_x = tilt_x;
    state.tilt_y = tilt_y;
    state.rotation = rotation != LI_ROT_UNKNOWN ? static_cast<std::int32_t>(rotation) : -1;
    state.transition = transition;''',
    )

    if win_backend.is_file():
        replace_once(
            win_backend,
            '''        if (state.tilt_x != 0.0F || state.tilt_y != 0.0F) {
          pen_info.penMask |= PEN_MASK_TILT_X | PEN_MASK_TILT_Y;
          pen_info.tiltX = static_cast<INT32>(std::lround(std::clamp(state.tilt_x, -90.0F, 90.0F)));
          pen_info.tiltY = static_cast<INT32>(std::lround(std::clamp(state.tilt_y, -90.0F, 90.0F)));
        } else {
          pen_info.tiltX = 0;
          pen_info.tiltY = 0;
        }
        if (barrel_pressed_) {
          pen_info.penFlags |= PEN_FLAG_BARREL;
        } else {
          pen_info.penFlags &= ~PEN_FLAG_BARREL;
        }''',
            '''        if (state.tilt_x != 0.0F || state.tilt_y != 0.0F) {
          pen_info.penMask |= PEN_MASK_TILT_X | PEN_MASK_TILT_Y;
          pen_info.tiltX = static_cast<INT32>(std::lround(std::clamp(state.tilt_x, -90.0F, 90.0F)));
          pen_info.tiltY = static_cast<INT32>(std::lround(std::clamp(state.tilt_y, -90.0F, 90.0F)));
        } else {
          pen_info.tiltX = 0;
          pen_info.tiltY = 0;
        }
        if (state.rotation >= 0) {
          pen_info.penMask |= PEN_MASK_ROTATION;
          pen_info.rotation = static_cast<UINT32>(state.rotation % 360);
        } else {
          pen_info.rotation = 0;
        }
        if (barrel_buttons_ != 0U) {
          pen_info.penFlags |= PEN_FLAG_BARREL;
        } else {
          pen_info.penFlags &= ~PEN_FLAG_BARREL;
        }''',
        )
        replace_once(
            win_backend,
            '''      OperationStatus button(PenButton /*button*/, bool pressed) override {
        using enum ErrorCode;

        const auto lock = lock_device();
        if (!is_open_locked()) {
          return OperationStatus::failure(device_closed, "Windows pen tablet is closed");
        }

        barrel_pressed_ = pressed;
        if (barrel_pressed_) {
          pointer_.penInfo.penFlags |= PEN_FLAG_BARREL;
        } else {
          pointer_.penInfo.penFlags &= ~PEN_FLAG_BARREL;
        }''',
            '''      OperationStatus button(PenButton button, bool pressed) override {
        using enum ErrorCode;

        const auto lock = lock_device();
        if (!is_open_locked()) {
          return OperationStatus::failure(device_closed, "Windows pen tablet is closed");
        }

        const auto mask = barrel_button_mask(button);
        if (pressed) {
          barrel_buttons_ |= mask;
        } else {
          barrel_buttons_ &= ~mask;
        }
        if (barrel_buttons_ != 0U) {
          pointer_.penInfo.penFlags |= PEN_FLAG_BARREL;
        } else {
          pointer_.penInfo.penFlags &= ~PEN_FLAG_BARREL;
        }''',
        )
        replace_once(
            win_backend,
            '''      static void update_tool_flags(POINTER_PEN_INFO &pen_info, PenToolType tool) {
        switch (tool) {
          case PenToolType::eraser:
            pen_info.penFlags |= PEN_FLAG_ERASER;
            break;
          case PenToolType::unchanged:
            break;
          default:
            pen_info.penFlags &= ~PEN_FLAG_ERASER;
            break;
        }
      }''',
            '''      static constexpr std::uint32_t barrel_button_mask(PenButton button) {
        switch (button) {
          case PenButton::primary:
            return 0x01U;
          case PenButton::secondary:
            return 0x02U;
          case PenButton::tertiary:
            return 0x04U;
        }
        return 0U;
      }

      static void update_tool_flags(POINTER_PEN_INFO &pen_info, PenToolType tool) {
        switch (tool) {
          case PenToolType::eraser:
            pen_info.penFlags |= PEN_FLAG_INVERTED | PEN_FLAG_ERASER;
            break;
          case PenToolType::unchanged:
            break;
          default:
            pen_info.penFlags &= ~(PEN_FLAG_INVERTED | PEN_FLAG_ERASER);
            break;
        }
      }''',
        )
        replace_once(
            win_backend,
            '      bool barrel_pressed_ = false;',
            '      std::uint32_t barrel_buttons_ = 0U;',
        )

    if linux_backend.is_file():
        replace_once(
            linux_backend,
            '''      auto tilt_y = make_absinfo(-90, 90, 0, 0, tablet_resolution);
      if (const auto status = enable_evdev_code(device, EV_ABS, ABS_TILT_Y, "pen tablet absolute axis", &tilt_y); !status.ok()) {
        return status;
      }''',
            '''      auto tilt_y = make_absinfo(-90, 90, 0, 0, tablet_resolution);
      if (const auto status = enable_evdev_code(device, EV_ABS, ABS_TILT_Y, "pen tablet absolute axis", &tilt_y); !status.ok()) {
        return status;
      }
      auto rotation = make_absinfo(0, 359, 0, 0, 0);
      if (const auto status = enable_evdev_code(device, EV_ABS, ABS_Z, "pen tablet rotation axis", &rotation); !status.ok()) {
        return status;
      }''',
        )
        replace_once(
            linux_backend,
            '''      OperationStatus place_tool(const PenToolState &state) override {
        if (!is_open()) {
          return OperationStatus::failure(ErrorCode::device_closed, "uinput pen tablet is closed");
        }

        if (const auto status = update_pen_tool(state.tool); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_position(state); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_pressure(state.pressure); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_distance(state.distance); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_tilt(state); !status.ok()) {
          return status;
        }
        return sync();
      }''',
            '''      OperationStatus place_tool(const PenToolState &state) override {
        if (!is_open()) {
          return OperationStatus::failure(ErrorCode::device_closed, "uinput pen tablet is closed");
        }

        if (state.transition == PointerTransition::leave || state.transition == PointerTransition::cancel) {
          if (const auto status = emit_event(EV_KEY, BTN_TOUCH, 0); !status.ok()) {
            return status;
          }
          if (const auto status = emit_event(EV_ABS, ABS_PRESSURE, 0); !status.ok()) {
            return status;
          }
          if (const auto status = emit_event(EV_ABS, ABS_DISTANCE, 0); !status.ok()) {
            return status;
          }
          if (last_tool_ != PenToolType::unchanged) {
            if (const auto status = emit_pen_tool(last_tool_, 0); !status.ok()) {
              return status;
            }
            last_tool_ = PenToolType::unchanged;
          }
          return sync();
        }

        if (const auto status = update_pen_tool(state.tool); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_position(state); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_pressure(state.pressure); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_distance(state.distance); !status.ok()) {
          return status;
        }
        if (const auto status = emit_pen_tilt(state); !status.ok()) {
          return status;
        }
        if (state.rotation >= 0) {
          if (const auto status = emit_event(EV_ABS, ABS_Z, state.rotation % 360); !status.ok()) {
            return status;
          }
        }
        return sync();
      }''',
        )


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit(f'Usage: {sys.argv[0]} HOST_SOURCE')
    patch_pen_fidelity(Path(sys.argv[1]))
