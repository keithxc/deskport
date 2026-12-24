#!/usr/bin/env python3
"""Check Linux touch/pen identities, Nix cancel-all handling, and output mapping helpers."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import hashlib
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / 'host/overlays/patch-host-linux-touch.py'
PEN_FIDELITY_PATCH = ROOT / 'host/overlays/patch-host-pen-fidelity.py'
NIX_COMMON = 'src/platform/linux/input/inputtino_common.h'
NIX_TOUCH = 'src/platform/linux/input/inputtino_touch.cpp'
NIX_PEN = 'src/platform/linux/input/inputtino_pen.cpp'
NIX_INPUT_HPP = 'third-party/inputtino/include/inputtino/input.hpp'
NIX_PENTABLET_CPP = 'third-party/inputtino/src/uinput/pentablet.cpp'
PORTABLE_INPUT = 'src/platform/virtualhid_input.cpp'
PORTABLE_TYPES = 'third-party/libvirtualhid/src/include/libvirtualhid/types.hpp'
PORTABLE_WIN = 'third-party/libvirtualhid/src/platform/windows/windows_backend.cpp'
PORTABLE_UHID = 'third-party/libvirtualhid/src/platform/linux/uhid_backend.cpp'
PROFILES = 'third-party/libvirtualhid/src/core/profiles.cpp'


def extract(manifest_name, destination, names):
    vendor = ROOT / 'host/vendor'
    manifest = json.loads((vendor / manifest_name).read_text())
    archive = vendor / manifest['archive']
    assert hashlib.sha256(archive.read_bytes()).hexdigest() == manifest['sha256']
    with tarfile.open(archive) as source:
        for name in names:
            matches = [m for m in source.getmembers()
                       if m.name == name or m.name.endswith('/' + name)]
            assert len(matches) == 1 and matches[0].isfile(), name
            path = destination / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(source.extractfile(matches[0]).read())


def section(source, start, end):
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


def compile_and_run(work, label, source, flags=(), extra_sources=(), expected=0):
    unit, binary = work / (label + '.cpp'), work / label
    unit.write_text(source)
    command = shlex.split(os.environ.get('CXX', 'c++'))
    subprocess.run(command + ['-std=c++20', '-Wall', '-Wextra', '-Werror',
                             *flags, str(unit), *map(str, extra_sources),
                             '-o', str(binary)], check=True)
    result = subprocess.run([str(binary)])
    assert result.returncode == expected, (label, result.returncode, expected)


def test_nix(work):
    extract('sunshine-nix.json', work, [
        NIX_COMMON, NIX_TOUCH, NIX_PEN,
        'src/platform/linux/input/inputtino_touch.h',
        'src/platform/linux/input/inputtino_pen.h',
        NIX_INPUT_HPP,
        NIX_PENTABLET_CPP,
        'third-party/inputtino/include/inputtino/result.hpp',
    ])
    orig_common = (work / NIX_COMMON).read_text()
    orig_touch = (work / NIX_TOUCH).read_text()
    orig_pen = (work / NIX_PEN).read_text()
    orig_hpp = (work / NIX_INPUT_HPP).read_text()
    orig_pt = (work / NIX_PENTABLET_CPP).read_text()

    subprocess.run([sys.executable, str(PATCH), str(work)], check=True)
    patched_common = (work / NIX_COMMON).read_text()
    patched_touch = (work / NIX_TOUCH).read_text()
    patched_pen = (work / NIX_PEN).read_text()
    patched_hpp = (work / NIX_INPUT_HPP).read_text()
    patched_pt = (work / NIX_PENTABLET_CPP).read_text()
    assert patched_common != orig_common
    assert patched_touch != orig_touch
    assert patched_pen != orig_pen
    assert patched_hpp != orig_hpp
    assert patched_pt != orig_pt
    assert 'ABS_Z' in patched_pt and 'BTN_TOUCH' in patched_pt
    assert 'int rotation = -1' in patched_hpp
    assert '.vendor_id = 0x1209' in patched_common
    assert '.product_id = 0x0004' in patched_common
    assert '.product_id = 0x0006' in patched_common

    # Idempotency check.
    subprocess.run([sys.executable, str(PATCH), str(work)], check=True)
    assert (work / NIX_COMMON).read_text() == patched_common
    assert (work / NIX_TOUCH).read_text() == patched_touch
    assert (work / NIX_PEN).read_text() == patched_pen
    assert (work / NIX_INPUT_HPP).read_text() == patched_hpp
    assert (work / NIX_PENTABLET_CPP).read_text() == patched_pt

    # Drift check on touch anchor.
    drift = orig_touch.replace('// TODO: LI_TOUCH_EVENT_CANCEL_ALL', '// drifted')
    (work / NIX_COMMON).write_text(orig_common)
    (work / NIX_TOUCH).write_text(drift)
    (work / NIX_PEN).write_text(orig_pen)
    (work / NIX_INPUT_HPP).write_text(orig_hpp)
    (work / NIX_PENTABLET_CPP).write_text(orig_pt)
    res = subprocess.run([sys.executable, str(PATCH), str(work)], capture_output=True, text=True)
    assert res.returncode != 0 and 'anchor mismatch' in res.stderr

    # Restore patched files for behavioral C++ verification.
    (work / NIX_COMMON).write_text(patched_common)
    (work / NIX_TOUCH).write_text(patched_touch)
    (work / NIX_PEN).write_text(patched_pen)
    (work / NIX_INPUT_HPP).write_text(patched_hpp)
    (work / NIX_PENTABLET_CPP).write_text(patched_pt)

    assert 'inputtino_name_for_seat("DeskPort Touch"sv)' in patched_common
    assert 'inputtino_name_for_seat("DeskPort Pen"sv)' in patched_common
    assert 'Touch passthrough' not in patched_common
    assert 'Pen passthrough' not in patched_common

    # Compile and exercise the actual patched touch/pen update functions with stub inputtino.
    stub_dir = work / 'stub'
    for rel, body in {
        'boost/locale.hpp': '// stub\n',
        'libevdev/libevdev.h': '// stub\n',
        'src/config.h': '// stub\n',
        'src/logging.h': '#include <sstream>\n#define BOOST_LOG(x) std::ostringstream()\n',
        'src/utility.h': '// stub\n',
        'src/platform/linux/input/inputtino_seat.h': '''#pragma once
#include <string>
namespace platf::inputtino_seat { inline std::string seat; inline std::string get_target_seat() { return seat; } }
''',
        'src/platform/common.h': '''#pragma once
#include <cstdint>
#include <memory>
#define MAX_GAMEPADS 4
#define LI_TOUCH_EVENT_HOVER 0x00
#define LI_TOUCH_EVENT_DOWN 0x01
#define LI_TOUCH_EVENT_UP 0x02
#define LI_TOUCH_EVENT_MOVE 0x03
#define LI_TOUCH_EVENT_CANCEL 0x04
#define LI_TOUCH_EVENT_HOVER_LEAVE 0x06
#define LI_TOUCH_EVENT_CANCEL_ALL 0x07
#define LI_ROT_UNKNOWN 0xFFFF
#define LI_TILT_UNKNOWN 0xFF
#define LI_TOOL_TYPE_PEN 0x01
#define LI_TOOL_TYPE_ERASER 0x02
#define LI_PEN_BUTTON_PRIMARY 0x01
#define LI_PEN_BUTTON_SECONDARY 0x02
#define LI_PEN_BUTTON_TERTIARY 0x04
namespace platf {
struct deinit_t { virtual ~deinit_t() = default; };
using client_input_t = deinit_t;
using input_t = std::shared_ptr<void>;
struct gamepad_feedback_msg_t {};
struct touch_port_t { int offset_x, offset_y, width, height; };
struct touch_input_t { uint8_t eventType; uint16_t rotation; uint32_t pointerId; float x, y, pressureOrDistance, contactAreaMajor, contactAreaMinor; };
struct pen_input_t { uint8_t eventType, toolType, penButtons, tilt; uint16_t rotation; float x, y, pressureOrDistance, contactAreaMajor, contactAreaMinor; };
}
''',
        'inputtino/input.hpp': '''#pragma once
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <variant>
#include <vector>
namespace inputtino {
struct DeviceDefinition { std::string name; uint16_t vendor_id; uint16_t product_id; uint16_t version; };
template<typename T> class Result {
  T val;
public:
  Result(T v) : val(std::move(v)) {}
  explicit operator bool() const { return true; }
  T& operator*() { return val; }
  std::string getErrorMessage() const { return {}; }
};
struct Mouse { static Result<Mouse> create(DeviceDefinition) { return Mouse{}; } };
struct Keyboard { static Result<Keyboard> create(DeviceDefinition) { return Keyboard{}; } };
struct XboxOneJoypad {}; struct SwitchJoypad {}; struct PS5Joypad {};
struct TouchScreen {
  std::string created_name;
  uint16_t vendor_id = 0;
  uint16_t product_id = 0;
  std::set<int> pressed;
  static Result<TouchScreen> create(DeviceDefinition d) { TouchScreen t; t.created_name = d.name; t.vendor_id = d.vendor_id; t.product_id = d.product_id; return t; }
  void place_finger(int id, float, float, float, int) { pressed.insert(id); }
  void release_finger(int id) { pressed.erase(id); }
};
struct PenTablet {
  enum TOOL_TYPE { PEN, ERASER, SAME_AS_BEFORE };
  enum BTN_TYPE { PRIMARY, SECONDARY, TERTIARY };
  std::string created_name;
  uint16_t vendor_id = 0;
  uint16_t product_id = 0;
  bool btn[3] = {false, false, false};
  float last_pressure = 0.0f;
  float last_distance = 0.0f;
  int last_rotation = -1;
  static Result<PenTablet> create(DeviceDefinition d) { PenTablet p; p.created_name = d.name; p.vendor_id = d.vendor_id; p.product_id = d.product_id; return p; }
  void set_btn(BTN_TYPE b, bool v) { btn[b] = v; }
  void place_tool(TOOL_TYPE, float, float, float p, float d, float, float, int rot = -1) { last_pressure = p; last_distance = d; last_rotation = rot; }
};
}
''',
    }.items():
        p = stub_dir / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(body)

    harness = '''
#include "src/platform/linux/input/inputtino_touch.h"
#include "src/platform/linux/input/inputtino_pen.h"
#include <cassert>

int main() {
  platf::input_t dummy;
  platf::touch_port_t port{0, 0, 1920, 1080};
  {
    platf::client_input_raw_t raw(dummy);
    assert((*raw.touch).created_name == "DeskPort Touch");
    assert((*raw.touch).vendor_id == 0x1209 && (*raw.touch).product_id == 0x0004);
    assert((*raw.pen).created_name == "DeskPort Pen");
    assert((*raw.pen).vendor_id == 0x1209 && (*raw.pen).product_id == 0x0006);

    // Multi-touch down (3 fingers) + CANCEL_ALL releases every active contact.
    for (uint32_t id : {1u, 2u, 3u}) {
      platf::touch::update(&raw, port, {LI_TOUCH_EVENT_DOWN, LI_ROT_UNKNOWN, id, 0.2f * id, 0.5f, 0.8f, 0.0f, 0.0f});
    }
    assert((*raw.touch).pressed.size() == 3);
    platf::touch::update(&raw, port, {LI_TOUCH_EVENT_CANCEL_ALL, LI_ROT_UNKNOWN, 0, 0, 0, 0, 0, 0});
    assert((*raw.touch).pressed.empty());
    assert(raw.active_touches.empty());

    // Pen down with primary barrel button + rotation, then CANCEL clears button and signals proximity-out (-1, -1).
    platf::pen::update(&raw, port, {LI_TOUCH_EVENT_DOWN, LI_TOOL_TYPE_PEN, LI_PEN_BUTTON_PRIMARY, 15, 270, 0.5f, 0.5f, 0.7f, 0, 0});
    assert((*raw.pen).btn[inputtino::PenTablet::PRIMARY]);
    assert((*raw.pen).last_pressure > 0.5f && (*raw.pen).last_rotation == 270);
    platf::pen::update(&raw, port, {LI_TOUCH_EVENT_HOVER, LI_TOOL_TYPE_PEN, 0, 20, 90, 0.5f, 0.5f, 0.25f, 0, 0});
    assert((*raw.pen).last_pressure < 0.0f && (*raw.pen).last_distance > 0.2f && (*raw.pen).last_rotation == 90);
    platf::pen::update(&raw, port, {LI_TOUCH_EVENT_CANCEL, LI_TOOL_TYPE_PEN, LI_PEN_BUTTON_PRIMARY, LI_TILT_UNKNOWN, LI_ROT_UNKNOWN, 0.5f, 0.5f, 0.7f, 0, 0});
    assert(!(*raw.pen).btn[inputtino::PenTablet::PRIMARY]);
    assert((*raw.pen).last_pressure < 0.0f && (*raw.pen).last_distance < 0.0f && (*raw.pen).last_rotation == -1);

    // Seat suffix formatting stays aligned with DeskPort Keyboard.
    platf::inputtino_seat::seat = "seat1";
    platf::client_input_raw_t seated(dummy);
    assert((*seated.touch).created_name == "DeskPort Touch (seat1)");
    assert((*seated.pen).created_name == "DeskPort Pen (seat1)");
    platf::inputtino_seat::seat.clear();
  }
  return 0;
}
'''
    compile_and_run(
        work, 'nix-touch-pen', harness,
        flags=['-Wno-unused-parameter', '-I' + str(stub_dir), '-I' + str(work), '-I' + str(work / 'src/platform/linux/input')],
        extra_sources=[work / NIX_TOUCH, work / NIX_PEN],
        expected=0,
    )


def test_portable(work):
    extract('sunshine.json', work, [
        PORTABLE_INPUT, PROFILES,
        PORTABLE_TYPES, PORTABLE_WIN, PORTABLE_UHID,
        'third-party/libvirtualhid/src/include/libvirtualhid/profiles.hpp',
    ])
    orig = (work / PORTABLE_INPUT).read_text()
    subprocess.run([sys.executable, str(PATCH), str(work)], check=True)
    patched = (work / PORTABLE_INPUT).read_text()
    assert patched != orig
    subprocess.run([sys.executable, str(PATCH), str(work)], check=True)
    assert (work / PORTABLE_INPUT).read_text() == patched

    # Apply cross-platform pen fidelity overlay (types, virtualhid_input, windows_backend, uhid_backend).
    orig_types = (work / PORTABLE_TYPES).read_text()
    orig_win = (work / PORTABLE_WIN).read_text()
    orig_uhid = (work / PORTABLE_UHID).read_text()
    subprocess.run([sys.executable, str(PEN_FIDELITY_PATCH), str(work)], check=True)
    patched_types = (work / PORTABLE_TYPES).read_text()
    patched_win = (work / PORTABLE_WIN).read_text()
    patched_uhid = (work / PORTABLE_UHID).read_text()
    patched_input = (work / PORTABLE_INPUT).read_text()
    assert 'std::int32_t rotation = -1;' in patched_types
    assert 'state.rotation = rotation != LI_ROT_UNKNOWN' in patched_input
    assert 'pen.eventType == LI_TOUCH_EVENT_CANCEL || pen.eventType == LI_TOUCH_EVENT_CANCEL_ALL' in patched_input
    assert 'PEN_MASK_ROTATION' in patched_win and 'PEN_FLAG_INVERTED | PEN_FLAG_ERASER' in patched_win
    assert 'barrel_buttons_' in patched_win and 'barrel_pressed_' not in patched_win
    assert 'ABS_Z' in patched_uhid and 'PointerTransition::leave || state.transition == PointerTransition::cancel' in patched_uhid

    # Idempotency check for pen fidelity overlay.
    subprocess.run([sys.executable, str(PEN_FIDELITY_PATCH), str(work)], check=True)
    assert (work / PORTABLE_TYPES).read_text() == patched_types
    assert (work / PORTABLE_WIN).read_text() == patched_win
    assert (work / PORTABLE_UHID).read_text() == patched_uhid
    assert (work / PORTABLE_INPUT).read_text() == patched_input

    # Drift check for pen fidelity overlay.
    drift_work = work / 'drift-pen'
    drift_work.mkdir()
    for rel, text in [(PORTABLE_TYPES, orig_types.replace('float tilt_y = 0.0F;', 'float drifted_tilt = 0.0F;')),
                      (PORTABLE_INPUT, orig), (PORTABLE_WIN, orig_win), (PORTABLE_UHID, orig_uhid)]:
        p = drift_work / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    drift_res = subprocess.run([sys.executable, str(PEN_FIDELITY_PATCH), str(drift_work)], capture_output=True, text=True)
    assert drift_res.returncode != 0 and 'anchor mismatch' in drift_res.stderr

    block = section(patched, '  client_context_t::client_context_t(input_context_t &input):',
                    '  std::unique_ptr<lvh::Runtime> create_runtime(')
    touch_opts = section(block, '      lvh::CreateTouchscreenOptions options;', '      auto created =')
    pen_opts = section(block, '      lvh::CreatePenTabletOptions options;', '      auto created =')

    preamble = '#include <libvirtualhid/profiles.hpp>\n#include <string>\n'
    for label, linux in [('linux', True), ('nonlinux', False)]:
        platform = '\n#undef __linux__\n' + ('#define __linux__ 1\n' if linux else '')
        harness = preamble + platform + f'''
lvh::CreateTouchscreenOptions make_touch() {{
{touch_opts}
  return options;
}}
lvh::CreatePenTabletOptions make_pen() {{
{pen_opts}
  return options;
}}
int main() {{
  const auto touch = make_touch();
  const auto pen = make_pen();
  const auto baseTouch = lvh::profiles::touchscreen();
  const auto basePen = lvh::profiles::pen_tablet();
#ifdef __linux__
  if (touch.profile.name != "DeskPort Touch") return 41;
  if (pen.profile.name != "DeskPort Pen") return 42;
#else
  if (touch.profile.name != baseTouch.name) return 41;
  if (pen.profile.name != basePen.name) return 42;
#endif
  if (touch.stable_id != "sunshine-touchscreen" || pen.stable_id != "sunshine-pen-tablet") return 43;
  return 0;
}}
'''
        compile_and_run(
            work, 'portable-' + label, harness,
            flags=['-I' + str(work / 'third-party/libvirtualhid/src/include')],
            extra_sources=[work / PROFILES],
            expected=0,
        )


def main():
    output = os.environ.get('DESKPORT_TEST_DIR') or os.environ.get('TMPDIR')
    if not output:
        checkout = subprocess.check_output(
            ['bash', str(ROOT / 'scripts/build-paths.sh'), 'checkout'], text=True).strip()
        run = 'linux-touch-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ') + f'-{os.getpid()}'
        output = str(Path(checkout) / 'runs.noindex' / run / 'linux-nix/tests')
    Path(output).mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='linux-touch-', dir=output) as temporary:
        work = Path(temporary)
        test_nix(work / 'nix')
        test_portable(work / 'portable')
        missing = subprocess.run([sys.executable, str(PATCH), str(work / 'unsupported')],
                                 capture_output=True, text=True)
        assert missing.returncode != 0 and 'Unsupported' in missing.stderr
    print('PASS: Linux touch/pen identities, Nix LI_TOUCH_EVENT_CANCEL_ALL & pen cancel, '
          'portable non-Linux isolation, idempotency and drift rejection')


if __name__ == '__main__':
    main()
