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
    // lenient for kSharpDropCooldownMs instead of alternating 30/51 drops, while
    // still running [18, 26] sharpen as soon as motion stops and resuming QP 30
    // after the cooldown expires.
    deskport::PictureQuality scroll;
    scroll.configured(true, 22);
    scroll.captured();
    assert(scroll.requestedRange(false, 1000) == (deskport::QualityRange{22, 30}));
    scroll.completed(false, 1000); // VT dropped fresh frame at t=1000 -> cooldown until 1400
    for (int t = 1032; t < 1200; t += 32) {
        scroll.captured();
        assert(scroll.requestedRange(false, t) == (deskport::QualityRange{22, 51}));
        assert(scroll.pendingRefine());
        scroll.completed(true, t);
    }
    // User stops scrolling at t=1200: stationary sharpen fires immediately without waiting for cooldown.
    assert(scroll.requestedRange(false, 1265) == (deskport::QualityRange{18, 26}));
    scroll.completed(true, 1265);
    assert(scroll.requestedRange(false, 1330) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 1330);
    // Still inside cooldown at t=1399 -> fresh motion stays lenient.
    scroll.captured();
    assert(scroll.requestedRange(false, 1399) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 1399);
    // Once cooldown expires at t=1400 -> fresh motion resumes QP 30.
    scroll.captured();
    assert(scroll.requestedRange(false, 1400) == (deskport::QualityRange{22, 30}));
    scroll.completed(true, 1400);
    // Sliding cooldown: sustained non-tiny scrolling (> 400 ms) slides the window
    // forward on noteEncoded so VideoToolbox does not drop every ~500 ms; once
    // scrolling stops, stationary refine still sharpens immediately.
    deskport::PictureQuality longScroll;
    longScroll.configured(true, 22);
    longScroll.captured();
    assert(longScroll.requestedRange(false, 3000) == (deskport::QualityRange{22, 30}));
    longScroll.completed(false, 3000); // cooldown until 3400
    for (int t = 3050; t <= 4200; t += 100) {
        longScroll.captured();
        assert(longScroll.requestedRange(false, t) == (deskport::QualityRange{22, 51}));
        longScroll.completed(true, t);
        longScroll.noteEncoded(18000, t); // active motion slides cooldown forward
    }
    assert(longScroll.requestedRange(false, 4260) == (deskport::QualityRange{18, 26}));
    longScroll.completed(true, 4260);
    // Tiny caret update does not extend cooldown or arm refine.
    longScroll.noteEncoded(200, 4300);
    longScroll.captured();
    assert(longScroll.requestedRange(false, 4600) == (deskport::QualityRange{22, 30}));
    longScroll.completed(true, 4600);
    // KEY frame or disable clears cooldown immediately.
    scroll.captured();
    assert(scroll.requestedRange(false, 2000) == (deskport::QualityRange{22, 30}));
    scroll.completed(false, 2000);
    assert(scroll.requestedRange(true, 2050) == (deskport::QualityRange{22, 51}));
    scroll.completed(true, 2050);
    scroll.captured();
    assert(scroll.requestedRange(false, 2100) == (deskport::QualityRange{22, 30}));
    scroll.completed(true, 2100);
    std::cout << "PASS: fresh first attempt, sharpen range, caret skip, drop retry recovery, motion cooldown, continuous capture, KEY and policy transitions\n";
}
