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
constexpr int kSharpSmallUpdateBytes = 512;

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
        if (!active) { fresh = refine = retry = retryNeedsRefine = false; }
    }

    // Mark a popped capture; conversion failure exits before it is consumed.
    // Continuous motion keeps re-marking fresh, staying at QP 34 until motion stops.
    void captured() {
        if (active) {
            fresh = true;
            refine = false;
        }
    }

    // Tiny updates (e.g. blinking caret / clock tick) do not need an extra
    // stationary sharpen pass; real edits and scene switches retain refine.
    void noteEncoded(int bytes) {
        if (bytes >= 0 && bytes <= kSharpSmallUpdateBytes) refine = false;
    }

    bool pendingRefine() const { return active && refine; }

    QualityRange requestedRange(bool key) {
        if (key || !active) {
            strictStage = Stage::None;
            fresh = refine = retry = retryNeedsRefine = false;
            return {baseMinimum, 51};
        }
        if (retry) {
            const bool sharpenAfterRetry = fresh || retryNeedsRefine;
            strictStage = Stage::None;
            fresh = retry = retryNeedsRefine = false;
            refine = sharpenAfterRetry;
            return {baseMinimum, 51};
        }
        if (fresh) {
            fresh = false;
            refine = true;
            strictStage = Stage::Fresh;
            return {baseMinimum, kSharpFreshMaxQp};
        }
        if (refine) {
            refine = false;
            strictStage = Stage::Refine;
            return {std::min(baseMinimum, kSharpRefineMinQp), kSharpRefineMaxQp};
        }
        strictStage = Stage::None;
        return {baseMinimum, 51};
    }

    int requestedMaximum(bool key) { return requestedRange(key).maximum; }
    bool needsRange(QualityRange requested) const { return applied != requested; }
    bool needsMaximum(int requested) const { return applied.maximum != requested; }
    int appliedMinimum() const { return applied.minimum; }
    void appliedRange(QualityRange value) { applied = value; }
    void appliedMaximum(int value) { applied.maximum = value; }

    // Only output for this call's logical frame counts. A delayed older packet
    // is not proof that the new picture survived the bounded attempt.
    void completed(bool currentPictureProduced) {
        if (strictStage != Stage::None && !currentPictureProduced) {
            retry = true;
            retryNeedsRefine = (strictStage == Stage::Fresh);
            refine = false;
        }
        strictStage = Stage::None;
    }

private:
    enum class Stage { None, Fresh, Refine };
    bool active = false, fresh = false, refine = false, retry = false, retryNeedsRefine = false;
    Stage strictStage = Stage::None;
    int baseMinimum = 22;
    QualityRange applied {22, 51};
};
}
