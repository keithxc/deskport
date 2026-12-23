#!/usr/bin/env python3
"""Verify macOS CoreHID virtualhid protocol, tracker, DS4 reports, overlay and helper."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import shlex
import stat
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / 'host/overlays/patch-host-macos-virtualhid.py'
HELPER_SWIFT = ROOT / 'host/macos/virtualhid-helper.swift'
PROTOCOL_H = ROOT / 'host/macos/virtualhid-protocol.h'
CLIENT_H = ROOT / 'host/macos/virtualhid-client.h'


def extract_vendor(destination: Path, names: list[str]) -> None:
    vendor = ROOT / 'host/vendor'
    manifest = json.loads((vendor / 'sunshine.json').read_text())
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


def test_overlay(work: Path) -> None:
    hid = 'third-party/libvirtualhid/src/platform/macos/macos_backend.cpp'
    inp = 'src/platform/macos/input.cpp'
    cfg = 'src/config.cpp'
    extract_vendor(work, [hid, inp, cfg])

    orig_hid = (work / hid).read_text().replace('\r\n', '\n')
    orig_inp = (work / inp).read_text().replace('\r\n', '\n')
    orig_cfg = (work / cfg).read_text().replace('\r\n', '\n')

    subprocess.run([sys.executable, str(PATCH), str(work)], check=True)
    patched_hid = (work / hid).read_text()
    patched_inp = (work / inp).read_text()
    patched_cfg = (work / cfg).read_text()
    assert 'class MacosTouchscreen final' in patched_hid
    assert 'class MacosGamepad final' in patched_hid
    assert 'class MacosPenTablet final' in patched_hid
    assert 'entered_via_hover_' in patched_hid
    assert 'capabilities_.supports_touchscreen = true;' in patched_hid
    assert 'capabilities_.supports_gamepad = true;' in patched_hid
    assert 'capabilities_.supports_pen_tablet = true;' in patched_hid
    assert 'capabilities.supports_touchscreen)' in patched_inp
    assert 'capabilities.supports_touchscreen || capabilities.supports_pen_tablet' not in patched_inp
    assert 'if (capabilities.supports_gamepad) {' in patched_inp
    assert 'configured_gamepad_supports_controller_extensions' not in patched_inp
    assert 'false,  // map right alt to win' in patched_cfg

    # Idempotency check.
    subprocess.run([sys.executable, str(PATCH), str(work)], check=True)
    assert (work / hid).read_text() == patched_hid
    assert (work / inp).read_text() == patched_inp
    assert (work / cfg).read_text() == patched_cfg

    # Drift check.
    (work / hid).write_text(orig_hid.replace('class MacosBackend final: public Backend {', 'class DriftedBackend {'))
    (work / inp).write_text(orig_inp)
    (work / cfg).write_text(orig_cfg)
    res = subprocess.run([sys.executable, str(PATCH), str(work)], capture_output=True, text=True)
    assert res.returncode != 0 and 'anchor mismatch' in res.stderr


def test_protocol_and_reports(work: Path) -> None:
    lvh_files = [
        'third-party/libvirtualhid/src/include/libvirtualhid/types.hpp',
        'third-party/libvirtualhid/src/include/libvirtualhid/profiles.hpp',
        'third-party/libvirtualhid/src/include/libvirtualhid/report.hpp',
        'third-party/libvirtualhid/src/core/types.cpp',
        'third-party/libvirtualhid/src/core/profiles.cpp',
        'third-party/libvirtualhid/src/core/report.cpp',
        'third-party/libvirtualhid/src/shared/switch_pro_protocol.hpp',
    ]
    extract_vendor(work, lvh_files)

    inc = work / 'inc'
    inc.mkdir(parents=True, exist_ok=True)
    (inc / 'deskport-virtualhid-protocol.h').write_bytes(PROTOCOL_H.read_bytes())
    (inc / 'deskport-virtualhid-client.h').write_bytes(CLIENT_H.read_bytes())

    fake_helper = work / 'fake-helper'
    fake_helper.write_text('#!/bin/sh\nexit 0\n')
    fake_helper.chmod(fake_helper.stat().st_mode | stat.S_IXUSR)

    harness = work / 'test_vhid.cpp'
    harness.write_text(f'''
#include "deskport-virtualhid-protocol.h"
#ifdef __APPLE__
#include "deskport-virtualhid-client.h"
#endif
#include <libvirtualhid/profiles.hpp>
#include <libvirtualhid/report.hpp>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

int main() {{
  using namespace deskport::virtual_hid;

  // 1. Frame round-trip across fragmented chunks + malformed frame rejection.
  const auto msg1 = frameMessage(MessageType::touchAttach, std::string_view("UUID-1234"));
  const auto msg2 = frameMessage(MessageType::touchDetach, nullptr, 0);
  std::vector<std::uint8_t> combined(msg1);
  combined.insert(combined.end(), msg2.begin(), msg2.end());

  FrameReader reader;
  for (std::size_t i = 0; i < combined.size(); ++i) {{
    reader.feed(&combined[i], 1);
    if (i + 1 == msg1.size()) {{
      auto out = reader.next();
      assert(out.has_value());
      assert(out->first == MessageType::touchAttach);
      assert(std::string(out->second.begin(), out->second.end()) == "UUID-1234");
    }}
  }}
  auto second = reader.next();
  assert(second.has_value() && second->first == MessageType::touchDetach && second->second.empty());
  assert(!reader.broken());

  const std::uint8_t bad_header[5] = {{99, 0, 0, 0, 0}};
  reader.feed(bad_header, sizeof(bad_header));
  assert(!reader.next().has_value() && reader.broken());

  // 2. TouchReportTracker: 10-finger capacity, 11th ignored, release/cancel flags, cancelAll.
  TouchReportTracker tracker;
  for (int i = 0; i < 10; ++i) {{
    TouchSlotUpdate u;
    u.client_id = 100 + i;
    u.x = static_cast<float>(i) / 10.0F;
    u.y = 0.5F;
    u.touching = true;
    auto rep = tracker.place(u, static_cast<std::uint16_t>(10 + i));
    assert(rep.has_value());
    assert((*rep)[0] == 0x01);
    assert((*rep)[101] == static_cast<std::uint8_t>(i + 1));
  }}
  assert(tracker.activeCount() == 10);

  // 11th finger returns nullopt without disturbing existing 10 slots.
  TouchSlotUpdate overflow;
  overflow.client_id = 999;
  overflow.x = 0.5F;
  overflow.y = 0.5F;
  assert(!tracker.place(overflow, 50).has_value());
  assert(tracker.activeCount() == 10);

  // Normal release of slot 100 reports 9 active + 1 lifting (0x04) = 10 slots.
  auto rel = tracker.release(100, false, 60);
  assert(rel.has_value());
  assert((*rel)[101] == 10);
  assert((*rel)[1 + 9 * kTouchSlotBytes] == TouchReportTracker::kFlagConfidence);
  assert(tracker.activeCount() == 9);

  // Cancel of slot 101 reports flags 0x00 on the canceled contact.
  auto can = tracker.release(101, true, 70);
  assert(can.has_value());
  assert((*can)[101] == 9);
  assert((*can)[1 + 8 * kTouchSlotBytes] == 0x00);
  assert(tracker.activeCount() == 8);

  // cancelAll flushes remaining 8 slots with 0x00 flags.
  auto all = tracker.cancelAll(80);
  assert(all.size() == 1);
  assert(all[0][101] == 8);
  for (std::size_t s = 0; s < 8; ++s) {{
    assert(all[0][1 + s * kTouchSlotBytes] == 0x00);
  }}
  assert(tracker.activeCount() == 0);

  // Clamping and NaN handling.
  TouchSlotUpdate edge;
  edge.client_id = 42;
  edge.x = std::numeric_limits<float>::quiet_NaN();
  edge.y = 2.5F;
  auto edge_rep = tracker.place(edge, 90);
  assert(edge_rep.has_value());
  const std::uint16_t ex = static_cast<std::uint16_t>((*edge_rep)[3]) | (static_cast<std::uint16_t>((*edge_rep)[4]) << 8);
  const std::uint16_t ey = static_cast<std::uint16_t>((*edge_rep)[5]) | (static_cast<std::uint16_t>((*edge_rep)[6]) << 8);
  assert(ex == 0 && ey == 32767);

  // 3. DualShock 4 USB report packing (stick Y inversion + buttons) and output report parsing.
  auto ds4 = lvh::profiles::dualshock4_usb();
  ds4.product_id = 0x09CC;
  lvh::GamepadState gp;
  gp.left_stick = {{.x = 1.0F, .y = 1.0F}};    // up -> Y=0 in USB DS4
  gp.right_stick = {{.x = -1.0F, .y = -1.0F}}; // down -> Y=255 in USB DS4
  gp.left_trigger = 1.0F;
  gp.right_trigger = 0.5F;
  gp.buttons.set(lvh::GamepadButton::a);       // Cross -> bit 0x20 in byte 5
  gp.buttons.set(lvh::GamepadButton::dpad_up); // Hat 0
  const auto ds4_in = lvh::reports::pack_input_report(ds4, gp);
  assert(ds4_in.size() == 64);
  assert(ds4_in[0] == 0x01);
  assert(ds4_in[1] == 255); // LX +1
  assert(ds4_in[2] == 0);   // LY +1 (up -> 0)
  assert(ds4_in[3] == 0);   // RX -1
  assert(ds4_in[4] == 255); // RY -1 (down -> 255)
  assert((ds4_in[5] & 0x0FU) == 0U);  // hat up
  assert((ds4_in[5] & 0x20U) != 0U);  // Cross (A)
  assert(ds4_in[8] == 255); // L2

  std::vector<std::uint8_t> ds4_out(32, 0);
  ds4_out[0] = 0x05;
  ds4_out[1] = 0x03; // rumble + lightbar flags
  ds4_out[4] = 0x80; // right (high-freq) motor
  ds4_out[5] = 0xFF; // left (low-freq) motor
  ds4_out[6] = 0x10; // R
  ds4_out[7] = 0x20; // G
  ds4_out[8] = 0x30; // B
  const auto outputs = lvh::reports::parse_output_reports(ds4, ds4_out);
  assert(outputs.size() == 2);
  assert(outputs[0].kind == lvh::GamepadOutputKind::rumble);
  assert(outputs[0].low_frequency_rumble == 65535);
  assert(outputs[0].high_frequency_rumble > 32000 && outputs[0].high_frequency_rumble < 33500);
  assert(outputs[1].kind == lvh::GamepadOutputKind::rgb_led);
  assert(outputs[1].red == 0x10 && outputs[1].green == 0x20 && outputs[1].blue == 0x30);

#ifdef __APPLE__
  // 4. Helper availability honors DESKPORT_VIRTUAL_HID=0 and DESKPORT_VIRTUAL_HID_HELPER.
  ::setenv("DESKPORT_VIRTUAL_HID_HELPER", "{str(fake_helper)}", 1);
  ::unsetenv("DESKPORT_VIRTUAL_HID");
  assert(Client::isAvailable());
  ::setenv("DESKPORT_VIRTUAL_HID", "0", 1);
  assert(!Client::isAvailable());
  ::unsetenv("DESKPORT_VIRTUAL_HID");
  ::setenv("DESKPORT_VIRTUAL_HID_HELPER", "{str(work / 'missing-helper')}", 1);
  assert(!Client::isAvailable());
#endif
  return 0;
}}
''')

    binary = work / 'test_vhid'
    cxx = shlex.split(os.environ.get('CXX', 'c++'))
    flags = [
        '-std=c++23', '-Wall', '-Wextra', '-Werror',
        '-I' + str(inc),
        '-I' + str(work / 'third-party/libvirtualhid/src/include'),
        '-I' + str(work / 'third-party/libvirtualhid/src'),
    ]
    if sys.platform == 'darwin':
        flags += ['-framework', 'ApplicationServices', '-framework', 'CoreFoundation']
    sources = [
        str(harness),
        str(work / 'third-party/libvirtualhid/src/core/types.cpp'),
        str(work / 'third-party/libvirtualhid/src/core/profiles.cpp'),
        str(work / 'third-party/libvirtualhid/src/core/report.cpp'),
    ]
    subprocess.run(cxx + flags + sources + ['-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def test_swift_helper() -> None:
    if sys.platform != 'darwin':
        return
    subprocess.run([
        'xcrun', 'swiftc', '-parse-as-library', '-target', 'arm64-apple-macos26.0',
        '-typecheck', str(HELPER_SWIFT),
    ], check=True)


def main() -> None:
    output = os.environ.get('DESKPORT_TEST_DIR') or os.environ.get('TMPDIR')
    if not output:
        checkout = subprocess.check_output(
            ['bash', str(ROOT / 'scripts/build-paths.sh'), 'checkout'], text=True).strip()
        run = 'macos-virtualhid-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ') + f'-{os.getpid()}'
        output = str(Path(checkout) / 'runs.noindex' / run / 'macos/tests')
    Path(output).mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='macos-vhid-', dir=output) as temporary:
        work = Path(temporary)
        test_overlay(work / 'overlay')
        test_protocol_and_reports(work / 'protocol')
    test_swift_helper()
    print('PASS: macOS VirtualHID overlay, protocol framing, 10-contact tracker, '
          'DS4 USB report/rumble packing, helper availability, and Swift CoreHID helper check')


if __name__ == '__main__':
    main()
