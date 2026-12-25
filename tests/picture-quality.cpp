// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/common/picturequality.h"
#include <cassert>
#include <iostream>
#include <limits>

int main() {
    assert(deskport::sharpPictureBudget(992, 2040, 1228));
    assert(!deskport::sharpPictureBudget(499, 2040, 1228));
    assert(deskport::sharpPictureBudget(351, 1280, 800));
    assert(!deskport::sharpPictureBudget(751, 2040, 1228));
    assert(deskport::sharpPictureBudget(752, 2040, 1228));
    assert(deskport::sharpPictureBudget(300, 1000, 1000));
    assert(!deskport::sharpPictureBudget(299, 1000, 1000));
    for (const int invalid : {0, -1, std::numeric_limits<int>::min()}) {
        assert(!deskport::sharpPictureBudget(invalid, 2040, 1228));
        assert(!deskport::sharpPictureBudget(992, invalid, 1228));
        assert(!deskport::sharpPictureBudget(992, 2040, invalid));
    }
    assert(!deskport::sharpPictureBudget(std::numeric_limits<int>::max(),
        std::numeric_limits<int>::max(), std::numeric_limits<int>::max()));
    assert(deskport::sharpPictureBudget(std::numeric_limits<int>::max(), 1, 1));
    assert(deskport::sharpBurstFrameBytes(0) == 24576);
    assert(deskport::sharpBurstFrameBytes(1359) == 24576);
    assert(deskport::sharpBurstFrameBytes(2000) == 36000);
    assert(deskport::sharpBurstFrameBytes(8000) == 144000);
    assert(deskport::sharpBurstFrameBytes(100000) == 512 * 1024);
    deskport::PictureQuality quality;
    quality.captured();
    assert(!quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51})); // ordinary mode
    quality.completed(false);
    quality.configured(true, 22);
    quality.captured();
    quality.captured(); // coalesced/pending capture is still one first attempt
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 30})); // progressive first frame avoids spike
    assert(quality.needsRange({22, 30}));
    quality.appliedRange({22, 30});
    assert(!quality.needsRange({22, 30}));
    assert(quality.pendingRefine());
    quality.completed(true);
    quality.noteEncoded(4096); // normal update keeps stationary sharpen pass
    assert(quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{16, 22})); // stage 1 stationary refinement sharpens
    assert(quality.needsRange({16, 22}));
    quality.appliedRange({16, 22});
    assert(!quality.needsRange({16, 22}));
    assert(!quality.pendingRefine());
    quality.completed(true); // stage 1 succeeded -> arm stage 2 fine polish
    assert(quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{14, 20})); // stage 2 fine polish
    assert(quality.needsRange({14, 20}));
    quality.appliedRange({14, 20});
    assert(!quality.needsRange({14, 20}));
    assert(!quality.pendingRefine());
    quality.completed(true);
    assert(!quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51})); // subsequent idle restores floor and full range
    quality.appliedRange({22, 51});
    quality.completed(true);
    assert(!quality.needsRange({22, 51}));

    // Tiny updates (e.g. blinking caret <= 512 B) skip the extra sharpen pass;
    // medium updates (e.g. typed character > 512 B) keep both sharpen passes.
    quality.captured();
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 30}));
    quality.completed(true);
    quality.noteEncoded(512);
    assert(!quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51}));
    quality.completed(true);
    quality.captured();
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 30}));
    quality.completed(true);
    quality.noteEncoded(700);
    assert(quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{16, 22}));
    quality.completed(true);
    assert(quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{14, 20}));
    quality.completed(false); // dropped stage 2 retries leniently without looping
    assert(!quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51}));
    assert(!quality.pendingRefine());
    quality.completed(true);

    // Dropped fresh attempt retries leniently and STILL sharpens once stationary.
    quality.captured();
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 30}));
    quality.completed(false);
    assert(!quality.pendingRefine());
    quality.configured(true, 22); // a rate update must not cancel the lenient retry
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51}));
    assert(quality.pendingRefine());
    quality.completed(true);
    assert(quality.requestedRange(false) == (deskport::QualityRange{16, 22}));
    quality.completed(false); // dropped stage 1 retries leniently without arming stage 2 or looping
    assert(!quality.pendingRefine());
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51}));
    assert(!quality.pendingRefine());
    quality.completed(true);
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51}));
    quality.completed(true);

    // Even continuously changing content cannot starve delivery with bounded QP,
    // and continuous motion stays at 30/51 without spiking to sharpen during motion.
    for (int attempt = 0; attempt < 20; ++attempt) {
        quality.captured();
        assert(quality.requestedMaximum(false) == (attempt % 2 ? 51 : 30));
        quality.completed(false);
    }
    quality.captured();
    assert(quality.requestedMaximum(true) == 51); // recovery wins over fresh/strict
    quality.completed(false);
    quality.captured();
    assert(quality.requestedMaximum(false) == 30);
    quality.completed(false);
    assert(quality.requestedMaximum(true) == 51); // KEY also consumes a retry
    quality.completed(true);
    assert(quality.requestedMaximum(false) == 51); // no stale fresh/refine mark after KEY
    quality.completed(false);

    quality.captured();
    assert(quality.requestedMaximum(false) == 30);
    quality.completed(false);
    quality.configured(false, 0); // congestion/saver off clears the sharp policy
    quality.captured();
    assert(quality.requestedRange(false) == (deskport::QualityRange{0, 51}));
    assert(!quality.needsRange({0, 51}));
    quality.completed(false);
    quality.configured(true, 22);
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51}));
    quality.completed(false);
    deskport::PictureQuality other;
    other.configured(true, 22);
    assert(other.requestedRange(false) == (deskport::QualityRange{22, 51}));

    // Motion-drop cooldown: a dropped strict fresh frame keeps continuous scrolling
    // AND stationary refine lenient for kSharpDropCooldownMs (1200 ms) so VideoToolbox
    // drains its VBV bucket cleanly without alternating [18, 26] <-> 51 drops on 1 Hz
    // clock ticks, then fires [18, 26] sharpen once after cooldown expires.
    deskport::PictureQuality scroll;
    scroll.configured(true, 22);
    scroll.captured();
    assert(scroll.requestedRange(false, 1000) == (deskport::QualityRange{22, 30}));
    scroll.completed(false, 1000); // VT dropped fresh frame at t=1000 -> cooldown until 2200
    for (int t = 1032; t < 1200; t += 32) {
        scroll.captured();
        assert(scroll.requestedRange(false, t) == (deskport::QualityRange{22, 51}));
        assert(scroll.pendingRefine());
        scroll.completed(true, t);
    }
    // User stops scrolling at t=1200 while cooldown is still active until t=2200:
    // stationary refine stays deferred (lenient QP 51) instead of immediately bursting [18, 26].
    assert(scroll.requestedRange(false, 1265) == (deskport::QualityRange{22, 51}));
    assert(scroll.pendingRefine());
    scroll.completed(true, 1265);
    scroll.noteEncoded(200, 1265); // tiny duplicate during cooldown must not erase pending refine
    assert(scroll.pendingRefine());
    // Even a 1 Hz menu-bar clock tick during cooldown must not loop [18, 26] <-> 51.
    scroll.captured();
    assert(scroll.requestedRange(false, 2000) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 2000);
    scroll.noteEncoded(200, 2000);
    assert(scroll.pendingRefine());
    assert(scroll.requestedRange(false, 2199) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 2199);
    // Once cooldown expires at t=2200, stationary refine fires [16, 22] then [14, 20] cleanly.
    assert(scroll.requestedRange(false, 2200) == (deskport::QualityRange{16, 22}));
    assert(!scroll.pendingRefine());
    scroll.completed(true, 2200);
    assert(scroll.pendingRefine());
    assert(scroll.requestedRange(false, 2325) == (deskport::QualityRange{14, 20}));
    assert(!scroll.pendingRefine());
    scroll.completed(true, 2325);
    assert(scroll.requestedRange(false, 2375) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 2375);
    // After cooldown expires, fresh motion resumes QP 30.
    scroll.captured();
    assert(scroll.requestedRange(false, 2400) == (deskport::QualityRange{22, 30}));
    scroll.completed(true, 2400);

    // Sliding cooldown: sustained non-tiny scrolling (> 1200 ms) slides the window
    // forward on noteEncoded so VideoToolbox does not drop periodically; once
    // scrolling stops and VBV drains (t >= 5000 + 1200 = 6200), stationary refine sharpens.
    deskport::PictureQuality longScroll;
    longScroll.configured(true, 22);
    longScroll.captured();
    assert(longScroll.requestedRange(false, 3000) == (deskport::QualityRange{22, 30}));
    longScroll.completed(false, 3000); // cooldown until 4200
    for (int t = 3125; t <= 5000; t += 125) {
        longScroll.captured();
        assert(longScroll.requestedRange(false, t) == (deskport::QualityRange{22, 51}));
        longScroll.completed(true, t);
        longScroll.noteEncoded(18000, t); // active motion slides cooldown forward -> 6200
    }
    assert(longScroll.requestedRange(false, 5125) == (deskport::QualityRange{22, 51}));
    longScroll.completed(true, 5125);
    assert(longScroll.requestedRange(false, 6200) == (deskport::QualityRange{16, 22}));
    longScroll.completed(true, 6200);
    assert(longScroll.requestedRange(false, 6250) == (deskport::QualityRange{14, 20}));
    longScroll.completed(true, 6250);
    // Tiny caret update outside cooldown does not extend cooldown or arm refine.
    longScroll.captured();
    assert(longScroll.requestedRange(false, 6300) == (deskport::QualityRange{22, 30}));
    longScroll.completed(true, 6300);
    longScroll.noteEncoded(200, 6300);
    assert(!longScroll.pendingRefine());

    // Lenient VBV-drain drops (QP 51) also slide cooldown forward so strict QP 30
    // and [16, 22] never re-engage while VideoToolbox is still draining a burst frame.
    deskport::PictureQuality vbvDrain;
    vbvDrain.configured(true, 22);
    vbvDrain.captured();
    assert(vbvDrain.requestedRange(false, 10000) == (deskport::QualityRange{22, 30}));
    vbvDrain.completed(true, 10000);
    vbvDrain.noteEncoded(70000, 10000); // 70 KB burst proactively arms cooldown until 11200
    // Very next frame stays lenient at QP 51 instead of immediately dropping at QP 30.
    for (int t = 10125; t <= 10875; t += 125) {
        vbvDrain.captured();
        assert(vbvDrain.requestedRange(false, t) == (deskport::QualityRange{22, 51}));
        vbvDrain.completed(false, t); // VT drops during VBV drain -> slides cooldown to t+1200 (12075)
    }
    // Even > 1200 ms after the original burst, VBV drop at 10875 keeps 11500 lenient.
    vbvDrain.captured();
    assert(vbvDrain.requestedRange(false, 11500) == (deskport::QualityRange{22, 51}));
    vbvDrain.completed(true, 11500);
    assert(vbvDrain.requestedRange(false, 11625) == (deskport::QualityRange{22, 51}));
    vbvDrain.completed(true, 11625);
    // Once VBV drain cooldown expires at 12075, stationary refine sharpens cleanly.
    assert(vbvDrain.requestedRange(false, 12075) == (deskport::QualityRange{16, 22}));
    vbvDrain.completed(true, 12075);
    assert(vbvDrain.requestedRange(false, 12325) == (deskport::QualityRange{14, 20}));
    vbvDrain.completed(true, 12325);
    // After cooldown finally expires with no drops/motion, QP 30 resumes.
    vbvDrain.captured();
    assert(vbvDrain.requestedRange(false, 13000) == (deskport::QualityRange{22, 30}));
    vbvDrain.completed(true, 13000);

    // High-bitrate 5K HiDPI (8000 kbps -> 144 KB burst threshold): a routine
    // 70 KB edit sharpens immediately without cooldown; a 160 KB burst arms cooldown.
    deskport::PictureQuality hidpi;
    hidpi.configured(true, 22, 8000);
    hidpi.captured();
    assert(hidpi.requestedRange(false, 20000) == (deskport::QualityRange{22, 30}));
    hidpi.completed(true, 20000);
    hidpi.noteEncoded(70000, 20000); // < 144 KB -> no cooldown
    assert(hidpi.requestedRange(false, 20065) == (deskport::QualityRange{16, 22}));
    hidpi.completed(true, 20065);
    assert(hidpi.requestedRange(false, 20315) == (deskport::QualityRange{14, 20}));
    hidpi.completed(true, 20315);
    hidpi.captured();
    assert(hidpi.requestedRange(false, 21000) == (deskport::QualityRange{22, 30}));
    hidpi.completed(true, 21000);
    hidpi.noteEncoded(160000, 21000); // >= 144 KB -> cooldown until 22200
    assert(hidpi.requestedRange(false, 21500) == (deskport::QualityRange{22, 51}));
    assert(hidpi.pendingRefine());
    hidpi.completed(true, 21500);
    assert(hidpi.requestedRange(false, 22200) == (deskport::QualityRange{16, 22}));
    hidpi.completed(true, 22200);
    assert(hidpi.requestedRange(false, 22450) == (deskport::QualityRange{14, 20}));
    hidpi.completed(true, 22450);

    // KEY frame or disable clears cooldown immediately.
    // Initial IDR (recoveryKey=false) keeps baseMinimum; mid-stream recovery IDR
    // (recoveryKey=true) raises the floor to kSharpRecoveryIdrMinQp (28) unless
    // congestion already enforces a stricter floor (32).
    scroll.captured();
    assert(scroll.requestedRange(false, 2500) == (deskport::QualityRange{22, 30}));
    scroll.completed(false, 2500);
    assert(scroll.requestedRange(true, 2550, false) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 2550);
    assert(scroll.requestedRange(true, 2575, true) == (deskport::QualityRange{28, 51}));
    scroll.completed(true, 2575);
    scroll.captured();
    assert(scroll.requestedRange(false, 2600) == (deskport::QualityRange{22, 30}));
    scroll.completed(true, 2600);
    // Congested saver keeps its stricter min_qp=32 on recovery IDR; inactive low-budget
    // saver still bounds mid-stream recovery IDRs at min_qp=28.
    scroll.configured(false, 32);
    assert(scroll.requestedRange(true, 2700, true) == (deskport::QualityRange{32, 51}));
    scroll.configured(false, 22);
    assert(scroll.requestedRange(true, 2800, true) == (deskport::QualityRange{28, 51}));
    assert(scroll.requestedRange(true, 2850, false) == (deskport::QualityRange{22, 51}));

    // Continuous interactive motion (touch swipe / drag / scroll):
    // - Single tap stays crisp at [22, 30].
    // - Fast typing (smallDamage=true) stays crisp at [22, 30].
    // - Sustained non-small interactive captures (<= 150 ms apart) relax to
    //   [34, 51] without arming the 1.2 s VBV cooldown, and even a tiny trailing
    //   inertia frame (<= 512 B) preserves needsMotionRefine() so stationary
    //   sharpening fires immediately at t+65 ms -> [16, 22] -> [14, 20].
    deskport::PictureQuality swipe;
    swipe.configured(true, 22, 1360);
    swipe.captured();
    swipe.noteMotion(1000, true, false); // single tap / first frame
    assert(swipe.requestedRange(false, 1000) == (deskport::QualityRange{22, 30}));
    swipe.completed(true, 1000);
    swipe.noteEncoded(5000, 1000);
    assert(!swipe.needsMotionRefine());
    // Fast typing with small local damage keeps [22, 30].
    for (int t = 1080; t <= 1240; t += 80) {
        swipe.captured();
        swipe.noteMotion(t, true, true);
        assert(swipe.requestedRange(false, t) == (deskport::QualityRange{22, 30}));
        swipe.completed(true, t);
        swipe.noteEncoded(1800, t);
    }
    // Real continuous touch swipe at 32 fps -> frame 1 [22, 30], frames 2+ [34, 51].
    swipe.captured();
    swipe.noteMotion(2000, true, false);
    assert(swipe.requestedRange(false, 2000) == (deskport::QualityRange{22, 30}));
    swipe.completed(true, 2000);
    swipe.noteEncoded(12000, 2000);
    for (int t = 2032; t <= 2160; t += 32) {
        swipe.captured();
        swipe.noteMotion(t, true, false);
        assert(swipe.requestedRange(false, t) == (deskport::QualityRange{34, 51}));
        swipe.completed(true, t);
        swipe.noteEncoded(9000, t);
        assert(swipe.needsMotionRefine());
    }
    // Tiny final inertia tail frame (<= 512 B) must NOT discard pending sharpen.
    swipe.captured();
    swipe.noteMotion(2192, true, false);
    assert(swipe.requestedRange(false, 2192) == (deskport::QualityRange{34, 51}));
    swipe.completed(true, 2192);
    swipe.noteEncoded(300, 2192);
    assert(swipe.pendingRefine() && swipe.needsMotionRefine());
    // 65 ms after finger/inertia stops: immediate [16, 22] -> [14, 20] (no 1.2 s cooldown!).
    assert(swipe.requestedRange(false, 2257) == (deskport::QualityRange{16, 22}));
    swipe.completed(true, 2257);
    assert(!swipe.needsMotionRefine() && swipe.pendingRefine());
    assert(swipe.requestedRange(false, 2507) == (deskport::QualityRange{14, 20}));
    swipe.completed(true, 2507);
    assert(!swipe.pendingRefine());
    // Later single tap (> 150 ms gap) resumes crisp [22, 30].
    swipe.captured();
    swipe.noteMotion(3000, true, false);
    assert(swipe.requestedRange(false, 3000) == (deskport::QualityRange{22, 30}));
    swipe.completed(true, 3000);
    // Congested saver (active=false, baseMinimum=32) also relaxes to [34, 51] during swipe.
    deskport::PictureQuality congestedSwipe;
    congestedSwipe.configured(false, 32, 800);
    congestedSwipe.noteMotion(4000, true, false);
    assert(congestedSwipe.requestedRange(false, 4000) == (deskport::QualityRange{32, 51}));
    congestedSwipe.noteMotion(4032, true, false);
    assert(congestedSwipe.requestedRange(false, 4032) == (deskport::QualityRange{34, 51}));
    assert(congestedSwipe.requestedRange(false, 4300) == (deskport::QualityRange{32, 51}));

    // HiDPI stationary duplicates (~750 B > 512 B) during VBV cooldown must NOT
    // slide freshCooldownUntilMs forward, and a 65 ms fast-refine tick inside an
    // active drag's 150 ms motion gap keeps [34, 51] instead of thrashing 34 -> 22 -> 34.
    deskport::PictureQuality hidpiCooldown;
    hidpiCooldown.configured(true, 22, 2060); // burstThreshold = 37080 B
    hidpiCooldown.captured();
    hidpiCooldown.noteMotion(10000, true, false);
    assert(hidpiCooldown.requestedRange(false, 10000) == (deskport::QualityRange{22, 30}));
    hidpiCooldown.completed(true, 10000);
    hidpiCooldown.captured();
    hidpiCooldown.noteMotion(10032, true, false);
    assert(hidpiCooldown.requestedRange(false, 10032) == (deskport::QualityRange{34, 51}));
    hidpiCooldown.completed(true, 10032);
    hidpiCooldown.noteEncoded(55000, 10032); // burst >= 37080 arms cooldown until 11232
    // 65 ms fast-refine tick during active drag gap (<= 150 ms) keeps [34, 51].
    assert(hidpiCooldown.requestedRange(false, 10097) == (deskport::QualityRange{34, 51}));
    hidpiCooldown.completed(true, 10097);
    hidpiCooldown.noteEncoded(800, 10097); // stationary 800 B duplicate must NOT extend cooldown
    // Repeated 4 fps 800 B stationary duplicates (and <= 4 KB small ticks) expire cooldown on time at 11232.
    for (int t = 10300; t <= 11050; t += 250) {
        assert(hidpiCooldown.requestedRange(false, t) == (deskport::QualityRange{22, 51}));
        hidpiCooldown.completed(true, t);
        hidpiCooldown.noteEncoded(850, t);
    }
    hidpiCooldown.captured();
    hidpiCooldown.noteMotion(11100, false, true);
    assert(hidpiCooldown.requestedRange(false, 11100) == (deskport::QualityRange{22, 51}));
    hidpiCooldown.completed(true, 11100);
    hidpiCooldown.noteEncoded(1200, 11100); // <= 4 KB small update during cooldown does not extend it
    // Cooldown expires cleanly at 11232 -> sharpens immediately to [16, 22] -> [14, 20].
    assert(hidpiCooldown.requestedRange(false, 11232) == (deskport::QualityRange{16, 22}));
    hidpiCooldown.completed(true, 11232);
    assert(hidpiCooldown.requestedRange(false, 11482) == (deskport::QualityRange{14, 20}));
    hidpiCooldown.completed(true, 11482);
    std::cout << "PASS: fresh first attempt, sharpen range, caret skip, drop retry recovery, motion/VBV cooldown, burst arming, continuous capture, KEY, recovery IDR QP floor, interactive motion relaxation and policy transitions\n";
}
