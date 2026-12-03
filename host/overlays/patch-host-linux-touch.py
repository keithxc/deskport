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

    replace_once(
        common,
        '#include <libevdev/libevdev.h>',
        '#include <libevdev/libevdev.h>\n#include <cstdint>\n#include <unordered_set>',
    )
    replace_once(
        common,
        '.name = inputtino_name_for_seat("Touch passthrough"sv),',
        '// Keep the receiving touch device identifiable for compositor output binding.\n'
        '          .name = inputtino_name_for_seat("DeskPort Touch"sv),',
    )
    replace_once(
        common,
        '.name = inputtino_name_for_seat("Pen passthrough"sv),',
        '// Keep the receiving pen device identifiable for compositor output binding.\n'
        '          .name = inputtino_name_for_seat("DeskPort Pen"sv),',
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
        '      const float distance = (cancelled || pen.eventType == LI_TOUCH_EVENT_HOVER_LEAVE) ? 0.0f : pen.pressureOrDistance;\n'
        '      (*raw->pen).place_tool(tool, pen.x, pen.y, is_touching ? pen.pressureOrDistance : -1, is_touching ? -1 : distance, tilt_x, tilt_y);',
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
