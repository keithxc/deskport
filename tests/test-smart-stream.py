#!/usr/bin/env python3
"""Pure streaming-policy tests. No capture, personal hosts or input injection."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os, pathlib, subprocess, tempfile, sys
root = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="deskport-smart-") as tmp:
    binary = pathlib.Path(tmp) / "test"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-I", str(root), str(root / "tests/smart-stream.cpp"), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

    # Exercise the verbatim connectionSawFrame / connectionReceivedCompleteFrame
    # loss-status detector from moonlight-common-c/src/ControlStream.c.
    ctrl = (root / "moonlight-common-c/moonlight-common-c/src/ControlStream.c").read_text()
    defs_start = ctrl.index("#define CONN_IMMEDIATE_POOR_LOSS_RATE")
    defs_end = ctrl.index("#define CONN_STATUS_SAMPLE_PERIOD", defs_start)
    defs_end = ctrl.index("\n", defs_end) + 1
    saw_start = ctrl.index("void connectionReceivedCompleteFrame(")
    saw_end = ctrl.index("// Reads an NV control stream packet", saw_start)
    # Drop connectionSendFrameFecStatus between the two functions so the slice
    # stays self-contained without ENet/LBQ stubs.
    fec_start = ctrl.index("void connectionSendFrameFecStatus(", saw_start)
    fec_end = ctrl.index("void connectionSawFrame(", fec_start)
    slice_c = ctrl[defs_start:defs_end] + "\n" + ctrl[saw_start:fec_start] + "\n" + ctrl[fec_end:saw_end]
    conn_c = pathlib.Path(tmp) / "conn-status.c"
    conn_c.write_text('''#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define CONN_STATUS_OKAY 0
#define CONN_STATUS_POOR 1
#define LC_ASSERT_VT(x) assert(x)
static inline bool isBefore32(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }
static uint64_t fakeNowMs = 0;
static uint64_t PltGetMillis(void) { return fakeNowMs; }
static int statusEvents[32];
static int statusCount = 0;
static void onStatus(int s) { statusEvents[statusCount++] = s; }
static struct { void (*connectionStatusUpdate)(int); } ListenerCallbacks = { onStatus };
static uint32_t lastGoodFrame = 0, lastSeenFrame = 0;
static int intervalGoodFrameCount = 0, intervalTotalFrameCount = 0;
static uint64_t intervalStartTimeMs = 0, firstFrameTimeMs = 0;
static int lastIntervalLossPercentage = 0, lastIntervalLostFrames = 0;
static int lastConnectionStatusUpdate = CONN_STATUS_OKAY;
''' + slice_c + '''
static void reset_state(void) {
    lastGoodFrame = lastSeenFrame = 0;
    intervalGoodFrameCount = intervalTotalFrameCount = 0;
    intervalStartTimeMs = firstFrameTimeMs = 0;
    lastIntervalLossPercentage = lastIntervalLostFrames = 0;
    lastConnectionStatusUpdate = CONN_STATUS_OKAY;
    statusCount = 0;
    fakeNowMs = 1000;
}
int main(void) {
    // Low-fps saver window (3 frames in 3 s): 1 lost frame (33%) must NOT immediately
    // trigger CONN_STATUS_POOR; 2 consecutive 1-frame-loss windows must NOT either.
    reset_state();
    connectionSawFrame(1); connectionReceivedCompleteFrame(1);
    fakeNowMs = 4500; // past initial settle period
    connectionSawFrame(2); connectionReceivedCompleteFrame(2);
    connectionSawFrame(3); connectionReceivedCompleteFrame(3);
    connectionSawFrame(5); connectionReceivedCompleteFrame(5); // 1 frame (#4) lost out of 3 (33%)
    fakeNowMs = 7600;
    connectionSawFrame(6); connectionReceivedCompleteFrame(6);
    assert(statusCount == 0);
    // Second consecutive low-fps window with 1 lost frame out of 3 (33%): still no alert.
    connectionSawFrame(7); connectionReceivedCompleteFrame(7);
    connectionSawFrame(9); connectionReceivedCompleteFrame(9);
    fakeNowMs = 10700;
    connectionSawFrame(10); connectionReceivedCompleteFrame(10);
    assert(statusCount == 0);

    // Real burst loss: 3 lost frames out of 6 (50% >= 30% and lost >= 3) warns immediately,
    // then a clean 3 s interval clears back to CONN_STATUS_OKAY.
    reset_state();
    connectionSawFrame(1); connectionReceivedCompleteFrame(1);
    fakeNowMs = 4500;
    connectionSawFrame(2); connectionReceivedCompleteFrame(2);
    connectionSawFrame(3); connectionReceivedCompleteFrame(3);
    connectionSawFrame(7); connectionReceivedCompleteFrame(7); // 3 lost (#4,#5,#6) out of 5 -> 60%
    fakeNowMs = 7600;
    connectionSawFrame(8); connectionReceivedCompleteFrame(8);
    assert(statusCount == 1 && statusEvents[0] == CONN_STATUS_POOR);
    for (uint32_t f = 9; f <= 20; ++f) { connectionSawFrame(f); connectionReceivedCompleteFrame(f); }
    fakeNowMs = 10700;
    connectionSawFrame(21); connectionReceivedCompleteFrame(21);
    assert(statusCount == 2 && statusEvents[1] == CONN_STATUS_OKAY);

    // Consecutive moderate loss: 2 lost out of 10 (20%) twice in a row triggers POOR.
    reset_state();
    connectionSawFrame(1); connectionReceivedCompleteFrame(1);
    fakeNowMs = 4500;
    for (uint32_t f = 2; f <= 9; ++f) { connectionSawFrame(f); connectionReceivedCompleteFrame(f); }
    connectionSawFrame(12); connectionReceivedCompleteFrame(12); // 2 lost out of 10 = 20%
    fakeNowMs = 7600;
    connectionSawFrame(13); connectionReceivedCompleteFrame(13);
    assert(statusCount == 0); // first moderate window waits for confirmation
    for (uint32_t f = 14; f <= 20; ++f) { connectionSawFrame(f); connectionReceivedCompleteFrame(f); }
    connectionSawFrame(23); connectionReceivedCompleteFrame(23); // 2 lost out of 10 = 20%
    fakeNowMs = 10700;
    connectionSawFrame(24); connectionReceivedCompleteFrame(24);
    assert(statusCount == 1 && statusEvents[0] == CONN_STATUS_POOR);
    puts("PASS: ControlStream low-fps and burst connection status thresholds");
    return 0;
}
''')
    conn_bin = pathlib.Path(tmp) / "conn-status"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                    str(conn_c), "-o", str(conn_bin)], check=True)
    subprocess.run([str(conn_bin)], check=True)

if sys.platform == "darwin":
    with tempfile.TemporaryDirectory(prefix="deskport-pixels-") as tmp:
        binary = pathlib.Path(tmp) / "test"
        subprocess.run(["xcrun", "clang++", "-std=c++17", "-O2", "-I", str(root), str(root / "tests/smart-pixels.cpp"), "-framework", "CoreVideo", "-framework", "CoreFoundation", "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
