#!/usr/bin/env python3
"""Give Linux touch/pen devices DeskPort identities and fix Nix cancel handling."""
from pathlib import Path
import sys


def replace_once(path, old, new):
    source = path.read_text()
    if new in source:
        return
    if source.count(old) != 1:
        raise SystemExit(f'Linux touch/pen anchor mismatch: {path.name}: {old[:80]!r}')
    path.write_text(source.replace(old, new, 1))


def patch_inputtino(root):
    common = root / 'src/platform/linux/input/inputtino_common.h'
    touch = root / 'src/platform/linux/input/inputtino_touch.cpp'
    pen = root / 'src/platform/linux/input/inputtino_pen.cpp'
    input_hpp = root / 'third-party/inputtino/include/inputtino/input.hpp'
    pentablet_cpp = root / 'third-party/inputtino/src/uinput/pentablet.cpp'

    replace_once(
        common,
        '#include <libevdev/libevdev.h>',
        '#include <libevdev/libevdev.h>\n#include <cstdint>\n#include <unordered_set>',
    )
    replace_once(
        common,
        '''        touch(inputtino::TouchScreen::create({
          .name = inputtino_name_for_seat("Touch passthrough"sv),
          .vendor_id = 0xBEEF,
          .product_id = 0xDEAD,
          .version = 0x111,
        })),
        pen(inputtino::PenTablet::create({
          .name = inputtino_name_for_seat("Pen passthrough"sv),
          .vendor_id = 0xBEEF,
          .product_id = 0xDEAD,
          .version = 0x111,
        }))''',
        '''        touch(inputtino::TouchScreen::create({
          // Keep DeskPort touch/pen names and VID:PID aligned across Nix and portable Linux for compositor binding.
          .name = inputtino_name_for_seat("DeskPort Touch"sv),
          .vendor_id = 0x1209,
          .product_id = 0x0004,
          .version = 0x111,
        })),
        pen(inputtino::PenTablet::create({
          .name = inputtino_name_for_seat("DeskPort Pen"sv),
          .vendor_id = 0x1209,
          .product_id = 0x0006,
          .version = 0x111,
        }))''',
    )
    replace_once(
        common,
        '''    inputtino::Result<inputtino::TouchScreen> touch;
    inputtino::Result<inputtino::PenTablet> pen;
  };''',
        '''    ~client_input_raw_t() override {
      if (touch) {
        for (const auto id : active_touches) {
          (*touch).release_finger(static_cast<int>(id));
        }
        active_touches.clear();
      }
      if (pen) {
        (*pen).set_btn(inputtino::PenTablet::PRIMARY, false);
        (*pen).set_btn(inputtino::PenTablet::SECONDARY, false);
        (*pen).set_btn(inputtino::PenTablet::TERTIARY, false);
        (*pen).place_tool(inputtino::PenTablet::SAME_AS_BEFORE, 0.0f, 0.0f, -1.0f, -1.0f, 0.0f, 0.0f);
      }
    }

    inputtino::Result<inputtino::TouchScreen> touch;
    inputtino::Result<inputtino::PenTablet> pen;
    std::unordered_set<std::uint32_t> active_touches;
  };''',
    )

    replace_once(
        touch,
        '''            (*raw->touch).place_finger(touch.pointerId, touch.x, touch.y, touch.pressureOrDistance, adjusted_angle);
            break;
          }
        case LI_TOUCH_EVENT_CANCEL:
        case LI_TOUCH_EVENT_UP:
        case LI_TOUCH_EVENT_HOVER_LEAVE:
          {
            (*raw->touch).release_finger(touch.pointerId);
            break;
          }
          // TODO: LI_TOUCH_EVENT_CANCEL_ALL''',
        '''            (*raw->touch).place_finger(touch.pointerId, touch.x, touch.y, touch.pressureOrDistance, adjusted_angle);
            raw->active_touches.insert(touch.pointerId);
            break;
          }
        case LI_TOUCH_EVENT_CANCEL:
        case LI_TOUCH_EVENT_UP:
        case LI_TOUCH_EVENT_HOVER_LEAVE:
          {
            (*raw->touch).release_finger(touch.pointerId);
            raw->active_touches.erase(touch.pointerId);
            break;
          }
        case LI_TOUCH_EVENT_CANCEL_ALL:
          {
            for (const auto id : raw->active_touches) {
              (*raw->touch).release_finger(static_cast<int>(id));
            }
            raw->active_touches.clear();
            break;
          }''',
    )

    replace_once(
        pen,
        '''      // First set the buttons
      (*raw->pen).set_btn(inputtino::PenTablet::PRIMARY, pen.penButtons & LI_PEN_BUTTON_PRIMARY);
      (*raw->pen).set_btn(inputtino::PenTablet::SECONDARY, pen.penButtons & LI_PEN_BUTTON_SECONDARY);
      (*raw->pen).set_btn(inputtino::PenTablet::TERTIARY, pen.penButtons & LI_PEN_BUTTON_TERTIARY);''',
        '''      const bool cancelled = pen.eventType == LI_TOUCH_EVENT_CANCEL || pen.eventType == LI_TOUCH_EVENT_CANCEL_ALL;
      const auto buttons = cancelled ? 0 : pen.penButtons;
      // First set the buttons
      (*raw->pen).set_btn(inputtino::PenTablet::PRIMARY, buttons & LI_PEN_BUTTON_PRIMARY);
      (*raw->pen).set_btn(inputtino::PenTablet::SECONDARY, buttons & LI_PEN_BUTTON_SECONDARY);
      (*raw->pen).set_btn(inputtino::PenTablet::TERTIARY, buttons & LI_PEN_BUTTON_TERTIARY);''',
    )
    replace_once(
        pen,
        '      (*raw->pen).place_tool(tool, pen.x, pen.y, is_touching ? pen.pressureOrDistance : -1, is_touching ? -1 : pen.pressureOrDistance, tilt_x, tilt_y);',
        '      const bool leaving = cancelled || pen.eventType == LI_TOUCH_EVENT_HOVER_LEAVE;\n'
        '      const int pen_rotation = rotation != LI_ROT_UNKNOWN ? static_cast<int>(rotation) : -1;\n'
        '      (*raw->pen).place_tool(tool, pen.x, pen.y, is_touching ? pen.pressureOrDistance : -1.0f, (is_touching || leaving) ? -1.0f : pen.pressureOrDistance, tilt_x, tilt_y, pen_rotation);',
    )

    if input_hpp.is_file():
        replace_once(
            input_hpp,
            '  void place_tool(TOOL_TYPE tool_type, float x, float y, float pressure, float distance, float tilt_x, float tilt_y);',
            '  void place_tool(TOOL_TYPE tool_type, float x, float y, float pressure, float distance, float tilt_x, float tilt_y, int rotation = -1);',
        )

    if pentablet_cpp.is_file():
        replace_once(
            pentablet_cpp,
            '''  libevdev_enable_event_code(dev, EV_ABS, ABS_TILT_X, &abs_tilt);
  libevdev_enable_event_code(dev, EV_ABS, ABS_TILT_Y, &abs_tilt);''',
            '''  libevdev_enable_event_code(dev, EV_ABS, ABS_TILT_X, &abs_tilt);
  libevdev_enable_event_code(dev, EV_ABS, ABS_TILT_Y, &abs_tilt);
  input_absinfo abs_rotation{0, 0, 359, 0, 0, 0};
  libevdev_enable_event_code(dev, EV_ABS, ABS_Z, &abs_rotation);''',
        )
        replace_once(
            pentablet_cpp,
            '''void PenTablet::place_tool(
    PenTablet::TOOL_TYPE tool_type, float x, float y, float pressure, float distance, float tilt_x, float tilt_y) {
  if (auto tablet = _state->pen_tablet.get()) {
    if (tool_type != PenTablet::SAME_AS_BEFORE && tool_type != _state->last_tool) {
      libevdev_uinput_write_event(tablet, EV_KEY, tool_to_linux.at(tool_type), 1);

      if (_state->last_tool != PenTablet::SAME_AS_BEFORE)
        libevdev_uinput_write_event(tablet, EV_KEY, tool_to_linux.at(_state->last_tool), 0);

      _state->last_tool = tool_type;
    }

    int scaled_x = (int)std::lround(MAX_X * x);
    int scaled_y = (int)std::lround(MAX_Y * y);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_X, scaled_x);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_Y, scaled_y);

    if (pressure >= 0) {
      int scaled_pressure = (int)std::lround(pressure * PRESSURE_MAX);
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_PRESSURE, scaled_pressure);
      // when there's pressure, the tool must be touching the tablet
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_DISTANCE, 0);
    }

    if (distance >= 0) {
      int scaled_distance = (int)std::lround(distance * DISTANCE_MAX);
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_DISTANCE, scaled_distance);
      // when there's distance, the tool can't be touching the tablet
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_PRESSURE, 0);
    }

    auto scaled_tilt_x = std::clamp(tilt_x, -90.0f, 90.0f);
    scaled_tilt_x = deg2rad(scaled_tilt_x * RESOLUTION);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_TILT_X, (int)std::lround(scaled_tilt_x));

    auto scaled_tilt_y = std::clamp(tilt_y, -90.0f, 90.0f);
    scaled_tilt_y = deg2rad(scaled_tilt_y * RESOLUTION);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_TILT_Y, (int)std::lround(scaled_tilt_y));

    libevdev_uinput_write_event(tablet, EV_SYN, SYN_REPORT, 0);
  }
}''',
            '''void PenTablet::place_tool(
    PenTablet::TOOL_TYPE tool_type, float x, float y, float pressure, float distance, float tilt_x, float tilt_y, int rotation) {
  if (auto tablet = _state->pen_tablet.get()) {
    if (pressure < 0.0f && distance < 0.0f) {
      libevdev_uinput_write_event(tablet, EV_KEY, BTN_TOUCH, 0);
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_PRESSURE, 0);
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_DISTANCE, 0);
      if (_state->last_tool != PenTablet::SAME_AS_BEFORE) {
        libevdev_uinput_write_event(tablet, EV_KEY, tool_to_linux.at(_state->last_tool), 0);
        _state->last_tool = PenTablet::SAME_AS_BEFORE;
      }
      libevdev_uinput_write_event(tablet, EV_SYN, SYN_REPORT, 0);
      return;
    }

    if (tool_type != PenTablet::SAME_AS_BEFORE && tool_type != _state->last_tool) {
      libevdev_uinput_write_event(tablet, EV_KEY, tool_to_linux.at(tool_type), 1);

      if (_state->last_tool != PenTablet::SAME_AS_BEFORE)
        libevdev_uinput_write_event(tablet, EV_KEY, tool_to_linux.at(_state->last_tool), 0);

      _state->last_tool = tool_type;
    }

    int scaled_x = (int)std::lround(MAX_X * x);
    int scaled_y = (int)std::lround(MAX_Y * y);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_X, scaled_x);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_Y, scaled_y);

    if (pressure >= 0) {
      int scaled_pressure = (int)std::lround(pressure * PRESSURE_MAX);
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_PRESSURE, scaled_pressure);
      // when there's pressure, the tool must be touching the tablet
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_DISTANCE, 0);
      libevdev_uinput_write_event(tablet, EV_KEY, BTN_TOUCH, pressure > 0.0f ? 1 : 0);
    }

    if (distance >= 0) {
      int scaled_distance = (int)std::lround(distance * DISTANCE_MAX);
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_DISTANCE, scaled_distance);
      // when there's distance, the tool can't be touching the tablet
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_PRESSURE, 0);
      libevdev_uinput_write_event(tablet, EV_KEY, BTN_TOUCH, 0);
    }

    auto scaled_tilt_x = std::clamp(tilt_x, -90.0f, 90.0f);
    scaled_tilt_x = deg2rad(scaled_tilt_x * RESOLUTION);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_TILT_X, (int)std::lround(scaled_tilt_x));

    auto scaled_tilt_y = std::clamp(tilt_y, -90.0f, 90.0f);
    scaled_tilt_y = deg2rad(scaled_tilt_y * RESOLUTION);
    libevdev_uinput_write_event(tablet, EV_ABS, ABS_TILT_Y, (int)std::lround(scaled_tilt_y));

    if (rotation >= 0) {
      libevdev_uinput_write_event(tablet, EV_ABS, ABS_Z, rotation % 360);
    }

    libevdev_uinput_write_event(tablet, EV_SYN, SYN_REPORT, 0);
  }
}''',
        )


def patch_virtualhid(root):
    virtualhid = root / 'src/platform/virtualhid_input.cpp'
    replace_once(
        virtualhid,
        '      options.profile = lvh::profiles::touchscreen();',
        '''      options.profile = lvh::profiles::touchscreen();
#ifdef __linux__
      // Use the same evdev identity as the Nix host for compositor output binding.
      options.profile.name = "DeskPort Touch";
#endif''',
    )
    replace_once(
        virtualhid,
        '      options.profile = lvh::profiles::pen_tablet();',
        '''      options.profile = lvh::profiles::pen_tablet();
#ifdef __linux__
      // Use the same evdev identity as the Nix host for compositor output binding.
      options.profile.name = "DeskPort Pen";
#endif''',
    )


def patch_touch(root):
    inputtino = root / 'src/platform/linux/input/inputtino_common.h'
    virtualhid = root / 'src/platform/virtualhid_input.cpp'
    if inputtino.is_file():
        patch_inputtino(root)
    elif virtualhid.is_file():
        patch_virtualhid(root)
    else:
        raise SystemExit('Unsupported Linux host touch/pen backend')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit(f'Usage: {sys.argv[0]} HOST_SOURCE')
    patch_touch(Path(sys.argv[1]))
