// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace deskport {
// Conservative eligibility for this native Max26 attempt, not a quality
// guarantee: 992 kbps at 2040x1228 passed the local replay; 499 kbps dropped
// changed pictures. Require at least 300 effective kbps per million pixels.
// Divide the positive budget first so arbitrary int dimensions cannot overflow.
inline bool sharpPictureBudget(int kbps, int width, int height) {
    return kbps > 0 && width > 0 && height > 0 &&
        std::int64_t(kbps) * 1000000 / 300 >= std::int64_t(width) * height;
}

constexpr int kSharpFreshMaxQp = 30;
constexpr int kSharpMotionMinQp = 34;
constexpr std::int64_t kSharpMotionGapMs = 150;
constexpr int kSharpRefineMinQp = 16;
constexpr int kSharpRefineMaxQp = 22;
constexpr int kSharpFineMinQp = 14;
constexpr int kSharpFineMaxQp = 20;
constexpr int kSharpRecoveryIdrMinQp = 28;
constexpr int kSharpSmallUpdateBytes = 512;
constexpr int kSharpMotionCooldownMinBytes = 4096;
constexpr int kSharpBurstFrameBytes = 24576;
constexpr int kSharpBurstFrameMaxBytes = 512 * 1024;
constexpr std::int64_t kSharpDropCooldownMs = 1200;

// Scale the burst-cooldown threshold with the live bitrate (~145 ms of wire
// budget, floored at 24 KB for <= 1.36 Mbps) so 4K/5K HiDPI edits at 4-8 Mbps
// do not falsely defer stationary sharpening.
inline int sharpBurstFrameBytes(int kbps) {
    if (kbps <= 0) return kSharpBurstFrameBytes;
    const std::int64_t scaled = std::int64_t(kbps) * 18;
    return int(std::clamp<std::int64_t>(scaled, kSharpBurstFrameBytes, kSharpBurstFrameMaxBytes));
}

struct QualityRange {
    int minimum = 22;
    int maximum = 51;
    bool operator==(const QualityRange& other) const {
        return minimum == other.minimum && maximum == other.maximum;
    }
    bool operator!=(const QualityRange& other) const { return !(*this == other); }
};

// Progressive sharpness for data saver:
// 1. Fresh content-change picture: allow a moderate ceiling (QP 30) so large
//    switches or interactive scrolling/dragging stay small and legible without
//    burst-spiking or dropping under VideoToolbox rate limits.
// 2. First stationary refinement duplicate after a change: sharpen to [16, 22]
//    so stopped text converges quickly without a first-frame spike.
// 3. Second stationary polish duplicate when stage 2 succeeded: refine to
//    [14, 20] for crisp static HiDPI text at zero ongoing idle bandwidth.
// 4. Subsequent idle and recovery pictures restore the base floor and full
//    QP 51 range (with mid-stream recovery IDRs floored at QP 28).
class PictureQuality {
public:
    void configured(bool enabled, int minQp = 22, int kbps = 0) {
        active = enabled;
        baseMinimum = minQp;
        burstThresholdBytes = sharpBurstFrameBytes(kbps);
        applied = {minQp, 51}; // the regular rate setter successfully wrote this range
        strictStage = Stage::None;
        if (!active) {
            fresh = refine = fine = retry = retryNeedsRefine = lastRequestedFresh = motionDirty = false;
            freshCooldownUntilMs = -1;
            if (minQp <= 0) {
                motionStreak = 0;
                lastMotionCaptureMs = -1;
                motionActive = false;
            }
        }
    }

    // Mark a popped capture; conversion failure exits before it is consumed.
    // Continuous motion keeps re-marking fresh, staying at QP 30 (or lenient
    // QP 51 during a drop cooldown / motion burst) until motion stops.
    void captured() {
        if (active) {
            fresh = true;
            refine = false;
            fine = false;
        }
    }

