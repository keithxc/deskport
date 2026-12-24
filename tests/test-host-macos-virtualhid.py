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
import re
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
    assert 'kCGTabletEventRotation' in patched_hid
    assert '0x25C7' in patched_hid
    assert 'static_cast<CGMouseButton>(3)' in patched_hid
    assert 'tracker_.clear();' in patched_hid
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
  static_cast<void>(tracker.release(42, false, 95));

  // 2b. Sustained 120+ single-finger and multi-finger tap cycles must keep every
  // HID Contact Identifier in [1, kMaxHidContactId] and strictly < 30 (BackBoard MAX_PATH_COUNT).
  static_assert(kMaxHidContactId >= kMaxTouchContacts && kMaxHidContactId < 30);
  tracker.clear();
  assert(tracker.activeCount() == 0);
  std::uint8_t prev_single_id = 0;
  for (int tap = 0; tap < 120; ++tap) {{
    TouchSlotUpdate down;
    down.client_id = 1000 + tap;
    down.x = 0.25F;
    down.y = 0.50F;
    down.touching = true;
    auto down_rep = tracker.place(down, static_cast<std::uint16_t>(100 + tap * 2));
    assert(down_rep.has_value());
    assert((*down_rep)[101] == 1);
    const std::uint8_t hid_id = (*down_rep)[2];
    assert(hid_id >= 1 && hid_id <= kMaxHidContactId && hid_id < 30);
    if (tap == 0) {{
      assert(hid_id == 1);
    }} else {{
      assert(hid_id != prev_single_id);
    }}
    prev_single_id = hid_id;
    auto up_rep = tracker.release(down.client_id, false, static_cast<std::uint16_t>(101 + tap * 2));
    assert(up_rep.has_value());
    assert((*up_rep)[101] == 1 && (*up_rep)[2] == hid_id);
    assert(tracker.activeCount() == 0);
  }}
  for (int round = 0; round < 40; ++round) {{
    std::array<std::uint8_t, 4> seen {{}};
    for (int f = 0; f < 4; ++f) {{
      TouchSlotUpdate u;
      u.client_id = 5000 + round * 10 + f;
      u.x = 0.1F * static_cast<float>(f + 1);
      u.y = 0.4F;
      u.touching = true;
      auto rep = tracker.place(u, static_cast<std::uint16_t>(1000 + round * 10 + f));
      assert(rep.has_value());
      const std::uint8_t count = (*rep)[101];
      assert(count == static_cast<std::uint8_t>(f + 1));
      for (std::uint8_t s = 0; s < count; ++s) {{
        const std::uint8_t id = (*rep)[1 + s * kTouchSlotBytes + 1];
        assert(id >= 1 && id <= kMaxHidContactId && id < 30);
        for (std::uint8_t prev = 0; prev < s; ++prev) {{
          assert((*rep)[1 + prev * kTouchSlotBytes + 1] != id);
        }}
      }}
      seen[f] = (*rep)[1 + f * kTouchSlotBytes + 1];
    }}
    for (int f = 0; f < 4; ++f) {{
      auto up = tracker.release(5000 + round * 10 + f, false, static_cast<std::uint16_t>(1005 + round * 10 + f));
      assert(up.has_value());
      const std::uint8_t count = (*up)[101];
      for (std::uint8_t s = 0; s < count; ++s) {{
        const std::uint8_t id = (*up)[1 + s * kTouchSlotBytes + 1];
        assert(id >= 1 && id <= kMaxHidContactId && id < 30);
      }}
      (void)seen[f];
    }}
    assert(tracker.activeCount() == 0);
  }}
  // clear() must reset active slots and next_hid_id_ back to 1.
  tracker.clear();
  {{
    TouchSlotUpdate reset_tap;
    reset_tap.client_id = 9999;
    reset_tap.x = 0.5F;
    reset_tap.y = 0.5F;
    reset_tap.touching = true;
    auto rep = tracker.place(reset_tap, 2000);
    assert(rep.has_value() && (*rep)[2] == 1);
    tracker.clear();
    assert(tracker.activeCount() == 0);
  }}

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


