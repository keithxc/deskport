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
constexpr int kSharpRefineMinQp = 18;
constexpr int kSharpRefineMaxQp = 26;
constexpr int kSharpRecoveryIdrMinQp = 28;
constexpr int kSharpSmallUpdateBytes = 512;
constexpr int kSharpBurstFrameBytes = 24576;
constexpr std::int64_t kSharpDropCooldownMs = 1200;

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
// 2. First stationary refinement duplicate after a change: sharpen to [18, 26]
//    so stopped text converges cleanly in one pass without a first-frame spike.
// 3. Subsequent refinement, idle and recovery pictures restore the base floor
//    and full QP 51 range.
class PictureQuality {
public:
    void configured(bool enabled, int minQp = 22) {
        active = enabled;
        baseMinimum = minQp;
        applied = {minQp, 51}; // the regular rate setter successfully wrote this range
        strictStage = Stage::None;
        if (!active) {
            fresh = refine = retry = retryNeedsRefine = lastRequestedFresh = false;
            freshCooldownUntilMs = -1;
        }
    }

    // Mark a popped capture; conversion failure exits before it is consumed.
    // Continuous motion keeps re-marking fresh, staying at QP 30 (or lenient
    // QP 51 during a drop cooldown) until motion stops.
    void captured() {
        if (active) {
            fresh = true;
            refine = false;
        }
    }

    // Tiny updates (e.g. blinking caret / clock tick) do not need an extra
    // stationary sharpen pass; real edits and scene switches retain refine.
    // While an active motion-drop cooldown is running, sustained non-tiny frames
    // slide the cooldown forward so continuous scrolling does not suffer a
    // periodic QP-30 drop; a large burst frame (>= 24 KB) also arms cooldown
    // proactively so VideoToolbox can drain its VBV bucket smoothly at QP 51
    // instead of immediately dropping the next frame at QP 30.
    void noteEncoded(int bytes, std::int64_t nowMs = -1) {
        const bool inCooldown = nowMs >= 0 && freshCooldownUntilMs >= 0 && nowMs < freshCooldownUntilMs;
        if (bytes >= 0 && bytes <= kSharpSmallUpdateBytes) {
            if (lastRequestedFresh && !inCooldown) refine = false;
        } else if (nowMs >= 0 &&
                   ((bytes >= kSharpBurstFrameBytes) ||
                    (bytes > kSharpSmallUpdateBytes && inCooldown))) {
            freshCooldownUntilMs = std::max(freshCooldownUntilMs, nowMs + kSharpDropCooldownMs);
        }
    }

    bool pendingRefine() const { return active && refine; }

    QualityRange requestedRange(bool key, std::int64_t nowMs = -1, bool recoveryKey = false) {
        if (key || !active) {
            strictStage = Stage::None;
            fresh = refine = retry = retryNeedsRefine = lastRequestedFresh = false;
            freshCooldownUntilMs = -1;
            if (key && recoveryKey) {
                return {std::max(baseMinimum, kSharpRecoveryIdrMinQp), 51};
            }
            return {baseMinimum, 51};
        }
        if (retry) {
            const bool sharpenAfterRetry = fresh || retryNeedsRefine;
            strictStage = Stage::None;
            fresh = retry = retryNeedsRefine = lastRequestedFresh = false;
            refine = sharpenAfterRetry;
            return {baseMinimum, 51};
        }
        if (fresh) {
            fresh = false;
            refine = true;
            lastRequestedFresh = true;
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
            // draining from a recent burst/drop so [18, 26] does not immediately
            // drop and retry in a loop on 1 Hz menu-bar clock ticks.
            if (nowMs >= 0 && nowMs < freshCooldownUntilMs) {
                strictStage = Stage::None;
                return {baseMinimum, 51};
            }
            refine = false;
            strictStage = Stage::Refine;
            return {std::min(baseMinimum, kSharpRefineMinQp), kSharpRefineMaxQp};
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
    // While already in a motion-drop/VBV cooldown, lenient QP 51 drops also
    // slide the cooldown forward so strict QP 30 never re-engages mid-drain;
    // idle skips outside cooldown never arm it spuriously.
    void completed(bool currentPictureProduced, std::int64_t nowMs = -1) {
        if (!currentPictureProduced) {
            if (strictStage != Stage::None) {
                retry = true;
                retryNeedsRefine = (strictStage == Stage::Fresh);
                refine = false;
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
    enum class Stage { None, Fresh, Refine };
    bool active = false, fresh = false, refine = false, retry = false, retryNeedsRefine = false, lastRequestedFresh = false;
    Stage strictStage = Stage::None;
    int baseMinimum = 22;
    std::int64_t freshCooldownUntilMs = -1;
    QualityRange applied {22, 51};
};
}
