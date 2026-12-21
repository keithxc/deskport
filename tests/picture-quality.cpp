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
    assert(quality.requestedRange(false) == (deskport::QualityRange{18, 26})); // first stationary refinement sharpens
    assert(quality.needsRange({18, 26}));
    quality.appliedRange({18, 26});
    assert(!quality.needsRange({18, 26}));
    assert(!quality.pendingRefine());
    quality.completed(true);
    assert(quality.requestedRange(false) == (deskport::QualityRange{22, 51})); // subsequent refinement restores floor and full range
    quality.appliedRange({22, 51});
    quality.completed(true);
    assert(!quality.needsRange({22, 51}));

    // Tiny updates (e.g. blinking caret <= 512 B) skip the extra sharpen pass;
    // medium updates (e.g. typed character > 512 B) keep one sharpen pass.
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
    assert(quality.requestedRange(false) == (deskport::QualityRange{18, 26}));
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
    assert(quality.requestedRange(false) == (deskport::QualityRange{18, 26}));
    quality.completed(false); // dropped refinement retries leniently without looping sharpen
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
    // Once cooldown expires at t=2200, stationary refine fires [18, 26] ONCE cleanly.
    assert(scroll.requestedRange(false, 2200) == (deskport::QualityRange{18, 26}));
    assert(!scroll.pendingRefine());
    scroll.completed(true, 2200);
    assert(scroll.requestedRange(false, 2325) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 2325);
    // After cooldown expires, fresh motion resumes QP 30.
    scroll.captured();
    assert(scroll.requestedRange(false, 2400) == (deskport::QualityRange{22, 30}));
    scroll.completed(true, 2400);

    // Sliding cooldown: sustained non-tiny scrolling (> 1200 ms) slides the window
    // forward on noteEncoded so VideoToolbox does not drop periodically; once
    // scrolling stops and VBV drains (t >= 5000 + 1200 = 6200), stationary refine sharpens once.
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
    assert(longScroll.requestedRange(false, 6200) == (deskport::QualityRange{18, 26}));
    longScroll.completed(true, 6200);
    // Tiny caret update outside cooldown does not extend cooldown or arm refine.
    longScroll.captured();
    assert(longScroll.requestedRange(false, 6300) == (deskport::QualityRange{22, 30}));
    longScroll.completed(true, 6300);
    longScroll.noteEncoded(200, 6300);
    assert(!longScroll.pendingRefine());

    // Lenient VBV-drain drops (QP 51) also slide cooldown forward so strict QP 30
    // and [18, 26] never re-engage while VideoToolbox is still draining a burst frame.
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
    // Once VBV drain cooldown expires at 12075, stationary refine sharpens cleanly once.
    assert(vbvDrain.requestedRange(false, 12075) == (deskport::QualityRange{18, 26}));
    vbvDrain.completed(true, 12075);
    // After cooldown finally expires with no drops/motion, QP 30 resumes.
    vbvDrain.captured();
    assert(vbvDrain.requestedRange(false, 13000) == (deskport::QualityRange{22, 30}));
    vbvDrain.completed(true, 13000);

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
    std::cout << "PASS: fresh first attempt, sharpen range, caret skip, drop retry recovery, motion/VBV cooldown, burst arming, continuous capture, KEY, recovery IDR QP floor and policy transitions\n";
}