    // Detect sustained interactive motion (touch drag/swipe/scroll, window drag)
    // vs single taps or small local typing damage. Consecutive non-small
    // interactive captures within kSharpMotionGapMs relax fresh frames to
    // [kSharpMotionMinQp, 51] so fast scrolling stays low-latency and small on
    // the wire without triggering VideoToolbox drops or 1.2 s VBV cooldowns.
    void noteMotion(std::int64_t nowMs, bool interactive, bool smallDamage = false) {
        if (!interactive || smallDamage || nowMs < 0) {
            motionStreak = 0;
            motionActive = false;
            return;
        }
        if (lastMotionCaptureMs >= 0 && nowMs >= lastMotionCaptureMs &&
            nowMs - lastMotionCaptureMs <= kSharpMotionGapMs) {
            motionStreak = std::min(motionStreak + 1, 10);
        } else {
            motionStreak = 1;
        }
        lastMotionCaptureMs = nowMs;
        motionActive = motionStreak >= 2;
    }

    // Tiny updates (e.g. blinking caret / clock tick) do not need an extra
    // stationary sharpen pass; real edits and scene switches retain refine.
    // While an active motion-drop cooldown is running, sustained non-small fresh
    // frames (> kSharpMotionCooldownMinBytes) slide the cooldown forward so
    // continuous scrolling does not suffer a periodic QP-30 drop; stationary
    // duplicates (!lastRequestedFresh) or small <= 4 KB frames never extend the
    // cooldown so HiDPI idle duplicates (~750 B) cannot postpone sharpening.
    // A large burst frame (>= burstThresholdBytes) also arms cooldown proactively
    // so VideoToolbox can drain its VBV bucket smoothly at QP 51 instead of
    // immediately dropping the next frame at QP 30.
    void noteEncoded(int bytes, std::int64_t nowMs = -1) {
        const bool inCooldown = nowMs >= 0 && freshCooldownUntilMs >= 0 && nowMs < freshCooldownUntilMs;
        if (bytes >= 0 && bytes <= kSharpSmallUpdateBytes) {
            if (lastRequestedFresh && !inCooldown && !motionDirty) {
                refine = false;
                fine = false;
            }
        } else if (nowMs >= 0 &&
                   ((bytes >= burstThresholdBytes) ||
                    (lastRequestedFresh && bytes > kSharpMotionCooldownMinBytes && inCooldown))) {
            freshCooldownUntilMs = std::max(freshCooldownUntilMs, nowMs + kSharpDropCooldownMs);
        }
    }

    bool pendingRefine() const { return active && (refine || fine); }
    bool needsMotionRefine() const { return active && motionDirty && refine; }