def test_touchscreen_descriptor() -> None:
    """Parse kTouchscreenDescriptor from virtualhid-helper.swift and verify no HID global-item leaks."""
    src = HELPER_SWIFT.read_text()

    max_id_match = re.search(r'private let kMaxHidContactId:\s*UInt8\s*=\s*(\d+)', src)
    assert max_id_match, 'missing kMaxHidContactId in virtualhid-helper.swift'
    max_hid_id = int(max_id_match.group(1))
    assert 10 <= max_hid_id < 30, f'kMaxHidContactId must be in [10, 29], got {max_hid_id}'
    proto_match = re.search(r'constexpr std::uint8_t kMaxHidContactId\s*=\s*(\d+);', PROTOCOL_H.read_text())
    assert proto_match and int(proto_match.group(1)) == max_hid_id, 'kMaxHidContactId header/Swift mismatch'

    def extract_bytes(pattern: str) -> list[int]:
        match = re.search(pattern, src, re.S)
        assert match, f'missing descriptor block: {pattern}'
        body = match.group(1)
        body = re.sub(r'//.*', '', body)
        body = body.replace('UInt8(kMaxTouchContacts)', '10')
        body = body.replace('kMaxHidContactId', str(max_hid_id))
        tokens = re.findall(r'0x[0-9A-Fa-f]+|\b\d+\b', body)
        return [int(tok, 0) for tok in tokens]

    finger = extract_bytes(r'private func makeFingerCollection\(\) -> \[UInt8\] \{\s*return \[(.*?)\]\s*\}')
    head = extract_bytes(r'private let kTouchscreenDescriptor: Data = \{\s*var bytes: \[UInt8\] = \[(.*?)\]')
    tail = extract_bytes(r'bytes\.append\(contentsOf: \[(.*?)\]\)\s*return Data\(bytes\)')

    raw = head + finger * 10 + tail

    # Parse USB HID 1.11 short items and track global + local state.
    g = {
        'usage_page': 0,
        'log_min': 0,
        'log_max': 0,
        'phys_min': 0,
        'phys_max': 0,
        'unit_exp': 0,
        'unit': 0,
        'report_size': 0,
        'report_id': 0,
        'report_count': 0,
    }
    usages: list[int] = []
    depth = 0
    fields: list[dict] = []
    input_bits: dict[int, int] = {}
    feature_bits: dict[int, int] = {}

    def signed(val: int, nbytes: int) -> int:
        if nbytes == 0:
            return 0
        bits = nbytes * 8
        if val & (1 << (bits - 1)):
            return val - (1 << bits)
        return val

    i = 0
    while i < len(raw):
        prefix = raw[i]
        assert prefix != 0xFE, 'unexpected long HID item'
        size_code = prefix & 0x03
        nbytes = 4 if size_code == 3 else size_code
        item_type = (prefix >> 2) & 0x03
        tag = (prefix >> 4) & 0x0F
        val = int.from_bytes(raw[i + 1:i + 1 + nbytes], 'little')
        i += 1 + nbytes

        if item_type == 1:  # Global
            if tag == 0x0:
                g['usage_page'] = val
            elif tag == 0x1:
                g['log_min'] = signed(val, nbytes)
            elif tag == 0x2:
                g['log_max'] = signed(val, nbytes)
            elif tag == 0x3:
                g['phys_min'] = signed(val, nbytes)
            elif tag == 0x4:
                g['phys_max'] = signed(val, nbytes)
            elif tag == 0x5:
                exp = val & 0x0F
                g['unit_exp'] = exp - 16 if exp >= 8 else exp
            elif tag == 0x6:
                g['unit'] = val
            elif tag == 0x7:
                g['report_size'] = val
            elif tag == 0x8:
                g['report_id'] = val
            elif tag == 0x9:
                g['report_count'] = val
            else:
                raise AssertionError(f'unexpected global tag 0x{tag:x}')
        elif item_type == 2:  # Local
            if tag == 0x0:
                usages.append(val)
        elif item_type == 0:  # Main
            if tag == 0xA:
                depth += 1
            elif tag == 0xC:
                depth -= 1
                assert depth >= 0
            elif tag in (0x8, 0xB):  # Input / Feature
                kind = 'input' if tag == 0x8 else 'feature'
                bits = g['report_size'] * g['report_count']
                if kind == 'input':
                    input_bits[g['report_id']] = input_bits.get(g['report_id'], 0) + bits
                else:
                    feature_bits[g['report_id']] = feature_bits.get(g['report_id'], 0) + bits
                is_const = bool(val & 0x01)
                if not is_const:
                    for idx in range(g['report_count']):
                        usage = usages[idx] if idx < len(usages) else usages[-1]
                        fields.append({
                            'kind': kind,
                            'report_id': g['report_id'],
                            'usage_page': g['usage_page'],
                            'usage': usage,
                            'log_min': g['log_min'],
                            'log_max': g['log_max'],
                            'phys_min': g['phys_min'],
                            'phys_max': g['phys_max'],
                            'unit_exp': g['unit_exp'],
                            'unit': g['unit'],
                            'size': g['report_size'],
                        })
            usages.clear()

    assert depth == 0, f'unbalanced HID collections: depth={depth}'
    # Input Report ID 1: 103 payload bytes + 1 Report ID byte = 104 bytes.
    assert input_bits == {1: 103 * 8}, f'unexpected input bits: {input_bits}'
    # Feature Report ID 2: 1 payload byte + 1 Report ID byte = 2 bytes.
    assert feature_bits == {2: 8}, f'unexpected feature bits: {feature_bits}'

    # 8 non-const fields per finger * 10 fingers + Contact Count + Scan Time + Contact Count Max.
    assert len(fields) == 10 * 8 + 3, f'unexpected field count: {len(fields)}'
    finger0 = fields[0:8]
    for slot in range(10):
        chunk = fields[slot * 8:(slot + 1) * 8]
        assert chunk == finger0, f'HID global item leaked into finger slot {slot}: {chunk}'
        # Tip Switch, In Range, Confidence must be dimensionless 0..1 with physical bounds reset.
        for bit_idx, expected_usage in ((0, 0x42), (1, 0x32), (2, 0x47)):
            f = chunk[bit_idx]
            assert (f['usage_page'], f['usage']) == (0x0D, expected_usage)
            assert (f['unit'], f['unit_exp'], f['phys_min'], f['phys_max']) == (0, 0, 0, 0), f
            assert (f['log_min'], f['log_max'], f['size']) == (0, 1, 1), f
        # Contact Identifier must be dimensionless 0..kMaxHidContactId (< 30) with physical bounds reset.
        cid = chunk[3]
        assert (cid['usage_page'], cid['usage']) == (0x0D, 0x51)
        assert (cid['unit'], cid['unit_exp'], cid['phys_min'], cid['phys_max']) == (0, 0, 0, 0), cid
        assert (cid['log_min'], cid['log_max'], cid['size']) == (0, max_hid_id, 8), cid
        assert cid['log_max'] < 30, cid
        # X/Y in cm (10^-2), Width/Height in cm (10^-2).
        fx, fy, fw, fh = chunk[4], chunk[5], chunk[6], chunk[7]
        assert (fx['usage_page'], fx['usage'], fx['unit'], fx['unit_exp'], fx['phys_max']) == (0x01, 0x30, 0x11, -2, 3200)
        assert (fy['usage_page'], fy['usage'], fy['unit'], fy['unit_exp'], fy['phys_max']) == (0x01, 0x31, 0x11, -2, 2000)
        assert (fw['usage_page'], fw['usage'], fw['unit'], fw['unit_exp'], fw['phys_max']) == (0x0D, 0x48, 0x11, -2, 1023)
        assert (fh['usage_page'], fh['usage'], fh['unit'], fh['unit_exp'], fh['phys_max']) == (0x0D, 0x49, 0x11, -2, 1023)

    cc, st, ccm = fields[80], fields[81], fields[82]
    assert (cc['usage_page'], cc['usage'], cc['unit'], cc['unit_exp'], cc['phys_min'], cc['phys_max']) == (0x0D, 0x54, 0, 0, 0, 10), cc
    assert (st['usage_page'], st['usage'], st['unit'], st['unit_exp'], st['phys_min'], st['phys_max']) == (0x0D, 0x56, 0x1001, -4, 0, 65535), st
    assert (ccm['kind'], ccm['report_id'], ccm['usage_page'], ccm['usage']) == ('feature', 2, 0x0D, 0x55), ccm
    assert (ccm['unit'], ccm['unit_exp'], ccm['phys_min'], ccm['phys_max']) == (0, 0, 0, 10), ccm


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
    test_touchscreen_descriptor()
    test_swift_helper()
    print('PASS: macOS VirtualHID overlay, protocol framing, 10-contact tracker, '
          'touchscreen HID descriptor, DS4 USB report/rumble packing, helper availability, '
          'and Swift CoreHID helper check')


if __name__ == '__main__':
    main()
