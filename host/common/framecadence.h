// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "smartstream.h"
#include "inputactivity.h"

namespace deskport {
// A still picture converges over several duplicate encodes. After content
// stops changing, keep duplicates at the full cadence briefly instead of the
// one-fps idle floor; measured text took about six seconds to sharpen at 1 fps.
constexpr std::int64_t kRefineMs = 500;
inline int refineFrameRate(std::int64_t nowMs, std::int64_t lastChangeMs, int ceiling) {
    return lastChangeMs >= 0 && nowMs - lastChangeMs < kRefineMs ? std::max(1, ceiling) : 1;
}

// Data saver. On a remote desktop the per-frame cost dominates: even an empty
// frame pads to a full packet plus FEC. A change is still sent at once,
// continuous change at most kSaverContentFps, and an unchanged picture is
// refreshed every kSaverIdleMs. Resolution and the negotiated frame rate are
// unchanged.
constexpr int kSaverContentFps = 8;
constexpr int kSaverAmbientFps = 2;
constexpr int kSaverInteractiveFps = 32;
constexpr std::int64_t kSaverIdleMs = 5000;
// Background micro-animations (clock ticks, blinking cursors, small IDE spinners)
// while the user is not interacting step down from kSaverContentFps (8 fps) to
// kSaverAmbientFps (2 fps) and skip duplicate sharpening passes. Any input or
// non-small encoded frame exits ambient throttling immediately. Hysteresis
// (kSaverAmbientExitBytes) prevents flapping when a 500 ms ambient frame
// combines a spinner step with a 1 Hz clock tick.
constexpr int kSaverAmbientMaxBytes = 4096;
constexpr int kSaverAmbientExitBytes = 6144;
constexpr int kSaverAmbientSmallFrames = 3;
// Like zero-hertz screen sharing, repeat after changes before entering idle.
// Packet size is only a convergence heuristic, not a decoder quality report:
// require two small duplicates and bound the work even if sizes stay unknown.
constexpr int kSaverRefineFps = 4;
constexpr std::int64_t kSaverFastRefineMs = 65;
constexpr int kSaverFastRefineMaxBytes = 49152;
constexpr int kSaverFastRefineCapBytes = 512 * 1024;
constexpr std::int64_t kSaverRefineMaxMs = 4000;
constexpr int kSaverConvergedBytes = 512;
constexpr int kSaverConvergedFrames = 2;
inline int saverFastRefineMaxBytes(int kbps) {
    if (kbps <= 0) return kSaverFastRefineMaxBytes;
    const std::int64_t scaled = std::int64_t(kbps) * 36;
    return int(std::clamp<std::int64_t>(scaled, kSaverFastRefineMaxBytes, kSaverFastRefineCapBytes));
}
// Skip extra duplicates for small updates such as a clock tick or caret: each
// frame pads to a full packet plus parity. Preserve any pending large update.
constexpr int kSaverSmallChangeBytes = 1024;
inline bool saverRefines(int encodedBytes) { return encodedBytes < 0 || encodedBytes > kSaverSmallChangeBytes; }
class SaverRefinement {
public:
    // Small changes preserve the current deadline, but interrupt convergence.
    // Unknown sizes (including a requested recovery) always start refinement.
    void changed(std::int64_t nowMs, int bytes = -1) {
        stableFrames = 0;
        if (saverRefines(bytes)) untilMs = nowMs + kSaverRefineMaxMs;
    }
    // Keep the 4 fps refinement window alive while VideoToolbox is deferring
    // stationary sharpening across a burst cooldown; otherwise lenient QP 51
    // duplicates <= 512 B would prematurely drop to the 5 s idle cadence.
    void refreshed(int bytes, bool pendingQualityRefine = false) {
        if (pendingQualityRefine) {
            stableFrames = 0;
            return;
        }
        stableFrames = bytes >= 0 && bytes <= kSaverConvergedBytes ? stableFrames + 1 : 0;
        if (stableFrames >= kSaverConvergedFrames) untilMs = 0;
    }
    bool active(std::int64_t nowMs) const { return nowMs < untilMs; }
private:
    std::int64_t untilMs = 0;
    int stableFrames = 0;
};
inline int saverFrameRate(std::int64_t nowMs, bool refining, ActivityBoost boost, int ceiling) {
    const bool interactive = nowMs < boost.untilMs;
    if (interactive && refining) return std::max(1, std::min(ceiling, kSaverContentFps));
    if (interactive || refining) return std::max(1, std::min(ceiling, kSaverRefineFps));
    return 1;
}
// Encoded size of the latest picture on this encoder thread, by frame number.
struct EncodedFrame { std::int64_t frame = -1; int bytes = -1; };
inline thread_local EncodedFrame lastEncodedFrame;
inline int encodedBytes(std::int64_t frame) { return lastEncodedFrame.frame == frame ? lastEncodedFrame.bytes : -1; }
// Tracks consecutive small hands-off changes (clock ticks, blinking cursors,
// small IDE spinners). Active user input or any non-small encoded frame resets
// the streak immediately so responsiveness and text sharpening stay intact.
// GPU-composited apps (e.g. Electron/Chromium) often swap their entire window
// surface for a tiny spinner, so OS dirty rects report large damage even when
// the encoder emits a tiny frame; trust encoded byte size when known rather
// than letting a large dirty-rect hint veto ambient throttling.
class SaverAmbient {
public:
    void captured(bool interactive, bool hasDamageHint = false, bool smallDamage = false) {
        (void)hasDamageHint;
        (void)smallDamage;
        if (interactive) smallStreak = 0;
    }
    void encoded(bool interactive, int bytes, bool hasDamageHint = false, bool smallDamage = false) {
        if (interactive) {
            smallStreak = 0;
            return;
        }
        const int limit = smallStreak >= kSaverAmbientSmallFrames
            ? kSaverAmbientExitBytes
            : kSaverAmbientMaxBytes;
        const bool small = bytes >= 0 ? (bytes <= limit) : (hasDamageHint && smallDamage);
        if (small) {
            if (smallStreak < kSaverAmbientSmallFrames) ++smallStreak;
        } else {
            smallStreak = 0;
        }
    }
    void reset() { smallStreak = 0; }
    bool active(bool interactive) const {
        return !interactive && smallStreak >= kSaverAmbientSmallFrames;
    }
    bool suppressRefinement(bool interactive, int bytes, bool hasDamageHint = false, bool smallDamage = false) const {
        if (interactive || bytes < 0) return false;
        if (smallStreak >= kSaverAmbientSmallFrames) return bytes <= kSaverAmbientExitBytes;
        if (bytes > kSaverAmbientMaxBytes) return false;
        if (hasDamageHint && smallDamage) return true;
        return smallStreak >= 2;
    }
private:
    int smallStreak = 0;
};
// Spaces captured content frames; recovery frames always pass. Active user
// input uses a smoother interactive cadence so scrolling/pointer tracking
// does not stutter at 125 ms intervals; hands-off micro-animations step down
// to kSaverAmbientFps until input or a larger change arrives.
class SaverGate {
public:
    bool admit(std::int64_t nowUs, bool recovery, bool interactive = false, bool ambient = false) {
        if (!recovery && nowUs < readyUs(nowUs, interactive, ambient)) return false;
        const int fps = interactive ? kSaverInteractiveFps : (ambient ? kSaverAmbientFps : kSaverContentFps);
        last = nowUs;
        promised = nowUs + 1000000 / fps;
        return true;
    }
    std::int64_t readyUs(std::int64_t nowUs, bool interactive = false, bool ambient = false) {
        const int fps = interactive ? kSaverInteractiveFps : (ambient ? kSaverAmbientFps : kSaverContentFps);
        if (last < 0) return nowUs;
        const auto slot = last + 1000000 / fps;
        // Once offered, a pending slot cannot move later when input expires or
        // ambient throttling activates. Higher-cadence updates (input or large
        // damage) still pull an ambient/content slot forward immediately.
        promised = promised < 0 ? slot : std::min(promised, slot);
        return std::max(nowUs, promised);
    }
private:
    std::int64_t last = -1;
    std::int64_t promised = -1;
};

// Capture adapters report changed content; lack of input never suppresses video.
// Keep pending content across denied slots so the final desktop update is sent.
class FrameCadence {
public:
    explicit FrameCadence(int fps, std::int64_t startMs = 0) : policy(fps, startMs) {}
    StreamPolicy policy;
    ActivityBoost boost;
    bool saver = false;
    bool game = false;
    int floor(std::int64_t nowUs) {
        const bool continuous = game && !saver;
        const int ceiling = policy.frameRate(nowUs / 1000, continuous);
        if (saver) return saverFrameRate(nowUs / 1000, refinement.active(nowUs / 1000), boost, ceiling);
        if (continuous) return ceiling;
        return std::max(activityFrameRate(boost, nowUs / 1000, ceiling),
                        refineFrameRate(nowUs / 1000, lastChange / 1000, ceiling));
    }
    bool admit(std::int64_t nowUs, bool changed, bool recovery) {
        // Saver decides whether a change refines once its encoded size is known.
        if (changed) (saver ? candidate : lastChange) = nowUs;
        if (saver && recovery) {
            ambient.reset();
            refinement.changed(nowUs / 1000);
            candidate = nowUs; // the recovery output is not a converged duplicate
        }
        pending = pending || changed;
        const bool continuous = game && !saver;
        const int fps = floor(nowUs);
        if (recovery || pending) {
            const bool interactive = nowUs / 1000 < boost.untilMs;
            if (interactive) ambient.reset();
            const bool amb = saver && ambient.active(interactive);
            if (!recovery && (nowUs < policy.readyUs(nowUs, continuous) ||
                (saver && nowUs < gate.readyUs(nowUs, interactive, amb)))) return false;
            if (saver && !gate.admit(nowUs, recovery, interactive, amb)) return false;
            if (!policy.admit(nowUs, recovery, continuous)) return false;
        } else if (sent && nowUs - lastEncoded < (saver && fps <= 1 ? kSaverIdleMs * 1000 : 1000000 / fps)) {
            return false;
        }
        lastEncoded = nowUs;
        pending = false;
        sent = true;
        return true;
    }
    // Reports the size of the frame encoded after admit(); -1 when unknown.
    void encoded(int bytes) {
        if (candidate < 0) {
            refinement.refreshed(bytes);
            return;
        }
        const bool interactive = candidate / 1000 < boost.untilMs;
        if (saver) ambient.encoded(interactive, bytes);
        if (!saver || !ambient.suppressRefinement(interactive, bytes)) {
            refinement.changed(candidate / 1000, bytes);
        }
        candidate = -1;
    }
    std::int64_t readyUs(std::int64_t nowUs) {
        const bool continuous = game && !saver;
        if (pending) {
            const bool interactive = nowUs / 1000 < boost.untilMs;
            return std::max(policy.readyUs(nowUs, continuous),
                saver ? gate.readyUs(nowUs, interactive, ambient.active(interactive)) : nowUs);
        }
        const int fps = floor(nowUs);
        return sent ? std::max(nowUs, lastEncoded +
            (saver && fps <= 1 ? kSaverIdleMs * 1000 : 1000000 / fps)) : nowUs;
    }
private:
    SaverGate gate;
    SaverAmbient ambient;
    SaverRefinement refinement;
    bool pending = false, sent = false;
    std::int64_t lastEncoded = 0, lastChange = -1000000000, candidate = -1;
};
}
