// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace deskport {
// VideoToolbox's motion search was measured to lose a vertical text scroll
// between 88 and 96 px per encoded frame, at 2560x1440 and 5104x2720 alike:
// quality collapsed from ~50 to ~20 dB PSNR at any bitrate, while the same
// distance spread over more frames kept ~50 dB with far fewer bits.
// Steps are bounded in captured pixels: a 2x display doubles every point, and
// a 5K encode can sample only every other 60 Hz frame, so 40 px per 16 ms keeps
// one encoded frame at or under ~80 px.
constexpr int kMaxScrollStepPixels = 40;
constexpr int kScrollStepMs = 16;
constexpr int kWheelDelta = 120;
inline int scrollStepPoints(double backingScale) {
    return std::max(4, static_cast<int>(kMaxScrollStepPixels / std::max(1.0, backingScale)));
}

struct ScrollStep {
    int vertical = 0, horizontal = 0;
    bool empty() const { return !vertical && !horizontal; }
};

// Accumulates scroll distance and releases it within a continuous pixel budget
// (token bucket). Smooth continuous scrolls within 40 px / 16 ms pass with zero
// lockout delay; large discrete bursts pace cleanly at maxStep per 16 ms. Total
// distance and direction are preserved; opposite input cancels pending distance.
class ScrollPacer {
public:
    void add(int vertical, int horizontal) { pendingV += vertical; pendingH += horizontal; }
    // Accumulate high-resolution wheel deltas (1/120th detent) before dividing
    // into whole points so slow touchpad increments never truncate to zero.
    void addHighRes(int highResV, int highResH, int pixelsPerLine, int linesPerDetent) {
        const std::int64_t scale = static_cast<std::int64_t>(std::max(1, pixelsPerLine)) *
                                   std::max(1, linesPerDetent);
        accumulateAxis(pendingV, remainderV, highResV, scale);
        accumulateAxis(pendingH, remainderH, highResH, scale);
    }
    bool pending() const { return pendingV || pendingH; }
    ScrollStep take(int maxStep) {
        maxStep = std::max(1, maxStep);
        const ScrollStep step {std::clamp(pendingV, -maxStep, maxStep),
                               std::clamp(pendingH, -maxStep, maxStep)};
        pendingV -= step.vertical;
        pendingH -= step.horizontal;
        return step;
    }
    // Release whatever pending distance fits in the refilled sliding budget.
    // Smooth 60/120 Hz streams under the encoder cap bypass the timer thread
    // even with Wi-Fi arrival jitter (< 16 ms between packets).
    ScrollStep takeAvailable(int maxStep, std::int64_t nowUs) {
        maxStep = std::max(1, maxStep);
        refillBudget(maxStep, nowUs);
        const int available = std::min(maxStep, static_cast<int>(budget));
        if (available <= 0) return {};
        const ScrollStep step = take(available);
        const int used = std::max(std::abs(step.vertical), std::abs(step.horizontal));
        budget = std::max(0.0, budget - static_cast<double>(used));
        return step;
    }
    // Microseconds until the budget refills enough for the next full paced step.
    // Returns 0 when nothing is pending or the next full step is already ready.
    std::int64_t waitUs(int maxStep, std::int64_t nowUs) {
        if (!pending()) return 0;
        maxStep = std::max(1, maxStep);
        refillBudget(maxStep, nowUs);
        const int want = std::min(maxStep, std::max(std::abs(pendingV), std::abs(pendingH)));
        if (budget >= static_cast<double>(want)) return 0;
        const double deficit = static_cast<double>(want) - budget;
        const auto us = static_cast<std::int64_t>(
            std::ceil(deficit * (kScrollStepMs * 1000.0) / static_cast<double>(maxStep)));
        return std::clamp<std::int64_t>(us, 1000, kScrollStepMs * 1000);
    }
    void clear() {
        pendingV = pendingH = 0;
        remainderV = remainderH = 0;
        budget = 0.0;
        lastBudgetUs = 0;
        hasBudgetTime = false;
    }
private:
    void refillBudget(int maxStep, std::int64_t nowUs) {
        const double cap = static_cast<double>(maxStep);
        if (!hasBudgetTime) {
            budget = cap;
            lastBudgetUs = nowUs;
            hasBudgetTime = true;
            return;
        }
        if (nowUs > lastBudgetUs) {
            const double refill = static_cast<double>(nowUs - lastBudgetUs) * cap / (kScrollStepMs * 1000.0);
            budget = std::min(cap, budget + refill);
            lastBudgetUs = nowUs;
        } else {
            budget = std::min(budget, cap);
        }
    }
    static void accumulateAxis(int& pending, std::int64_t& remainder, int highRes, std::int64_t scale) {
        if (highRes == 0) return;
        const std::int64_t scaled = static_cast<std::int64_t>(highRes) * scale;
        if ((remainder > 0 && scaled < 0) || (remainder < 0 && scaled > 0)) {
            remainder = 0;
        }
        const std::int64_t total = remainder + scaled;
        pending += static_cast<int>(total / kWheelDelta);
        remainder = total % kWheelDelta;
    }
    int pendingV = 0, pendingH = 0;
    std::int64_t remainderV = 0, remainderH = 0;
    double budget = 0.0;
    std::int64_t lastBudgetUs = 0;
    bool hasBudgetTime = false;
};
}
