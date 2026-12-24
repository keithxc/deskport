#pragma once

#include <QtGlobal>
#include <algorithm>

namespace DeskPortRecovery {

// Total bounded automatic network/resume recovery budget (120 seconds).
constexpr qint64 WindowMs = 120000;
// A stable stream running longer than this resets prior recovery history.
constexpr qint64 StableStreamResetMs = 10000;
// Hard safety ceiling on retry attempts within one recovery window.
// Normal 1s/2s/4s capped backoff fits at most ~31 attempts in 120s, so the
// 120-second deadline is the real bound and this only guards against anomalies.
constexpr int MaxAttempts = 40;

// Backoff schedule for continuation retry attempt >= 1: 1s, 2s, 4s, 4s, ...
inline int retryDelayMs(int attempt) {
    const int exponent = std::clamp(attempt - 1, 0, 2);
    return std::min(4000, 1000 << exponent);
}

// Evaluate whether another automatic network recovery retry may be scheduled.
// Updates deadlineMs and attempt in place on a fresh window or post-stable reset.
// Returns false when the 120s budget would expire before the next retry fires,
// preventing dead sleeps past the deadline.
inline bool canScheduleRetry(qint64 nowMs, qint64& deadlineMs, int& attempt, qint64 streamStartedAtMs) {
    if (streamStartedAtMs > 0 && nowMs - streamStartedAtMs > StableStreamResetMs) {
        deadlineMs = 0;
        attempt = 0;
    }
    if (deadlineMs <= 0) {
        deadlineMs = nowMs + WindowMs;
    } else if (deadlineMs > nowMs + WindowMs) {
        // Clamp if the system wall clock stepped backwards during recovery.
        deadlineMs = nowMs + WindowMs;
    }
    if (nowMs >= deadlineMs || attempt >= MaxAttempts) {
        return false;
    }
    const int nextDelay = retryDelayMs(attempt + 1);
    return nowMs + nextDelay < deadlineMs;
}

} // namespace DeskPortRecovery
