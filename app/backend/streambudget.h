// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifndef DP_DISABLE_LOCAL_INPUT_ALIASES
#define DP_DISABLE_LOCAL_INPUT_ALIASES
#endif
#include "../../shared/deskport-core/portable/include/deskport/desktop_stream.h"
#include <algorithm>
namespace DeskPortStream {
// Resolution-aware desktop budget: 15 Mbps for 2560x1440 at 60 fps, scaled by
// pixels and frame rate, 5-80 Mbps. Slow links are adapted live by the host.
inline int automaticBitrate(int width, int height, int fps, bool yuv444) {
    return dp_desktop_bitrate_automatic(width, height, fps, yuv444);
}
// Data saver spends the automatic per-frame budget at its 8 fps content cadence
// while keeping the desktop's native HiDPI resolution (500-8000 kbps ceiling,
// e.g. 1.36 Mbps for 2040x1228, 2.0 Mbps for 2560x1440, 8.0 Mbps for 5120x2880).
// Cadence and idle refreshes still keep typical office traffic low; this is a
// video ceiling, not a byte guarantee.
constexpr int kDataSaverFps = DP_DESKTOP_SAVER_FPS;
inline int dataSaverBitrate(int width, int height) {
    return dp_desktop_bitrate_saver(width, height);
}

struct SessionMediaSettings {
    bool remoteAudio;
    bool smartStreaming;
    bool gameMode = false;
    bool framePacing = false;
    bool operator==(const SessionMediaSettings& other) const {
        return remoteAudio == other.remoteAudio && smartStreaming == other.smartStreaming &&
            gameMode == other.gameMode && framePacing == other.framePacing;
    }
    bool operator!=(const SessionMediaSettings& other) const { return !(*this == other); }
};

// Global streaming modes (Standard / Game / Data saver) override the running
// session without mutating per-device preferences.
inline int normalizeStreamingMode(int mode, bool dataSaver = false) {
    if (dataSaver) return DP_STREAM_MODE_DATA_SAVER;
    return dp_contract_stream_mode_valid(mode) ? mode : DP_STREAM_MODE_STANDARD;
}

inline SessionMediaSettings sessionMediaSettingsForMode(int mode, bool remoteAudio, bool smartStreaming,
                                                        bool savedFramePacing, bool hostSessionSettings = true) {
    const int normalized = dp_contract_stream_mode_valid(mode) ? mode : DP_STREAM_MODE_STANDARD;
    if (normalized == DP_STREAM_MODE_GAME) {
        // Game mode prioritizes continuous negotiated cadence and lowest input
        // latency: disable smooth pacing queue and host idle downclocking while
        // preserving audio, resolution/scale, and the device's mouse setting.
        return {remoteAudio, false, hostSessionSettings, false};
    }
    if (normalized == DP_STREAM_MODE_DATA_SAVER) {
        if (!hostSessionSettings) return {remoteAudio, smartStreaming, false, smartStreaming || savedFramePacing};
        // Preserve the device's remoteAudio toggle: the host's audio silence
        // gate sends zero audio packets while silent and wakes immediately on sound.
        return {remoteAudio, true, false, true};
    }
    return {remoteAudio, smartStreaming, false, smartStreaming || savedFramePacing};
}

// Data saver overrides the running session without changing saved preferences.
// Cadence is a launch-time option on the current host; remote audio stays
// controlled by the device preference and uses host-side silence gating.
inline SessionMediaSettings sessionMediaSettings(bool dataSaver, bool remoteAudio, bool smartStreaming,
                                                 bool hostSessionSettings = true) {
    if (!hostSessionSettings) return {remoteAudio, smartStreaming, false, false};
    return {remoteAudio, smartStreaming || dataSaver, false, false};
}

inline bool dataSaverNeedsReconnect(const SessionMediaSettings& negotiated,
                                   const SessionMediaSettings& requested, bool liveRateSupported) {
    return negotiated != requested || !liveRateSupported;
}

inline bool modeNeedsReconnect(const SessionMediaSettings& negotiated,
                               const SessionMediaSettings& requested, bool liveRateSupported) {
    return negotiated != requested || !liveRateSupported;
}

// Automatic streaming ignores the saved manual bitrate; manual streaming keeps
// it. Data saver caps either one.
inline int sessionBitrate(bool automatic, bool dataSaver, int manualKbps, int width, int height, int fps, bool yuv444) {
    const int budget = automaticBitrate(width, height, fps, yuv444);
    const int chosen = automatic ? budget : std::max(1, manualKbps);
    return dataSaver ? std::min(chosen, dataSaverBitrate(width, height)) : chosen;
}

// Poor-connection banners should only advise lowering the bitrate when the live
// effective target exceeds 5 Mbps and Data saver is not already capping the stream.
inline bool shouldSuggestReduceBitrate(int negotiatedKbps, int rateCapKbps, bool dataSaver) {
    if (dataSaver) return false;
    const int effective = (rateCapKbps > 0) ? std::min(negotiatedKbps, rateCapKbps) : negotiatedKbps;
    return effective > 5000;
}
}
