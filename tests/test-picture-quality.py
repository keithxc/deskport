#!/usr/bin/env python3
"""Run per-picture QP policy and verbatim production adapter blocks without VT."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

from pathlib import Path
import os
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CXX = os.environ.get('CXX', 'c++')


def compile_run(path, source):
    path.write_text(source)
    binary = path.with_suffix('')
    subprocess.run([CXX, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-I', str(path.parent / 'c-api'), '-I', str(ROOT), str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


HARNESS = r'''
#include "host/common/picturequality.h"
#include "host/common/ratecontrol.h"
#include "host/macos/vtclock.h"
#include <cassert>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <memory>
#include <limits>
#include <optional>
#include <utility>
#include <vector>
struct Log { template<typename T> Log& operator<<(const T&) { return *this; } };
#define BOOST_LOG(level) Log{}
constexpr int AV_FRAME_FLAG_KEY = 1;
constexpr int EOF_CODE = -12;
#define AVERROR(value) (-(value))
#define AVERROR_EOF EOF_CODE
#include "tests/picture-vt-double.h"
#include "host/macos/vtbitrate.h"
struct Base {
    virtual ~Base() = default;
    virtual bool deskport_set_bitrate(int, bool, bool) = 0;
};
struct avcodec_encode_session_t : Base {
    std::unique_ptr<Context> avcodec_ctx = std::make_unique<Context>();
    deskport::PictureQuality deskport_quality;
    int deskport_initial_kbps = 0;
    std::int64_t deskport_previous_limit_bps = 0;
    bool deskport_saver_configured = false;
    bool deskport_complete_vt_frames = false;
    deskport::vt::FrameClock deskport_clock;
    std::int64_t deskport_last_submitted_pts = -1;
    int deskport_applied_min_qp = 0;
    bool deskport_recovery_idr_qp = false;
__SETTER__
};
void capture(std::unique_ptr<Base>& session) {
__CAPTURE__
}
struct Call { std::int64_t frame_nr, native = -1; std::int64_t nowUs = -1; bool currentProduced = false; };
int before(avcodec_encode_session_t& session, Call& call, bool key = false) {
    struct Frame { int flags; } value {key ? AV_FRAME_FLAG_KEY : 0};
    auto* frame = &value;
    auto& ctx = session.avcodec_ctx;
    const auto frame_nr = call.frame_nr;
    const bool deskport_vt_codec = true;
    const bool deskport_quality_vt = session.deskport_complete_vt_frames;
    const std::int64_t deskport_now_us = call.nowUs >= 0 ? call.nowUs : call.frame_nr * 125000;
__BEFORE__
    call.native = *session.deskport_clock.submit(deskport_now_us, call.frame_nr, 1, 60);
    return 0;
}
int output(avcodec_encode_session_t& session, Call& call, std::int64_t native) {
    struct Packet { std::int64_t pts; } value {native}; auto* av_packet = &value;
    const bool deskport_timed_vt = true;
    const auto frame_nr = call.frame_nr;
    auto& deskport_current_produced = call.currentProduced;
__OUTPUT__
    return 0;
}
int finish(avcodec_encode_session_t& session, Call& call) {
    const bool deskport_quality_vt = session.deskport_complete_vt_frames;
    const std::int64_t deskport_now_us = call.nowUs >= 0 ? call.nowUs : call.frame_nr * 125000;
    auto& deskport_current_produced = call.currentProduced;
    const int ret = AVERROR(EAGAIN);
__DRAIN__
    return -2;
}
int main() {
    auto encoder = std::make_unique<avcodec_encode_session_t>();
    auto* ptr = encoder.get(); auto& ctx = *ptr->avcodec_ctx;
    std::unique_ptr<Base> base = std::move(encoder);
    assert(ptr->deskport_set_bitrate(992, false, true));
    assert(ctx.min == 22 && ctx.max == 51);
    assert(ctx.expected == 8 && ctx.framerate.num == 60 && ctx.framerate.den == 1);
    assert((ctx.operations == std::vector<char>{'F', 'R', 'L'}));
    const auto propertyCalls = ctx.operations.size();
    for (const double invalid : {0.0, -1.0, 1001.0, std::numeric_limits<double>::infinity(),
                                 -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        assert(!deskport::vt::applyExpectedFrameRate(&ctx, invalid));
        assert(ctx.expected == 8 && ctx.operations.size() == propertyCalls);
    }
    assert(ctx.average == 992000 && ctx.limitBytes == 992000 * 2 / 8 && ctx.limitSeconds == 1);
    assert(ptr->deskport_initial_kbps == 15000 && ptr->deskport_previous_limit_bps == 992000 * 2);
    assert(ptr->deskport_complete_vt_frames);
    const auto callsBeforeInvalid = ctx.propertyCalls;
    for (int invalid : {0, -1, 15001, 200001}) assert(!ptr->deskport_set_bitrate(invalid, false, true));
    assert(ctx.propertyCalls == callsBeforeInvalid && ctx.average == 992000);
    ctx.writes.clear();
    Call idle {0}; assert(before(*ptr, idle) == 0 && ctx.writes.empty());
    assert(finish(*ptr, idle) == 0);
    capture(base); // image was popped/converted, but gate may delay submission
    capture(base);
    Call fresh {1}; assert(before(*ptr, fresh) == 0 && ctx.min == 22 && ctx.max == 30);
    assert((ctx.writes == Writes{{'M',30}}));
    assert(output(*ptr, fresh, fresh.native) == 0);
    assert(finish(*ptr, fresh) == 0); // EAGAIN after current output is not a drop
    Call sharpen {110}; assert(before(*ptr, sharpen) == 0 && ctx.min == 16 && ctx.max == 22);
    assert(output(*ptr, sharpen, sharpen.native) == 0 && finish(*ptr, sharpen) == 0);
    Call polish {111}; assert(before(*ptr, polish) == 0 && ctx.min == 14 && ctx.max == 20);
    assert(output(*ptr, polish, polish.native) == 0 && finish(*ptr, polish) == 0);
    ctx.writes.clear();
    capture(base);
    Call nextFresh {2}; assert(before(*ptr, nextFresh) == 0 && ctx.min == 22 && ctx.max == 30);
    assert(finish(*ptr, nextFresh) == 0); // current strict picture dropped
    capture(base);
    Call retry {3}; assert(before(*ptr, retry) == 0 && ctx.min == 22 && ctx.max == 51);
    assert(output(*ptr, retry, retry.native) == 0 && finish(*ptr, retry) == 0);
    // Retried fresh capture keeps stationary sharpen deferred during the 1200 ms
    // VBV-drain cooldown (nextFresh dropped at 250 ms -> cooldown until 1450 ms),
    // then runs [16, 22] -> [14, 20] once cooldown expires.
    Call retrySharpenDeferred {4, -1, 600000}; assert(before(*ptr, retrySharpenDeferred) == 0 && ctx.min == 22 && ctx.max == 51);
    assert(output(*ptr, retrySharpenDeferred, retrySharpenDeferred.native) == 0 && finish(*ptr, retrySharpenDeferred) == 0);
    Call retrySharpen {5, -1, 1500000}; assert(before(*ptr, retrySharpen) == 0 && ctx.min == 16 && ctx.max == 22);
    assert(output(*ptr, retrySharpen, retrySharpen.native) == 0 && finish(*ptr, retrySharpen) == 0);
    Call retryPolish {6, -1, 1600000}; assert(before(*ptr, retryPolish) == 0 && ctx.min == 14 && ctx.max == 20);
    assert(output(*ptr, retryPolish, retryPolish.native) == 0 && finish(*ptr, retryPolish) == 0);
    Call refine {16, -1, 1700000}; assert(before(*ptr, refine) == 0 && ctx.min == 22 && ctx.max == 51);
    const auto writes = ctx.writes.size();
    assert(finish(*ptr, refine) == 0 && ctx.writes.size() == writes);

    // Delayed old output does not prove that the current strict picture exists.
    // Advance past the prior drop's 1200 ms cooldown before checking a fresh strict attempt.
    capture(base);
    Call strict {7, -1, 2000000}; assert(before(*ptr, strict) == 0 && ctx.min == 22 && ctx.max == 30);
    assert(output(*ptr, strict, refine.native) == 0 && !strict.currentProduced);
    assert(finish(*ptr, strict) == 0);
    capture(base);
    Call forced {8, -1, 2125000}; assert(before(*ptr, forced) == 0 && ctx.min == 22 && ctx.max == 51);
    assert(finish(*ptr, forced) == 0);

    // Initial saver KEY (frame_nr <= 1) keeps min_qp 22; mid-stream recovery IDR
    // (frame_nr > 1) applies min_qp 28 (kRecoveryIdrMinQp) so Data saver recovery
    // keyframes do not burst 100+ KB on jittery links, then the next P-frame restores 22.
    static_assert(deskport::kSharpRecoveryIdrMinQp == deskport::kRecoveryIdrMinQp, "recovery IDR QP parity");
    capture(base);
    Call initKey {1, -1, 2200000}; assert(before(*ptr, initKey, true) == 0 && ctx.min == 22 && ctx.max == 51);
    assert(finish(*ptr, initKey) == 0);
    capture(base);
    Call key {9, -1, 2250000}; assert(before(*ptr, key, true) == 0 && ctx.min == 28 && ctx.max == 51);
    assert(finish(*ptr, key) == 0);
    capture(base);
    Call afterKey {10, -1, 2375000}; assert(before(*ptr, afterKey) == 0 && ctx.min == 22 && ctx.max == 30);
    assert(output(*ptr, afterKey, afterKey.native) == 0 && finish(*ptr, afterKey) == 0);
    assert(ctx.rateCalls == 1 && ctx.min == 22); // picture policy never changes Avg/DRL

    assert(ptr->deskport_set_bitrate(499, true, true));
    assert(ctx.min == 32 && ctx.max == 51 && ptr->deskport_complete_vt_frames);
    capture(base);
    Call congested {11}; assert(before(*ptr, congested) == 0 && ctx.max == 51);
    assert(finish(*ptr, congested) == 0);
    assert(ptr->deskport_set_bitrate(499, false, false));
    assert(ctx.expected == 60 && !ptr->deskport_complete_vt_frames);
    capture(base);
    Call ordinary {12}; assert(before(*ptr, ordinary) == 0 && ctx.min == 0 && ctx.max == 51);
    assert(finish(*ptr, ordinary) == 0);
    // Non-saver recovery IDR (frame_nr > 1) applies min_qp 28 for one frame,
    // then restores min_qp 0 on the next P-frame with zero writes afterward.
    ctx.writes.clear();
    Call initialKey {1}; assert(before(*ptr, initialKey, true) == 0 && ctx.min == 0 && ctx.writes.empty());
    Call recoveryKey {13}; assert(before(*ptr, recoveryKey, true) == 0 && ctx.min == 28 && ptr->deskport_recovery_idr_qp);
    assert((ctx.writes == Writes{{'m', 28}}));
    Call nextP {14}; assert(before(*ptr, nextP, false) == 0 && ctx.min == 0 && !ptr->deskport_recovery_idr_qp);
    assert((ctx.writes == Writes{{'m', 28}, {'m', 0}}));
    Call steadyP {15}; assert(before(*ptr, steadyP, false) == 0 && ctx.min == 0 && ctx.writes.size() == 2);

    // Without data saver only the original rate and QP-floor writes occur:
    // no cadence hint and no QP ceiling after the saver-off transition.
    const auto plainOps = ctx.operations.size(); const auto plainWrites = ctx.writes.size();
    assert(ptr->deskport_set_bitrate(499, false, false));
    assert(ctx.operations.size() == plainOps + 2 && ctx.operations[plainOps] == 'R' && ctx.operations.back() == 'L');
    assert(ctx.writes.size() == plainWrites + 1 && ctx.writes.back() == std::make_pair('m', 0));
    assert(ptr->deskport_set_bitrate(499, true, false) && ctx.min == 32 && ctx.max == 51);
    assert(ptr->deskport_set_bitrate(499, false, false) && ctx.min == 0);

    ctx.framerate = {60000, 1001};
    assert(ptr->deskport_set_bitrate(992, false, true));
    assert(ptr->deskport_set_bitrate(499, false, false));
    assert(std::abs(ctx.expected - 60000.0 / 1001) < 1e-9); // restore the negotiated rational, not rounded 60
    const auto averageBeforeHintFailure = ctx.average;
    ctx.expectedAccepted = false;
    assert(!ptr->deskport_set_bitrate(992, false, true));
    assert(ctx.average == averageBeforeHintFailure && ctx.expected == 60000.0 / 1001);
    assert(!ptr->deskport_saver_configured && ptr->deskport_previous_limit_bps == 499000);
    // A failed hint cannot silently claim complete policy success; rollback may
    // write the old rate even though the new rate was never attempted.
    ctx.expectedAccepted = true;

    assert(ptr->deskport_set_bitrate(499, false, true));
    capture(base);
    Call lowBudget {11}; assert(before(*ptr, lowBudget) == 0 && ctx.min == 22 && ctx.max == 51);
    assert(finish(*ptr, lowBudget) == 0); // effective low budget disables only Max26
    ctx.width = 1280; ctx.height = 800;
    assert(ptr->deskport_set_bitrate(351, false, true));
    capture(base);
    Call smallerPicture {12}; assert(before(*ptr, smallerPicture) == 0 && ctx.max == 30);
    assert(output(*ptr, smallerPicture, smallerPicture.native) == 0 && finish(*ptr, smallerPicture) == 0);
    ctx.width = 0;
    assert(ptr->deskport_set_bitrate(992, false, true));
    capture(base);
    Call invalidSize {13}; assert(before(*ptr, invalidSize) == 0 && ctx.max == 51);
    assert(finish(*ptr, invalidSize) == 0);
    ctx.width = 2040; ctx.height = 1228;
    assert(ptr->deskport_set_bitrate(992, false, true));
    capture(base); ctx.fail = 30;
    Call rejected {14}; assert(before(*ptr, rejected) == -1);
    assert(ctx.max == 51); // rejected setter never enters the applied cache
    assert(ptr->deskport_quality.needsMaximum(30));

    // Run the extracted production setter through each independent native
    // failure, with readable limits and FFmpeg's unreadable-limit fallback.
    // Failed transactions must retain both native values and owner caches.
    for (bool readable : {true, false}) {
        for (int stage = 1; stage <= 5; ++stage) {
            avcodec_encode_session_t transaction;
            auto& state = *transaction.avcodec_ctx;
            assert(transaction.deskport_set_bitrate(992, false, true));
            state.max = 26; // previous picture's strict bound
            transaction.deskport_quality.appliedMaximum(26);
            state.limitsReadable = readable;
            state.propertyCalls = 0; state.failAt = stage;
            assert(!transaction.deskport_set_bitrate(499, true, false));
            assert(state.average == 992000 && state.limitBytes == 992000 * 2 / 8 && state.limitSeconds == 1);
            assert(state.min == 22 && state.max == 26 && state.expected == 8);
            assert(transaction.deskport_previous_limit_bps == 992000 * 2 && transaction.deskport_saver_configured);
            assert(!transaction.deskport_quality.needsMaximum(26));
            state.failAt = 0;
            assert(transaction.deskport_set_bitrate(499, true, false));
            assert(state.average == 499000 && state.limitBytes == 499000 / 8 && state.limitSeconds == 1);
            assert(state.min == 32 && state.max == 51 && state.expected == 60);
            assert(transaction.deskport_previous_limit_bps == 499000 && !transaction.deskport_saver_configured);
            assert(liveCFValues == 0);
        }
    }
    avcodec_encode_session_t failedSnapshot;
    auto& snapshot = *failedSnapshot.avcodec_ctx;
    snapshot.copyFailKey = kVTCompressionPropertyKey_AverageBitRate;
    assert(!failedSnapshot.deskport_set_bitrate(992, false, true));
    assert(snapshot.propertyCalls == 0 && !failedSnapshot.deskport_saver_configured &&
           failedSnapshot.deskport_previous_limit_bps == 0);
    snapshot.copyFailKey = 0; snapshot.limitsReadable = false; snapshot.rc_max_rate = 0;
    assert(!failedSnapshot.deskport_set_bitrate(992, false, true));
    assert(snapshot.propertyCalls == 0);
    assert(liveCFValues == 0);

    // Live saver enable rebases FrameClock past prior untimed submissions.
    avcodec_encode_session_t liveToggle;
    liveToggle.deskport_last_submitted_pts = 45;
    assert(liveToggle.deskport_set_bitrate(992, false, true));
    assert(liveToggle.deskport_complete_vt_frames && liveToggle.deskport_clock.rebasedBefore() == 45);
    assert(liveToggle.deskport_clock.submit(1000000, 46, 1, 60) == 46);
    assert(liveToggle.deskport_set_bitrate(992, false, false));
    assert(!liveToggle.deskport_complete_vt_frames && liveToggle.deskport_clock.active());

    // Production adapter cooldown under 32 fps scrolling: after one QP 30 drop,
    // stay lenient QP 51 with zero property thrashing, then sharpen on stop.
    auto scrollEnc = std::make_unique<avcodec_encode_session_t>();
    auto* sp = scrollEnc.get(); auto& sc = *sp->avcodec_ctx;
    std::unique_ptr<Base> sbase = std::move(scrollEnc);
    assert(sp->deskport_set_bitrate(992, false, true));
    sc.writes.clear();
    capture(sbase);
    Call s0 {1, -1, 1000000}; assert(before(*sp, s0) == 0 && sc.max == 30);
    assert(finish(*sp, s0) == 0); // dropped at t=1000ms -> cooldown until 2200ms
    capture(sbase);
    Call s1 {2, -1, 1032000}; assert(before(*sp, s1) == 0 && sc.max == 51);
    assert(output(*sp, s1, s1.native) == 0 && finish(*sp, s1) == 0);
    const auto writesAfterRelax = sc.writes.size();
    for (int i = 0; i < 6; ++i) {
        capture(sbase);
        Call sn {3 + i, -1, 1064000 + i * 32000};
        assert(before(*sp, sn) == 0 && sc.max == 51);
        assert(output(*sp, sn, sn.native) == 0 && finish(*sp, sn) == 0);
    }
    assert(sc.writes.size() == writesAfterRelax); // zero QP property thrashing during scroll cooldown
    Call sStopDeferred {9, -1, 1300000}; assert(before(*sp, sStopDeferred) == 0 && sc.min == 22 && sc.max == 51);
    assert(output(*sp, sStopDeferred, sStopDeferred.native) == 0 && finish(*sp, sStopDeferred) == 0);
    Call sStop {10, -1, 2250000}; assert(before(*sp, sStop) == 0 && sc.min == 16 && sc.max == 22);
    assert(output(*sp, sStop, sStop.native) == 0 && finish(*sp, sStop) == 0);
    Call sStopFine {15, -1, 2325000}; assert(before(*sp, sStopFine) == 0 && sc.min == 14 && sc.max == 20);
    assert(output(*sp, sStopFine, sStopFine.native) == 0 && finish(*sp, sStopFine) == 0);
    capture(sbase);
    Call sMid {11, -1, 2400000}; assert(before(*sp, sMid) == 0 && sc.min == 22 && sc.max == 30);
    assert(finish(*sp, sMid) == 0); // strict fresh drop at t=2400ms arms cooldown until 3600ms
    capture(sbase);
    Call sDrain {12, -1, 3000000}; assert(before(*sp, sDrain) == 0 && sc.min == 22 && sc.max == 51);
    assert(finish(*sp, sDrain) == 0); // lenient VBV drop at t=3000ms slides cooldown until 4200ms
    capture(sbase);
    Call sStillDrain {13, -1, 3800000}; assert(before(*sp, sStillDrain) == 0 && sc.min == 22 && sc.max == 51);
    assert(output(*sp, sStillDrain, sStillDrain.native) == 0 && finish(*sp, sStillDrain) == 0);
    capture(sbase);
    Call sAfter {14, -1, 4250000}; assert(before(*sp, sAfter) == 0 && sc.min == 22 && sc.max == 30);
    assert(output(*sp, sAfter, sAfter.native) == 0 && finish(*sp, sAfter) == 0);

    // Interactive touch swipe: motion burst relaxes to [34, 51] with zero property
    // thrashing, then snaps straight to [16, 22] -> [14, 20] 65 ms after stop.
    capture(sbase);
    sp->deskport_quality.noteMotion(5000, true, false);
    Call m0 {16, -1, 5000000}; assert(before(*sp, m0) == 0 && sc.min == 22 && sc.max == 30);
    assert(output(*sp, m0, m0.native) == 0 && finish(*sp, m0) == 0);
    capture(sbase);
    sp->deskport_quality.noteMotion(5032, true, false);
    Call m1 {17, -1, 5032000}; assert(before(*sp, m1) == 0 && sc.min == 34 && sc.max == 51);
    assert(output(*sp, m1, m1.native) == 0 && finish(*sp, m1) == 0);
    const auto writesInMotion = sc.writes.size();
    for (int i = 0; i < 5; ++i) {
        capture(sbase);
        const std::int64_t ms = 5064 + i * 32;
        sp->deskport_quality.noteMotion(ms, true, false);
        Call mn {18 + i, -1, ms * 1000};
        assert(before(*sp, mn) == 0 && sc.min == 34 && sc.max == 51);
        assert(output(*sp, mn, mn.native) == 0 && finish(*sp, mn) == 0);
    }
    assert(sc.writes.size() == writesInMotion); // zero property thrashing while swiping
    Call mRefine {23, -1, 5260000}; assert(before(*sp, mRefine) == 0 && sc.min == 16 && sc.max == 22);
    assert(output(*sp, mRefine, mRefine.native) == 0 && finish(*sp, mRefine) == 0);
    Call mFine {24, -1, 5510000}; assert(before(*sp, mFine) == 0 && sc.min == 14 && sc.max == 20);
    assert(output(*sp, mFine, mFine.native) == 0 && finish(*sp, mFine) == 0);
}
'''

checkout = subprocess.check_output(['bash', str(ROOT / 'scripts/build-paths.sh'), 'checkout'], text=True).strip()
directory = Path(os.environ.get('DESKPORT_TEST_DIR', Path(checkout) / 'tests'))
directory.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='deskport-picture-', dir=directory) as tmp:
    work = Path(tmp)
    compile_run(work / 'portable.cpp', (ROOT / 'tests/picture-quality.cpp').read_text())
    for archive in ('sunshine-nix.tar.gz', 'sunshine.tar.gz'):
        target = work / archive.removesuffix('.tar.gz'); target.mkdir()
        with tarfile.open(ROOT / 'host/vendor' / archive) as stream:
            stream.extractall(target, filter='data')
        if not (target / 'src').exists():
            target = next(p for p in target.iterdir() if (p / 'src').exists())
        for name in ('smart-stream', 'session-settings', 'session-takeover', 'linux-display',
                     'encoder-policy', 'vt-drain', 'input-activity', 'sync-cadence', 'linux-cadence',
                     'pipewire-memory', 'remote-rate', 'data-saver', 'vt-drain'):
            subprocess.run(['python3', str(ROOT / f'host/overlays/patch-host-{name}.py'), str(target)], check=True)
        video = (target / 'src/video.cpp').read_text()
        begin = video.index('    bool deskport_set_bitrate(int kbps, bool constrained, bool saver) override')
        setter = video[begin:video.index('\n    }', begin) + len('\n    }')]
        begin = video.index('          if (auto *avcodec_session = dynamic_cast<avcodec_encode_session_t *>(session.get())) {')
        capture = video[begin:video.index('          frame_timestamp = img->frame_timestamp;', begin)]
        assert video.rfind('if (auto img = images->pop(', 0, begin) > video.index('void encode_run(')
        assert video.index('avcodec_session->deskport_quality.captured();') < video.index('deskport_saver_gate.admit(deskport_saver_us, requested_idr_frame, deskport_interactive,')
        assert video.count('avcodec_session->deskport_quality.captured();') == 1
        assert 'deskport_quality.changed(' not in video and 'deskport_quality.relax(' not in video
        assert video.index('av_packet->pts = *identity;') < video.index('if (av_packet->pts == frame_nr) deskport_current_produced = true;') < video.index('av_packet->pts -= session.deskport_pts_shift;')
        begin = video.index('    if (deskport_quality_vt) {')
        before = video[begin:video.index('    if (deskport_timed_vt) {', begin)]
        begin = video.index('      if (deskport_timed_vt) {', video.index('session.deskport_keys.take(av_packet->pts)'))
        output = video[begin:video.index('\n#endif', begin)]
        begin = video.index('      if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {')
        drain = video[begin:video.index('      } else if (ret < 0)', begin) + len('      }')]
        for name in ('CoreFoundation/CoreFoundation.h', 'VideoToolbox/VideoToolbox.h', 'libavcodec/avcodec.h'):
            stub = target / 'c-api' / name
            stub.parent.mkdir(parents=True, exist_ok=True)
            stub.write_text('// Declarations supplied by tests/picture-vt-double.h\n')
        source = HARNESS.replace('__SETTER__', setter).replace('__CAPTURE__', capture)
        source = source.replace('__BEFORE__', before).replace('__OUTPUT__', output)
        source = source.replace('__DRAIN__', drain)
        compile_run(target / 'picture.cpp', '#define __APPLE__ 1\n' + source)
        print(f'PASS: actual capture/MaxQP/logical output/drain/rate adapter blocks: {archive}')
