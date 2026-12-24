#!/usr/bin/env python3
"""Verify the 120-second desktop recovery budget and anti-fighting invariants."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

# 1. Verify production wiring invariants so regressions cannot silently re-enable
# 30s/5-attempt caps or client-vs-client fighting.
continuity = (root / 'app/streaming/session-continuity.cpp').read_text()
adaptive = (root / 'app/streaming/session-adaptive.cpp').read_text()
callbacks = (root / 'app/streaming/session-callbacks.cpp').read_text()
session_cpp = (root / 'app/streaming/session.cpp').read_text()
display_cpp = (root / 'app/backend/adaptivedisplay.cpp').read_text()
peer_session = (root / 'app/backend/peermanager-session.cpp').read_text()

assert 'DeskPortRecovery::canScheduleRetry(' in continuity
assert 'm_AdaptiveDisplay->wasTakenOver()' in continuity
assert 'if (m_NetworkRetry && m_AdaptiveDisplay && !m_AdaptiveDisplay->retryable()) return false;' in continuity
assert 'const bool allowTakeover = !m_RecoveryDeadline && !m_SystemResume;' in adaptive
assert adaptive.count('allowTakeover') >= 4
assert 'errorCode != 409' in callbacks
assert 'm_AdaptiveDisplay->wasTakenOver(errorCode == 409 ? 1500 : 0)' in callbacks
assert 'DeskPortRecovery::WindowMs' in session_cpp
assert 'Another device owns this DeskPort session' in session_cpp
assert 'if (!m_AllowTakeover || state["challenge"].toString().isEmpty())' in display_cpp
assert 'sendRelease = m_Release && m_Lifecycle && sessionAdmitted && !m_TakenOver;' in display_cpp
assert 'm_Host->browserSessionBusy()' in peer_session

# 2. Compile and run behavioral checks directly against app/streaming/sessionrecovery.h.
source = r'''
#include <cassert>
#include <cstdint>
#include <iostream>

// Minimal QtGlobal stand-in so the header compiles without a full Qt link.
using qint64 = std::int64_t;
#define QTGLOBAL_H
#include "app/streaming/sessionrecovery.h"

int main() {
    using namespace DeskPortRecovery;

    // Budget and backoff schedule.
    assert(WindowMs == 120000);
    assert(retryDelayMs(0) == 1000);
    assert(retryDelayMs(1) == 1000);
    assert(retryDelayMs(2) == 2000);
    assert(retryDelayMs(3) == 4000);
    assert(retryDelayMs(4) == 4000);
    assert(retryDelayMs(25) == 4000);

    // 1. Simulate a 69-second blackout with 4s TCP timeouts (8s/cycle) and
    // verify retries keep running well past attempt 5 and succeed at t=70s.
    {
        qint64 now = 1000000;
        qint64 deadline = 0;
        int attempt = 0;
        int retries = 0;
        while (now < 1000000 + 70000) {
            assert(canScheduleRetry(now, deadline, attempt, 0));
            assert(deadline == 1000000 + 120000);
            ++attempt;
            ++retries;
            now += retryDelayMs(attempt) + 4000; // backoff + TCP connect timeout
        }
        assert(retries > 5);
        assert(now < deadline);
    }

    // 2. Simulate a full 120-second outage with instant TCP failures (0ms).
    // Must cover ~116-119s, never exceed 120s, and never schedule a retry that
    // would sleep past the 120s deadline.
    {
        const qint64 start = 2000000;
        qint64 now = start;
        qint64 deadline = 0;
        int attempt = 0;
        while (canScheduleRetry(now, deadline, attempt, 0)) {
            ++attempt;
            const int delay = retryDelayMs(attempt);
            assert(now + delay < start + WindowMs);
            now += delay;
        }
        assert(attempt >= 28 && attempt <= MaxAttempts);
        assert(now >= start + WindowMs - 4000);
        assert(now < start + WindowMs);
    }

    // 3. Stable stream (> 10s) resets recovery history for a later outage.
    {
        qint64 deadline = 5000000;
        int attempt = 12;
        const qint64 streamStarted = 4980000;
        const qint64 laterDrop = streamStarted + StableStreamResetMs + 1;
        assert(canScheduleRetry(laterDrop, deadline, attempt, streamStarted));
        assert(attempt == 0);
        assert(deadline == laterDrop + WindowMs);
    }

    // 4. Short stream (<= 10s) preserves the existing 120s budget and attempt count.
    {
        const qint64 start = 6000000;
        qint64 deadline = start + WindowMs;
        int attempt = 4;
        const qint64 streamStarted = start + 15000;
        const qint64 drop = streamStarted + 5000;
        assert(canScheduleRetry(drop, deadline, attempt, streamStarted));
        assert(attempt == 4);
        assert(deadline == start + WindowMs);
    }

    // 5. Backwards wall-clock jump clamps deadline to now + WindowMs.
    {
        const qint64 jumpedNow = 1000000;
        qint64 deadline = jumpedNow + 3600000; // 1 hour ahead after NTP step back
        int attempt = 2;
        assert(canScheduleRetry(jumpedNow, deadline, attempt, 0));
        assert(deadline == jumpedNow + WindowMs);
    }

    // 6. Hard safety cap stops at MaxAttempts even if time stands still.
    {
        qint64 now = 7000000;
        qint64 deadline = now + WindowMs;
        int attempt = MaxAttempts;
        assert(!canScheduleRetry(now, deadline, attempt, 0));
    }

    std::cout << "PASS: 120s session recovery budget and anti-fighting checks\n";
    return 0;
}
'''

compiler = os.environ.get('CXX') or shutil.which('c++') or shutil.which('clang++') or shutil.which('g++')
assert compiler, 'No C++ compiler found'
with tempfile.TemporaryDirectory(prefix='deskport-recovery-test-') as tmp:
    cpp = Path(tmp) / 'test_recovery.cpp'
    exe = Path(tmp) / 'test_recovery'
    cpp.write_text(source)
    # Provide a local QtGlobal shim header so <QtGlobal> resolves cleanly.
    (Path(tmp) / 'QtGlobal').write_text('#pragma once\n#include <cstdint>\nusing qint64 = std::int64_t;\n')
    subprocess.run([compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    f'-I{tmp}', f'-I{root}', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