    QualityRange requestedRange(bool key, std::int64_t nowMs = -1, bool recoveryKey = false) {
        if (key || !active) {
            strictStage = Stage::None;
            fresh = refine = fine = retry = retryNeedsRefine = lastRequestedFresh = motionDirty = false;
            freshCooldownUntilMs = -1;
            if (key) {
                motionStreak = 0;
                lastMotionCaptureMs = -1;
                motionActive = false;
                if (recoveryKey) {
                    return {std::max(baseMinimum, kSharpRecoveryIdrMinQp), 51};
                }
                return {baseMinimum, 51};
            }
            if (baseMinimum > 0 && motionActive &&
                (nowMs < 0 || lastMotionCaptureMs < 0 || nowMs - lastMotionCaptureMs <= kSharpMotionGapMs)) {
                return {std::max(baseMinimum, kSharpMotionMinQp), 51};
            }
            return {baseMinimum, 51};
        }
        if (retry) {
            const bool sharpenAfterRetry = fresh || retryNeedsRefine;
            strictStage = Stage::None;
            fresh = retry = retryNeedsRefine = lastRequestedFresh = false;
            fine = false;
            refine = sharpenAfterRetry;
            return {baseMinimum, 51};
        }
        if (fresh) {
            fresh = false;
            refine = true;
            fine = false;
            lastRequestedFresh = true;
            if (motionActive &&
                (nowMs < 0 || lastMotionCaptureMs < 0 || nowMs - lastMotionCaptureMs <= kSharpMotionGapMs)) {
                strictStage = Stage::None;
                motionDirty = true;
                return {std::max(baseMinimum, kSharpMotionMinQp), 51};
            }
            // After a strict drop under tight low-bitrate scrolling, hold fresh
            // motion lenient briefly so VideoToolbox does not drop every other
            // frame; refine stays armed to sharpen once motion stops and VBV drains.
            if (nowMs >= 0 && nowMs < freshCooldownUntilMs) {
                strictStage = Stage::None;
                return {baseMinimum, 51};
            }
            strictStage = Stage::Fresh;
            return {baseMinimum, kSharpFreshMaxQp};
        }
        if (refine) {
            lastRequestedFresh = false;
            // Keep stationary sharpen deferred while the VBV bucket is still
            // draining from a recent burst/drop so [16, 22] does not immediately
            // drop and retry in a loop on 1 Hz menu-bar clock ticks. Avoid
            // thrashing min_qp 34 -> 22 -> 34 on 65 ms fast-refine ticks during
            // active drags.
            if (nowMs >= 0 && nowMs < freshCooldownUntilMs) {
                strictStage = Stage::None;
                if (motionActive && lastMotionCaptureMs >= 0 && nowMs - lastMotionCaptureMs <= kSharpMotionGapMs) {
                    return {std::max(baseMinimum, kSharpMotionMinQp), 51};
                }
                return {baseMinimum, 51};
            }
            refine = false;
            strictStage = Stage::Refine;
            return {std::min(baseMinimum, kSharpRefineMinQp), kSharpRefineMaxQp};
        }
        if (fine) {
            lastRequestedFresh = false;
            if (nowMs >= 0 && nowMs < freshCooldownUntilMs) {
                strictStage = Stage::None;
                return {baseMinimum, 51};
            }
            fine = false;
            strictStage = Stage::Fine;
            return {std::min(baseMinimum, kSharpFineMinQp), kSharpFineMaxQp};
        }
        lastRequestedFresh = false;
        strictStage = Stage::None;
        return {baseMinimum, 51};
    }

    int requestedMaximum(bool key, std::int64_t nowMs = -1) { return requestedRange(key, nowMs).maximum; }
    bool needsRange(QualityRange requested) const { return applied != requested; }
    bool needsMaximum(int requested) const { return applied.maximum != requested; }
    int appliedMinimum() const { return applied.minimum; }
    void appliedRange(QualityRange value) { applied = value; }
    void appliedMaximum(int value) { applied.maximum = value; }

    // Only output for this call's logical frame counts. A delayed older packet
    // is not proof that the new picture survived the bounded attempt.
    // When stage 1 (Refine) produces a picture, arm stage 2 (Fine) for one final
    // stationary polish pass. If any strict stage drops, fall back leniently
    // without looping sharpen; lenient drops during cooldown keep sliding it.
    void completed(bool currentPictureProduced, std::int64_t nowMs = -1) {
        if (currentPictureProduced) {
            if (strictStage == Stage::Refine) {
                fine = true;
                motionDirty = false;
            }
        } else {
            if (strictStage != Stage::None) {
                retry = true;
                retryNeedsRefine = (strictStage == Stage::Fresh);
                refine = false;
                fine = false;
                if (nowMs >= 0) {
                    freshCooldownUntilMs = std::max(freshCooldownUntilMs, nowMs + kSharpDropCooldownMs);
                }
            } else if (nowMs >= 0 && freshCooldownUntilMs >= 0 && nowMs < freshCooldownUntilMs) {
                freshCooldownUntilMs = nowMs + kSharpDropCooldownMs;
            }
        }
        strictStage = Stage::None;
    }

private:
    enum class Stage { None, Fresh, Refine, Fine };
    bool active = false, fresh = false, refine = false, fine = false, retry = false, retryNeedsRefine = false, lastRequestedFresh = false;
    bool motionActive = false, motionDirty = false;
    Stage strictStage = Stage::None;
    int baseMinimum = 22;
    int burstThresholdBytes = kSharpBurstFrameBytes;
    int motionStreak = 0;
    std::int64_t freshCooldownUntilMs = -1;
    std::int64_t lastMotionCaptureMs = -1;
    QualityRange applied {22, 51};
};
}
