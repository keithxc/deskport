#!/usr/bin/env python3
"""Suppress silent audio UDP transmission on FEC block boundaries (all hosts).

Enabled for RTSP desktop/data-saver sessions and bypassed automatically while
game mode is active (without data saver). Browser WebRTC sessions keep
deskport_silence_gate=false by default. See host/common/audiogate.h.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1])


def patch_once(relative: str, old: str, new: str) -> None:
    p = root / relative
    s = p.read_text()
    if new in s:
        return
    count = s.count(old)
    if count != 1:
        raise SystemExit(f"Audio silence anchor mismatch in {relative} (found {count}): {old[:80]!r}")
    p.write_text(s.replace(old, new, 1))


# Opt-in config flag on audio::config_t so browser WebRTC stays unaffected.
patch_once(
    "src/audio.h",
    "    bool deskport_audio = true;",
    "    bool deskport_audio = true;\n    bool deskport_silence_gate = false;",
)

# Enable the silence gate for RTSP sessions; game mode dynamically bypasses it
# in audio::encodeThread via deskport::liveGame / deskport::liveSaver.
patch_once(
    "src/rtsp.cpp",
    "    config.audio.deskport_audio = session.deskport_audio;",
    "    config.audio.deskport_audio = session.deskport_audio;\n"
    "    config.audio.deskport_silence_gate = true;",
)

# Gate silent PCM frames in audio::encodeThread before Opus encoding so
# audioBroadcastThread preserves contiguous RTP sequence numbers and complete
# 4-packet FEC blocks across silence intervals.
patch_once(
    "src/audio.cpp",
    '#include "audio.h"',
    '#include "audio.h"\n#include "deskport/common/audiogate.h"\n#include "deskport/common/ratecontrol.h"',
)

patch_once(
    "src/audio.cpp",
    """    auto frame_size = config.packetDuration * stream.sampleRate / 1000;
    while (auto sample = samples->pop()) {
      buffer_t packet {1400};""",
    """    auto frame_size = config.packetDuration * stream.sampleRate / 1000;
    deskport::AudioSilenceGate deskport_silence_gate(config.packetDuration);
    if (config.deskport_silence_gate) {
      BOOST_LOG(info) << "DeskPort audio silence gate: enabled (threshold=-72 dBFS, hangover="sv
                      << deskport::kAudioHangoverMs << " ms)"sv;
    }
    while (auto sample = samples->pop()) {
      const bool deskport_gate_active = config.deskport_silence_gate &&
        (deskport::liveSaver.load(std::memory_order_relaxed) == 1 ||
         deskport::liveGame.load(std::memory_order_relaxed) != 1);
      if (!deskport_silence_gate.admit(sample->data(), sample->size(), deskport_gate_active)) {
        continue;
      }
      buffer_t packet {1400};""",
)
