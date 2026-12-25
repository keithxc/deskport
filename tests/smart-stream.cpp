#include "host/common/smartstream.h"
#include "host/common/encoderpolicy.h"
#include "host/common/inputactivity.h"
#include "host/common/framecadence.h"
#include "host/common/ratecontrol.h"
#include "host/macos/scroll-pacer.h"
#include "app/backend/streambudget.h"
#include "app/backend/trafficaccount.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <utility>
#include <vector>
int main() {
    deskport::KeyframeRequests keys;
    keys.submitted(10, true);
    keys.submitted(11, false);
    assert(!keys.take(7)); // Delayed packet must not consume the new request.
    assert(keys.take(10));
    assert(!keys.take(10));
    assert(!keys.take(11));
    keys.submitted(20, true);
    keys.submitted(21, true);
    assert(keys.take(21)); // Match even when a backend reorders outputs.
    assert(keys.take(20));

    using namespace DeskPortStream;
    for (bool smart : {false, true}) for (bool qualified : {false, true})
        for (int mode : {0, 1, 2, 4}) for (int attempt : {0, 1}) {
            const auto rate = deskport::rateControl(smart, qualified, mode, attempt);
            const bool expected = smart && qualified && mode == 2 && attempt == 0;
            assert(rate.boundedVbr == expected && rate.retryOriginalOnFailure == expected);
        }
    deskport::EncodedWindow encoded, otherSession;
    assert(!encoded.add(1000, 1000, true));
    assert(!encoded.add(5999, 2000, false));
    assert(encoded.add(6000, 7000, false));
    assert(encoded.bytes == 10000 && encoded.packets == 3 && encoded.keys == 1);
    assert(encoded.maxPacketBytes == 7000 && encoded.mbps(6000) == 0.016);
    assert(otherSession.bytes == 0);
    encoded.reset(6000);
    assert(encoded.bytes == 0 && encoded.keys == 0 && encoded.maxPacketBytes == 0);
    assert(!encoded.add(6000, 100, false) && encoded.mbps(6000) == 0.0);

    // Automatic: resolution-aware budget; the saved manual bitrate is ignored.
    assert(automaticBitrate(2560,1440,60,false)==15000);
    assert(automaticBitrate(1280,720,30,false)==5000);
    assert(automaticBitrate(2560,1440,60,true)==30000);
    assert(automaticBitrate(5104,2720,60,false)==56489); // 5K workspace
    assert(automaticBitrate(7680,4320,60,false)==80000);
    assert(sessionBitrate(true,false,25000,5104,2720,60,false)==56489);
    // Manual keeps the saved value.
    assert(sessionBitrate(false,false,25000,5104,2720,60,false)==25000);
    // Data saver: the automatic per-frame budget at 8 fps, 0.5-8 Mbps (preserving
    // full per-frame clarity up to 5K HiDPI), and an already lower manual choice is preserved.
    assert(dataSaverBitrate(2040,1228)==1359 && dataSaverBitrate(1280,800)==555);
    assert(dataSaverBitrate(2560,1440)==2000 && dataSaverBitrate(640,360)==500 && dataSaverBitrate(5104,2720)==7531);
    assert(dataSaverBitrate(5120,2880)==8000 && dataSaverBitrate(7680,4320)==8000);
    assert(sessionBitrate(true,true,25000,5104,2720,60,false)==7531);
    assert(sessionBitrate(true,true,25000,5120,2880,60,false)==8000);
    assert(sessionBitrate(true,true,25000,2560,1440,60,false)==2000);
    assert(sessionBitrate(true,true,25000,1920,1080,60,false)==1125);
    assert(sessionBitrate(false,true,60000,2040,1228,60,false)==1359);
    assert(sessionBitrate(false,true,500,2040,1228,60,false)==500);
    for (bool saver : {false, true}) for (bool audio : {false, true}) for (bool smart : {false, true}) {
        const auto media = sessionMediaSettings(saver, audio, smart);
        assert(media.remoteAudio == audio);
        assert(media.smartStreaming == (smart || saver));
        // Computing a session override never mutates the original preferences.
        const auto restored = sessionMediaSettings(false, audio, smart);
        assert(restored.remoteAudio == audio && restored.smartStreaming == smart);
        const auto savingMedia = sessionMediaSettings(true, audio, smart);
        // Data saver preserves remoteAudio (host silence-gated); switching
        // live only requires reconnect when smart cadence changes or live rate is unavailable.
        assert(dataSaverNeedsReconnect(restored, savingMedia, true) == !smart);
        assert(dataSaverNeedsReconnect(savingMedia, restored, true) == !smart);
        assert(dataSaverNeedsReconnect(restored, savingMedia, false));
        assert(dataSaverNeedsReconnect(savingMedia, restored, false));
    }
    // Hosts without per-session settings keep saved audio/cadence and only cap bitrate.
    for (bool audio : {false, true}) for (bool smart : {false, true}) {
        const auto legacy = sessionMediaSettings(true, audio, smart, false);
        assert(legacy.remoteAudio == audio && legacy.smartStreaming == smart);
        assert(legacy == sessionMediaSettings(false, audio, smart, false));
    }
    // Global three-mode settings (Standard / Game / Data saver).
    for (bool audio : {false, true}) for (bool smart : {false, true}) for (bool pacing : {false, true}) {
        const auto stdMedia = sessionMediaSettingsForMode(DP_STREAM_MODE_STANDARD, audio, smart, pacing);
        assert(stdMedia.remoteAudio == audio && stdMedia.smartStreaming == smart && !stdMedia.gameMode && stdMedia.framePacing == (smart || pacing));
        const auto gameMedia = sessionMediaSettingsForMode(DP_STREAM_MODE_GAME, audio, smart, pacing);
        assert(gameMedia.remoteAudio == audio && !gameMedia.smartStreaming && gameMedia.gameMode && !gameMedia.framePacing);
        const auto saverMedia = sessionMediaSettingsForMode(DP_STREAM_MODE_DATA_SAVER, audio, smart, pacing);
        assert(saverMedia.remoteAudio == audio && saverMedia.smartStreaming && !saverMedia.gameMode && saverMedia.framePacing);
        assert(modeNeedsReconnect(stdMedia, saverMedia, true) == !smart);
        assert(modeNeedsReconnect(saverMedia, stdMedia, true) == !smart);
        assert(modeNeedsReconnect(stdMedia, gameMedia, true));
        assert(modeNeedsReconnect(gameMedia, stdMedia, true));
        assert(modeNeedsReconnect(gameMedia, saverMedia, true));
    }

    // Remote classification: on-link/private paths keep LAN behavior.
    auto v4 = [](unsigned a, unsigned b, unsigned c, unsigned d) {
        const unsigned char bytes[4] = {(unsigned char)a, (unsigned char)b, (unsigned char)c, (unsigned char)d};
        return deskport::remotePeer(bytes, 4);
    };
    assert(!v4(192,168,0,9) && !v4(10,1,2,3) && !v4(172,16,0,1) && !v4(172,31,255,1));
    assert(!v4(127,0,0,1) && !v4(169,254,1,1));
    assert(v4(172,32,0,1) && v4(100,64,0,9) && v4(202,104,119,10));
    auto v6 = [](std::initializer_list<unsigned> prefix, unsigned last) {
        unsigned char bytes[16]{}; int i = 0;
        for (auto b : prefix) bytes[i++] = (unsigned char)b;
        bytes[15] = (unsigned char)last;
        return deskport::remotePeer(bytes, 16);
    };
    assert(!v6({}, 1) && !v6({0xfe,0x80}, 5) && !v6({0xfd,0x12}, 5));
    assert(v6({0xfd,0x7a,0x11,0x5c,0xa1,0xe0}, 0x0e) && v6({0x24,0x08}, 1));
    assert(!v6({0,0,0,0,0,0,0,0,0,0,0xff,0xff,192,168,0}, 1));
    assert(v6({0,0,0,0,0,0,0,0,0,0,0xff,0xff,100,64,0}, 9));
    assert(!deskport::remotePeer(nullptr, 4) && !deskport::remotePeer((const unsigned char*)"abc", 3));

    // Remote rate: queueing delay or unrecoverable loss lowers the target,
    // quiet periods restore it gradually, bounds always hold.
    deskport::BitrateController rate(8000, 0);
    assert(rate.floorKbps() == 1000 && rate.targetKbps(0) == 8000 && !rate.constrained());
    for (int t = 0; t <= 4000; t += 500) rate.rtt(t, 330);
    assert(rate.baselineMs() == 330 && rate.targetKbps(4000) == 8000);
    rate.rtt(4500, 420); // One delayed sample is jitter, not congestion.
    rate.rtt(5000, 330);
    assert(rate.targetKbps(5000) == 8000);
    rate.rtt(5500, 420); rate.rtt(6000, 430);
    assert(rate.targetKbps(6000) == 5600);
    rate.rtt(6500, 440); rate.rtt(7000, 450);
    assert(rate.targetKbps(7000) == 5600); // Let the queue drain first.
    rate.rtt(8000, 450); // Still queued two seconds after the first decrease.
    assert(rate.targetKbps(8000) == 3920 && rate.constrained());
    for (int t = 8500; t < 13000; t += 500) rate.rtt(t, 330);
    assert(rate.targetKbps(12999) == 3920);
    assert(rate.targetKbps(13000) == 4320 && !rate.constrained());
    assert(rate.targetKbps(15999) == 4320); // One step per three seconds.
    for (int t = 16500; t < 80000; t += 3000) rate.targetKbps(t);
    assert(rate.targetKbps(80000) == 8000);
    for (int t = 90000; t < 200000; t += 2000) rate.loss(t);
    assert(rate.targetKbps(200000) == 1000); // Floor holds.
    deskport::BitrateController slow(2000, 0);
    assert(slow.floorKbps() == 1000);
    deskport::BitrateController tiny(600, 0);
    assert(tiny.floorKbps() == 600 && tiny.targetKbps(0) == 600);
    // A stale minimum expires, so a lasting route change becomes the baseline.
    deskport::BitrateController route(8000, 0);
    route.rtt(0, 20);
    for (int t = 40000; t < 41000; t += 500) route.rtt(t, 330);
    assert(route.baselineMs() == 330);
    deskport::BitrateController resumed(8000, 50000);
    resumed.resume(500); assert(resumed.targetKbps(50000) == 1000);
    resumed.resume(3000); assert(resumed.targetKbps(52999) == 3000 && resumed.targetKbps(53000) == 3400);
    resumed.resume(20000); assert(resumed.targetKbps(53000) == 8000);
    // Live 5G trace: one external delay spike that drains while the stream
    // sends ~1.2 Mbps. One cut, holds while RTT falls, later cuts are gentle.
    deskport::BitrateController cellular(20000, 0);
    for (int t = 0; t <= 4000; t += 500) cellular.rtt(t, 41);
    cellular.sent(1200);
    cellular.rtt(10000, 250); cellular.rtt(10500, 279);
    assert(cellular.targetKbps(10500) == 17000); // underused: 15%, not 30%
    cellular.rtt(12500, 205); cellular.rtt(13000, 200);
    assert(cellular.targetKbps(13000) == 17000); // draining: hold
    cellular.rtt(14500, 135); cellular.rtt(15000, 130);
    assert(cellular.targetKbps(15000) == 17000);
    cellular.rtt(16500, 98); cellular.rtt(17000, 96);
    assert(cellular.targetKbps(17000) == 14450); // 6.5 s later and still high
    deskport::BitrateController saturated(20000, 0);
    for (int t = 0; t <= 4000; t += 500) saturated.rtt(t, 41);
    saturated.sent(19000);
    saturated.rtt(10000, 250); saturated.rtt(10500, 279);
    assert(saturated.targetKbps(10500) == 14000); // our own queue: 30%
    saturated.rtt(12500, 300); saturated.rtt(13000, 310);
    assert(saturated.targetKbps(13000) == 9800); // still growing: cut again
    // Low-RTT home LAN/overlay Wi-Fi scan jitter while underused must not slash
    // a high bitrate target on two brief 35-45 ms spikes; sustained queueing or
    // loss still cuts promptly.
    deskport::BitrateController homeLan(47500, 0);
    for (int t = 0; t <= 4000; t += 500) homeLan.rtt(t, 2);
    homeLan.sent(3000);
    homeLan.rtt(5000, 36); homeLan.rtt(5500, 44); // Wi-Fi scan blip (<= base + 45)
    assert(homeLan.targetKbps(5500) == 47500);
    homeLan.rtt(6000, 60); homeLan.rtt(6500, 62); // Only two samples while underused
    assert(homeLan.targetKbps(6500) == 47500);
    homeLan.rtt(7000, 64); // Three consecutive samples > base + 45: gentle cut
    assert(homeLan.targetKbps(7000) == 47500 * 85 / 100);
    deskport::BitrateController homeLanBusy(47500, 0);
    for (int t = 0; t <= 4000; t += 500) homeLanBusy.rtt(t, 2);
    homeLanBusy.sent(35000);
    homeLanBusy.rtt(5000, 40); homeLanBusy.rtt(5500, 40); // Saturated: immediate 2-sample cut
    assert(homeLanBusy.targetKbps(5500) == 47500 * 7 / 10);
    // Live viewer ceiling: scales the encoder target from the requested bitrate,
    // never above the negotiated rate; lifting it restores the full range.
    assert(deskport::ceilingPermille(12000, 56000) == 214);
    assert(deskport::ceilingPermille(56000, 56000) == 0 && deskport::ceilingPermille(90000, 56000) == 0);
    assert(deskport::ceilingPermille(0, 56000) == 0 && deskport::ceilingPermille(5000, 0) == 0);
    assert(deskport::applyPermille(44179, 214) == 9454 && deskport::applyPermille(44179, 0) == 44179);
    // At equal kbps, saver/congestion transitions still update the encoder.
    // Leaving saver during congestion keeps QP 32; clearing congestion restores
    // the unconstrained normal policy. Repeated state does not reapply settings.
    deskport::EncoderRateState qpState;
    std::vector<int> appliedQp;
    std::vector<int> appliedMaxQp;
    const std::vector<std::pair<bool, bool>> qpTransitions {
        {false, false}, {true, false}, {true, true}, {false, true},
        {false, false}, {false, false}, {true, false}, {false, false}
    };
    for (const auto& state : qpTransitions) {
        if (!qpState.matches(992, state.second, state.first)) {
            appliedQp.push_back(deskport::encoderMinQp(state.first, state.second));
            appliedMaxQp.push_back(deskport::encoderMaxQp(state.first, state.second));
            qpState.applied(992, state.second, state.first);
        }
        assert(qpState.matches(992, state.second, state.first));
    }
    assert((appliedQp == std::vector<int> {0, 22, 32, 32, 0, 22, 0}));
    assert((appliedMaxQp == std::vector<int> {51, 51, 51, 51, 51, 51, 51}));
    deskport::BitrateController capped(40000, 0);
    capped.setCeiling(9000);
    assert(capped.ceilingKbps() == 9000 && capped.targetKbps(0) == 9000 && capped.floorKbps() == 2250);
    capped.setCeiling(4000); // capped saver retains backoff headroom and constrained()
    assert(capped.floorKbps() == 1000 && capped.targetKbps(0) == 4000 && !capped.constrained());
    for (int t = 10000; t <= 22000; t += 2000) capped.loss(t);
    assert(capped.targetKbps(22000) < 2000 && capped.constrained());
    capped.setCeiling(400); // below the 500 kbps saver floor: floor follows ceiling
    assert(capped.floorKbps() == 400 && capped.targetKbps(22000) == 400);
    capped.setCeiling(90000); // never above the negotiated rate
    assert(capped.ceilingKbps() == 40000 && capped.floorKbps() == 5000 && capped.targetKbps(22000) == 5000);
    for (int t = 30000; t < 150000; t += 3000) capped.targetKbps(t);
    assert(capped.targetKbps(150000) == 40000);
    deskport::KeyframeGate gate;
    assert(gate.allow(1000, 50));                 // first request
    assert(!gate.allow(1100, 50) && !gate.allow(1249, 50)); // 250 ms minimum
    assert(gate.allow(1250, 50));
    assert(!gate.allow(1700, 300) && gate.allow(1850, 300)); // 2 x RTT
    assert(!gate.allow(2800, 900) && gate.allow(2850, 900)); // capped at 1 s
    assert(gate.coalesced == 4);
    // Low-RTT home LAN uses a 100 ms coalescing floor for quicker recovery.
    deskport::KeyframeGate lanGate;
    assert(lanGate.allow(1000, 3));
    assert(!lanGate.allow(1099, 3) && lanGate.allow(1100, 3));
    deskport::RateMemory memory;
    assert(memory.resumeFor(8000, 0) == 0);
    memory.store(8000, 3000, 1000);
    assert(memory.resumeFor(8000, 301000) == 3000);
    assert(memory.resumeFor(8000, 301001) == 0 && memory.resumeFor(15000, 2000) == 0);
    assert(deskport::remotePacketsPerMs(3000, 1040) == 2);          // 20 Mbps floor
    assert(deskport::remotePacketsPerMs(3000, 1040, true) == 1);    // 8 Mbps throttled saver floor (9 Mbps at 3x)
    assert(deskport::remotePacketsPerMs(1359, 1040, true, false) == 4); // 32 Mbps clean low-RTT saver floor
    assert(deskport::remotePacketsPerMs(15000, 1040) == 7);         // 4x target
    assert(deskport::remotePacketsPerMs(15000, 1040, true) == 5);   // 3x throttled saver target
    assert(deskport::remotePacketsPerMs(15000, 1040, true, false) == 7); // 4x clean saver target
    assert(deskport::remotePacketsPerMs(47500, 912) == 11);         // capped at 80 Mbps (not 190 Mbps burst)
    assert(deskport::remotePacketsPerMs(80000, 912) == 11);         // 80 Mbps ceiling holds
    assert(deskport::remotePacketsPerMs(47500, 912, false, false, true) == 33); // 240 Mbps clean low-RTT LAN ceiling
    assert(deskport::remotePacketsPerMs(80000, 912, false, false, true) == 33); // 240 Mbps LAN ceiling holds
    assert(deskport::remotePacketsPerMs(3000, 1040, false, false, true) == 5);  // 40 Mbps clean LAN floor
    assert(deskport::remotePacketsPerMs(47500, 912, false, true, true) == 11);  // congested falls back to 80 Mbps
    assert(deskport::remotePacketsPerMs(47500, 912, true, false, true) == 11);  // saver keeps 80 Mbps ceiling
    assert(deskport::remotePacketsPerMs(1, 1 << 20) == 1);
    // Adaptive FEC across game, standard, and data saver: clean link keeps baseline;
    // recent unrecoverable loss (< kLossBoostMs) temporarily boosts parity percentage
    // and minimum shards so Wi-Fi/hotspot jitter does not cascade into IDR storms.
    assert(deskport::adaptiveFecPercentage(true, false, 20, 10000, -60000) == 20);
    assert(deskport::adaptiveFecPercentage(true, false, 20, 10000, 5000) == 35);
    assert(deskport::adaptiveFecPercentage(true, false, 40, 10000, 5000) == 50); // capped at 50%
    assert(deskport::adaptiveFecPercentage(true, false, 20, 20000, 5000) == 20); // expired at 15 s
    assert(deskport::adaptiveFecPercentage(false, false, 20, 10000, 5000) == 35);
    assert(deskport::adaptiveFecPercentage(false, false, 20, 20000, 5000) == 20);
    assert(deskport::adaptiveFecPercentage(false, true, 20, 10000, 5000) == 35);
    assert(deskport::adaptiveFecPercentage(true, true, 20, 10000, 5000) == 35);
    assert(deskport::adaptiveFecPercentage(false, true, 20, 20000, 5000) == 20);
    assert(deskport::adaptiveFecPercentage(false, true, 0, 10000, 5000) == 0); // explicit FEC off stays off
    assert(deskport::saverMinParity(false, 2, 10000, 5000, true) == 3);
    assert(deskport::saverMinParity(false, 2, 20000, 5000, true) == 2);
    assert(deskport::saverMinParity(true, 2, 10000, 5000, false) == 3); // active loss boosts saver parity
    assert(deskport::saverMinParity(true, 2, 25000, 5000, false) == 2); // 15..60 s holds viewer minimum
    assert(deskport::saverMinParity(true, 2, 70000, 5000, false) == 1); // >= 60 s clean relaxes to 1
    assert(deskport::saverMinParity(true, 0, 10000, 5000, false) == 0); // explicit 0 stays 0
    // Connection warning copy respects active data saver and live rate caps.
    assert(shouldSuggestReduceBitrate(15000, 0, false));
    assert(!shouldSuggestReduceBitrate(5000, 0, false));
    assert(!shouldSuggestReduceBitrate(15000, 1529, false));
    assert(shouldSuggestReduceBitrate(15000, 8000, false));
    assert(!shouldSuggestReduceBitrate(15000, 0, true));
    assert(!shouldSuggestReduceBitrate(25000, 1529, true));

    // Scroll pacing: bounded steps, total and direction preserved.
    assert(deskport::scrollStepPoints(1.0) == 40 && deskport::scrollStepPoints(2.0) == 20);
    assert(deskport::scrollStepPoints(0.0) == 40 && deskport::scrollStepPoints(16.0) == 4);
    deskport::ScrollPacer pacer;
    pacer.add(-50, 0);
    auto step = pacer.take(20);
    assert(step.vertical == -20 && step.horizontal == 0 && pacer.pending());
    pacer.take(20);
    step = pacer.take(20);
    assert(step.vertical == -10 && !pacer.pending());
    assert(pacer.take(20).empty());
    pacer.add(250, -90);
    int v = 0, h = 0, steps = 0;
    while (pacer.pending()) {
        step = pacer.take(40); ++steps;
        assert(std::abs(step.vertical) <= 40 && std::abs(step.horizontal) <= 40);
        v += step.vertical; h += step.horizontal;
    }
    assert(v == 250 && h == -90 && steps == 7);
    pacer.add(120, 0); pacer.take(40); pacer.add(-80, 0); // reversal cancels pending distance
    assert(!pacer.pending());
    pacer.add(30, 0); pacer.clear(); assert(!pacer.pending());
    // Fine touchpad high-res increments accumulate instead of truncating to zero.
    pacer.addHighRes(120, 0, 10, 5);
    assert(pacer.take(100).vertical == 50 && !pacer.pending());
    pacer.addHighRes(1, 0, 10, 5); assert(!pacer.pending());
    pacer.addHighRes(1, 0, 10, 5); assert(!pacer.pending());
    pacer.addHighRes(1, 0, 10, 5); // 3 * 50 = 150 -> 1 pt + 30/120 remainder
    assert(pacer.take(40).vertical == 1 && !pacer.pending());
    pacer.addHighRes(2, 0, 10, 5); // 30 + 100 = 130 -> 1 pt + 10/120 remainder
    assert(pacer.take(40).vertical == 1 && !pacer.pending());
    pacer.addHighRes(-1, 0, 10, 5); // reversal drops positive remainder
    assert(!pacer.pending());
    pacer.addHighRes(-2, 0, 10, 5); // -50 + -100 = -150 -> -1 pt
    assert(pacer.take(40).vertical == -1 && !pacer.pending());
    pacer.clear();
    // Sliding token-bucket budget: smooth 60/120 Hz scrolls under 20 pt / 16 ms
    // pass immediately even with sub-16 ms Wi-Fi arrival jitter; large bursts
    // still pace cleanly at maxStep per 16 ms.
    pacer.add(-4, 0);
    step = pacer.takeAvailable(20, 0);
    assert(step.vertical == -4 && !pacer.pending() && pacer.waitUs(20, 0) == 0);
    pacer.add(-4, 0); // Arrives at 14.0 ms (< 16 ms Wi-Fi jitter): zero lockout.
    step = pacer.takeAvailable(20, 14000);
    assert(step.vertical == -4 && !pacer.pending());
    pacer.add(-3, 0); // Arrives 8.33 ms later (120 Hz): still zero lockout.
    step = pacer.takeAvailable(20, 22330);
    assert(step.vertical == -3 && !pacer.pending());
    pacer.clear();
    pacer.add(-50, 0); // Large wheel spike exceeds 20 pt budget.
    step = pacer.takeAvailable(20, 100000);
    assert(step.vertical == -20 && pacer.pending());
    assert(pacer.waitUs(20, 100000) == 16000);
    assert(pacer.waitUs(20, 108000) == 8000); // Half refilled; waits for full 20 pt step.
    assert(pacer.waitUs(20, 116000) == 0);
    step = pacer.takeAvailable(20, 116000);
    assert(step.vertical == -20 && pacer.pending());
    assert(pacer.waitUs(20, 116000) == 8000); // Only 10 pt left -> waits half window.
    step = pacer.takeAvailable(20, 124000);
    assert(step.vertical == -10 && !pacer.pending());
    pacer.clear();

    // Daily traffic: cumulative counters per session, new sessions start at
    // zero, midnight starts a new day, levels at 70/85/100%.
    DeskPortTraffic::DailyUsage today;
    assert(today.account("2026-10-15", "a", 100) == 100);
    assert(today.account("2026-10-15", "a", 250) == 150);
    assert(today.account("2026-10-15", "b", 50) == 50 && today.used == 300);
    assert(today.account("2026-10-15", "a", 250) == 0);
    assert(today.account("2026-10-15", "a", 30) == 30);   // restarted session
    assert(today.account("2026-10-15", "a", -5) == 0 && today.used == 330);
    today.forget("b");
    assert(today.account("2026-10-15", "b", 70) == 70 && today.used == 400);
    assert(today.account("2026-10-16", "a", 40) == 10 && today.used == 10 && today.day == "2026-10-16");
    today.reset(); assert(today.used == 0);
    using DeskPortTraffic::Level;
    assert(DeskPortTraffic::level(699, 1000) == Level::Normal);
    assert(DeskPortTraffic::level(700, 1000) == Level::Warning);
    assert(DeskPortTraffic::level(849, 1000) == Level::Warning);
    assert(DeskPortTraffic::level(850, 1000) == Level::Critical);
    assert(DeskPortTraffic::level(1000, 1000) == Level::Exceeded);
    assert(DeskPortTraffic::level(5, 0) == Level::Normal);
    assert(DeskPortTraffic::level(8000000000LL, 10000000000LL) == Level::Warning);
    assert(DeskPortTraffic::level(9000000000LL, 10000000000LL) == Level::Critical);
    // Distinct strides/padding; a one-byte change anywhere must be detected.
    std::vector<unsigned char> a(128*80,42), b(160*80,42);
    for(int y=0;y<80;++y) b[y*160+120]=99;
    assert(deskport::samePlane(a.data(),128,b.data(),160,120,80));
    for(int y=0;y<80;++y) for(int x=0;x<120;++x) {
        b[y*160+x]^=1;
        assert(!deskport::samePlane(a.data(),128,b.data(),160,120,80));
        b[y*160+x]^=1;
    }
    assert(!deskport::samePlane(nullptr,128,b.data(),160,120,80));
    assert(!deskport::samePlane(a.data(),100,b.data(),160,120,80));
    unsigned char fec[22]{}; fec[11]=100;fec[13]=20;fec[15]=90;fec[17]=5;fec[20]=1;
    assert(deskport::unrecoverableFec(fec,21));
    for(unsigned n=0;n<21;++n) assert(!deskport::unrecoverableFec(fec,n));
    assert(!deskport::unrecoverableFec(fec,22));
    fec[17]=10;assert(!deskport::unrecoverableFec(fec,21)); // repaired
    fec[17]=21;assert(!deskport::unrecoverableFec(fec,21)); // malformed
    deskport::StreamPolicy p(60);
    for(int n=0;n<100;++n)p.loss(8000+n); // one burst, no change
    assert(p.frameRate(8200)==60);
    p.loss(9500);p.loss(11000);assert(p.frameRate(11000)==30);
    int admitted=0;
    for(int n=0;n<600;++n) admitted+=p.admit(12000000LL+n*1000000LL/60);
    assert(admitted>=299 && admitted<=301);
    // Even with realistic capture jitter, 30 fps target must not drift upward to 32 fps.
    deskport::StreamPolicy jittered(60);
    jittered.loss(8000); jittered.loss(9500); jittered.loss(11000);
    assert(jittered.frameRate(11000) == 30);
    int jitterAdmitted = 0;
    for (int n = 0; n < 300; ++n) {
        const std::int64_t jitter = (n % 3 == 0) ? 1500 : ((n % 3 == 1) ? -800 : 400);
        jitterAdmitted += jittered.admit(12000000LL + n * 16667LL + jitter);
    }
    assert(jitterAdmitted >= 149 && jitterAdmitted <= 151);
    // Game mode never halves frame rate on congestion and keeps continuous cadence.
    assert(jittered.frameRate(11000, true) == 60);
    assert(jittered.admit(12000500LL, false, true));
    deskport::FrameCadence gameCadence(60);
    gameCadence.game = true;
    gameCadence.policy.loss(8000); gameCadence.policy.loss(9500); gameCadence.policy.loss(11000);
    assert(gameCadence.floor(12000000) == 60);
    assert(gameCadence.admit(12000000, false, false));
    assert(!gameCadence.admit(12010000, false, false));
    assert(gameCadence.admit(12016667, false, false)); // continuous 60 fps even when static
    // A denied update stays pending until the next slot; no new capture is required.
    assert(!p.admit(21984000));
    assert(p.admit(22000000,true)); // recovery never waits
    assert(p.frameRate(40999)==30);assert(p.frameRate(42000)==60);
    deskport::StreamPolicy idle(60);
    idle.loss(8000);idle.loss(9500);idle.loss(11000);
    assert(idle.frameRate(100000)==30); // idle must not count as a healthy trial
    idle.loss(101000);idle.loss(102500);idle.loss(104000);
    assert(idle.frameRate(104000)==15);
    idle.loss(113000);idle.loss(114500);idle.loss(116000);
    assert(idle.frameRate(116000)==15);
    deskport::StreamPolicy low(10);
    low.loss(8000);low.loss(9500);low.loss(11000);assert(low.frameRate(11000)==10);
    // Input packets are classified without unaligned reads or retaining key data.
    auto packet = [](unsigned type, unsigned size) {
        std::vector<unsigned char> p(size);
        p[3] = size - 4;
        for (int i=0;i<4;++i) p[4+i] = (type >> (8*i)) & 255;
        return p;
    };
    deskport::InputActivity input;
    auto key = packet(3,14);
    auto boost = input.observe(key.data(),key.size(),1000);
    assert(deskport::activityFrameRate(boost,1000,120)==60);
    assert(deskport::activityFrameRate(boost,1000,15)==15); // loss cap wins
    assert(deskport::activityFrameRate(boost,1350,60)==1);
    input.observe(key.data(),key.size(),1100);
    boost=input.observe(key.data(),key.size(),1200);
    assert(boost.untilMs==1900); // continued typing holds activity
    assert(deskport::activityFrameRate(boost,1900,60)==1);
    for(unsigned n=0;n<14;++n) assert(input.observe(key.data(),n,1300).untilMs==0);
    key[3]=11;assert(input.observe(key.data(),key.size(),1300).untilMs==0);
    deskport::InputActivity pointer;
    auto move=packet(7,12);
    for(int i=0;i<1000;++i) {
        move[8]=(i%2)?255:0;move[9]=(i%2)?255:1;
        assert(pointer.observe(move.data(),move.size(),i*10).untilMs==0);
    }
    move[8]=0;move[9]=2;
    boost=pointer.observe(move.data(),move.size(),11000);
    assert(boost.fps==60 && boost.untilMs==11180);
    pointer.observe(move.data(),move.size(),11050);
    boost=pointer.observe(move.data(),move.size(),11100);
    assert(boost.fps==60 && boost.untilMs==11800);
    auto scroll = packet(10, 14); scroll[9] = 1;
    deskport::InputActivity wheel;
    auto scrollBoost = wheel.observe(scroll.data(), scroll.size(), 2000);
    assert(scrollBoost.fps == 60 && scrollBoost.untilMs == 3000);
    // Native touch (0x55000002) and pen (0x55000003): tap gets 350 ms, drag/move
    // and post-drag release keep a 1000 ms inertia window; cancel/leave stay quiet.
    auto touch = packet(0x55000002u, 36);
    deskport::InputActivity touchAct;
    touch[8] = 1; // DOWN
    auto tb = touchAct.observe(touch.data(), touch.size(), 1000);
    assert(tb.fps == 60 && tb.untilMs == 1350);
    touch[8] = 2; // plain tap UP (no prior MOVE) -> 350 ms
    tb = touchAct.observe(touch.data(), touch.size(), 1040);
    assert(tb.fps == 60 && tb.untilMs == 1390);
    touch[8] = 3; // MOVE -> 1000 ms active drag/scroll window
    tb = touchAct.observe(touch.data(), touch.size(), 2000);
    assert(tb.fps == 60 && tb.untilMs == 3000);
    touch[8] = 1; // second finger DOWN during gesture does not erase inertia tail
    tb = touchAct.observe(touch.data(), touch.size(), 2020);
    assert(tb.fps == 60 && tb.untilMs == 3000);
    touch[8] = 2; // UP within 400 ms of MOVE -> 1000 ms momentum scroll tail
    tb = touchAct.observe(touch.data(), touch.size(), 2100);
    assert(tb.fps == 60 && tb.untilMs == 3100);
    for (unsigned quiet : {4u, 6u, 7u, 8u}) {
        touch[8] = static_cast<unsigned char>(quiet);
        assert(touchAct.observe(touch.data(), touch.size(), 4000).untilMs == 0);
    }
    assert(touchAct.observe(touch.data(), 35, 4100).untilMs == 0);
    auto pen = packet(0x55000003u, 36);
    deskport::InputActivity penAct;
    pen[8] = 0; // HOVER -> motion (180 ms)
    auto pb = penAct.observe(pen.data(), pen.size(), 5000);
    assert(pb.fps == 60 && pb.untilMs == 5180);
    pen[8] = 1; // DOWN -> 350 ms
    pb = penAct.observe(pen.data(), pen.size(), 6000);
    assert(pb.fps == 60 && pb.untilMs == 6350);
    pen[8] = 3; // MOVE -> 1000 ms
    pb = penAct.observe(pen.data(), pen.size(), 6050);
    assert(pb.fps == 60 && pb.untilMs == 7050);
    pen[8] = 2; // UP after stroke -> 1000 ms
    pb = penAct.observe(pen.data(), pen.size(), 6120);
    assert(pb.fps == 60 && pb.untilMs == 7120);
    pen[8] = 6; // HOVER_LEAVE -> no wake
    assert(penAct.observe(pen.data(), pen.size(), 8000).untilMs == 0);
    auto abs=packet(5,18);abs[15]=100;abs[17]=100;abs[9]=50;abs[11]=50;
    deskport::InputActivity absolute;
    assert(absolute.observe(abs.data(),abs.size(),1000).untilMs==0);
    for(int i=0;i<1000;++i) {
        abs[9]=50+(i%2);
        assert(absolute.observe(abs.data(),abs.size(),1010+i*10).untilMs==0);
    }
    abs[9]=52;assert(absolute.observe(abs.data(),abs.size(),12000).fps==60);
    assert(deskport::activityFrameRate({},0,60)==1);
    assert(deskport::activityFrameRate(boost,11100,1)==1);
    deskport::StreamPolicy absoluteClock(60, 100000);
    absoluteClock.loss(100000); absoluteClock.loss(101500); absoluteClock.loss(103000);
    assert(absoluteClock.frameRate(103000)==60); // same startup guard for both clocks
    absoluteClock.loss(105000); absoluteClock.loss(108000);
    assert(absoluteClock.frameRate(108000)==30);
    deskport::FrameCadence cadence(60);
    assert(cadence.admit(1000000,true,false));
    assert(!cadence.admit(1999999,false,false));
    assert(cadence.admit(2000000,false,false)); // one-second idle refresh
    assert(cadence.admit(2001000,true,false)); // changed content bypasses idle timer
    cadence.boost = {2350,60};
    assert(cadence.admit(2020000,false,false)); // input wakes duplicates immediately
    assert(!cadence.admit(2030000,false,false));
    assert(cadence.admit(2040000,false,false));
    assert(cadence.admit(2350000,false,false)); // still refining the last change
    assert(!cadence.admit(2600000,false,false)); // refinement over: idle floor
    assert(cadence.admit(2600001,false,true)); // recovery does not wait for idle
    assert(deskport::refineFrameRate(1499,1000,60)==60 && deskport::refineFrameRate(1500,1000,60)==1);
    assert(deskport::refineFrameRate(1200,1000,15)==15 && deskport::refineFrameRate(1200,-1,60)==1);
    deskport::FrameCadence pending(60);
    pending.policy.loss(8000); pending.policy.loss(9500); pending.policy.loss(11000);
    assert(pending.admit(12000000,true,false));
    assert(!pending.admit(12005000,true,false));
    assert(pending.admit(12034000,false,false)); // final update survives denied slot
    assert(pending.admit(12068000,false,false)); // refinement at the congestion ceiling
    assert(!pending.admit(12090000,false,false));
    assert(!pending.admit(12600000,false,false)); // then the idle floor
    deskport::FrameCadence other(30);
    assert(other.floor(12068000)==1); // no cross-session input state
    // Office saver: a change goes out at once, continuous change at most 8 fps,
    // 4 fps duplicates until two small outputs or a 3 s timeout, then a 5 s
    // refresh; recovery is never delayed. Packet size is a quality heuristic.
    assert(deskport::saverFrameRate(1500,true,{},60)==4 && deskport::saverFrameRate(1500,false,{},60)==1);
    assert(deskport::saverFrameRate(1500,false,{1600,60},60)==4 && deskport::saverFrameRate(1500,true,{},1)==1);
    assert(deskport::saverFrameRate(1500,true,{1600,60},60)==8);
    deskport::SaverRefinement refinement;
    refinement.changed(1000);
    assert(refinement.active(4999) && !refinement.active(5000));
    refinement.refreshed(512);
    assert(refinement.active(1500));
    refinement.refreshed(-1); // missing output is not evidence of convergence
    refinement.refreshed(0);
    assert(refinement.active(1750));
    refinement.refreshed(513); // a larger duplicate restarts the small run
    refinement.refreshed(512);
    assert(refinement.active(2000));
    refinement.refreshed(512);
    assert(!refinement.active(2250));
    // Deferred stationary sharpening during burst cooldown must keep the 4 fps
    // refinement tail alive even when lenient QP 51 duplicates are <= 512 B.
    refinement.changed(3000, 70000);
    for (int i = 0; i < 5; ++i) {
        refinement.refreshed(200, true);
        assert(refinement.active(3250 + i * 250));
    }
    refinement.refreshed(200, false);
    assert(refinement.active(4600));
    refinement.refreshed(200, false);
    assert(!refinement.active(4850));
    assert(deskport::saverFastRefineMaxBytes(0) == 49152 && deskport::saverFastRefineMaxBytes(1000) == 49152);
    assert(deskport::saverFastRefineMaxBytes(8000) == 288000 && deskport::saverFastRefineMaxBytes(100000) == 512 * 1024);
    refinement.changed(5000, 20000);
    refinement.refreshed(450);
    refinement.changed(5300, 450); // caret preserves the deadline, breaks the run
    refinement.refreshed(450);
    assert(refinement.active(5550) && !refinement.active(9000));
    refinement.refreshed(450);
    assert(!refinement.active(5800));
    deskport::SaverGate saverGate;
    assert(saverGate.admit(1000000,false) && !saverGate.admit(1124999,false) && saverGate.admit(1125000,false));
    assert(saverGate.admit(1130000,true) && !saverGate.admit(1254999,false) && saverGate.admit(1255000,false));
    assert(saverGate.admit(2000000,false,true) && !saverGate.admit(2031249,false,true) && saverGate.admit(2031250,false,true));
    deskport::FrameCadence saving(60);
    saving.saver = true;
    assert(saving.admit(20000000,true,false));  // a single change is not delayed
    saving.encoded(5000);                       // large enough to refine
    assert(!saving.admit(20030000,true,false)); // continuous change waits for the gate
    assert(!saving.admit(20124999,false,false));
    assert(saving.admit(20125000,false,false)); // and still sends the final picture
    saving.encoded(-1);                         // unknown size refines
    assert(!saving.admit(20200000,false,false));
    assert(!saving.admit(20374999,false,false));
    assert(saving.admit(20375000,false,false)); // first duplicate at 4 fps
    saving.encoded(2000);                     // keep improving the picture
    assert(saving.admit(20625000,false,false));
    saving.encoded(512);                      // one small duplicate is insufficient
    assert(saving.admit(20875000,false,false));
    saving.encoded(512);                      // two small duplicates stop the tail
    assert(!saving.admit(25874999,false,false));
    assert(saving.admit(25875000,false,false));
    saving.encoded(200);
    assert(saving.admit(25875001,false,true)); // recovery does not wait
    saving.encoded(200);                       // tiny recovery is not a duplicate
    assert(saving.admit(26125001,false,false));
    saving.encoded(0);
    assert(saving.admit(26375001,false,false));
    saving.encoded(0);
    assert(saving.admit(40000000,true,false)); // first change after idle is immediate
    // Continuous changes use the content cadence, not the duplicate-frame floor.
    assert(saving.admit(40125000,true,false));
    assert(saving.admit(40250000,true,false));
    // Small updates skip extra duplicates; they preserve a pending large update.
    assert(!deskport::saverRefines(450) && !deskport::saverRefines(1024));
    assert(deskport::saverRefines(1025) && deskport::saverRefines(-1));
    deskport::FrameCadence tick(60);
    tick.saver = true;
    assert(tick.admit(50000000,true,false));
    tick.encoded(450);
    assert(!tick.admit(50500000,false,false) && !tick.admit(54999999,false,false));
    assert(tick.admit(55000000,false,false));
    assert(tick.admit(60000000,true,false));
    tick.encoded(20000);                        // scrolled text
    assert(tick.admit(60300000,true,false));
    tick.encoded(450);                          // caret right after the scroll
    assert(tick.admit(60800000,false,false));   // the scroll still refines
    tick.encoded(512);
    assert(tick.admit(61050000,false,false));
    tick.encoded(512);
    assert(!tick.admit(66049999,false,false));
    assert(tick.admit(66050000,false,false));
    // Missing/large output cannot keep an unchanged picture refining forever.
    deskport::FrameCadence bounded(60);
    bounded.saver = true;
    assert(bounded.admit(70000000,true,false));
    bounded.encoded(-1);
    for (int i = 1; i < 16; ++i) {
        assert(bounded.admit(70000000 + i * 250000,false,false));
        bounded.encoded(i % 2 ? -1 : 5000);
    }
    assert(!bounded.admit(74000000,false,false));
    assert(!bounded.admit(78749999,false,false));
    assert(bounded.admit(78750000,false,false));
    deskport::lastEncodedFrame = {7, 450};
    assert(deskport::encodedBytes(7)==450 && deskport::encodedBytes(8)==-1);
    // Data saver FEC: one parity shard on a clean link, boosted to 3 during the
    // 15 s active-loss window, and the viewer's minimum for 15..60 s after loss.
    assert(deskport::saverMinParity(true,2,100000,0)==1 && deskport::saverMinParity(true,2,100000,50000)==2);
    assert(deskport::saverMinParity(true,2,100000,90000)==3);
    assert(deskport::saverMinParity(false,2,100000,0)==2 && deskport::saverMinParity(true,1,100000,0)==1);
    assert(deskport::saverMinParity(true,0,100000,0)==0 && deskport::saverMinParity(true,0,100000,95000)==0);

    // Data saver ambient micro-animation throttling (Strategy A): hands-off
    // small encoded updates (<= 4 KB to enter, <= 6 KB hysteresis to stay)
    // step down from 8 fps to 2 fps and skip duplicate sharpening, even when
    // GPU-composited apps (Electron/Chromium) report large OS dirty rects.
    // Input or a genuinely large encoded frame (> 6 KB) wakes immediately.
    deskport::SaverAmbient ambient;
    assert(!ambient.active(false));
    ambient.encoded(false, 2200, true, true);
    assert(!ambient.active(false));
    assert(ambient.suppressRefinement(false, 2200, true, true));
    ambient.encoded(false, 3100, true, true);
    assert(!ambient.active(false));
    ambient.encoded(false, 1800, true, true);
    assert(ambient.active(false));
    assert(!ambient.active(true)); // input always bypasses ambient
    // GPU-composited full-window surface swap (large dirty rect, small encoded
    // frame) must NOT veto ambient throttling; user input still resets immediately.
    ambient.captured(false, true, false);
    assert(ambient.active(false));
    ambient.encoded(false, 4800, true, false); // within 6 KB hysteresis while active
    assert(ambient.active(false) && ambient.suppressRefinement(false, 4800, true, false));
    ambient.captured(true, true, false);
    assert(!ambient.active(false));
    // Electron/Chromium path from cold start: large dirty rect + <= 4 KB frames
    // still enter ambient mode on frame 3 and suppress false sharpening from frame 2.
    ambient.encoded(false, 2500, true, false);
    assert(!ambient.active(false) && !ambient.suppressRefinement(false, 2500, true, false));
    ambient.encoded(false, 3200, true, false);
    assert(!ambient.active(false) && ambient.suppressRefinement(false, 3200, true, false));
    ambient.encoded(false, 2800, true, false);
    assert(ambient.active(false));
    // Large encoded frame (> 6 KB) exits ambient and allows sharpening again.
    ambient.encoded(false, 16000, true, false);
    assert(!ambient.active(false) && !ambient.suppressRefinement(false, 16000, true, false));
    // Even if an OS dirty-rect hint claims small damage, a large encoded frame
    // must still exit ambient mode and allow sharpening.
    ambient.encoded(false, 16000, true, true);
    assert(!ambient.active(false) && !ambient.suppressRefinement(false, 16000, true, true));
    // SaverGate ambient slot is 500 ms (2 fps), pulled forward immediately by
    // a large change (125 ms) or user input (31.25 ms).
    deskport::SaverGate ambGate;
    assert(ambGate.admit(10000000, false, false, true));
    assert(!ambGate.admit(10499999, false, false, true));
    assert(ambGate.admit(10500000, false, false, true)); // 2 fps ambient cadence
    assert(!ambGate.admit(10624999, false, false, false));
    assert(ambGate.admit(10625000, false, false, false)); // large change pulls 500 ms -> 125 ms
    assert(ambGate.admit(11000000, false, false, true));
    assert(ambGate.admit(11031250, false, true, false)); // input pulls 500 ms -> 31.25 ms
    // Synchronous FrameCadence also enters 2 fps ambient mode on repeated <= 4 KB
    // hands-off changes without starting a 4 fps sharpening loop.
    deskport::FrameCadence ambSync(60);
    ambSync.saver = true;
    assert(ambSync.admit(80000000, true, false)); ambSync.encoded(2400);
    assert(ambSync.admit(80125000, true, false)); ambSync.encoded(2600);
    assert(ambSync.admit(80250000, true, false)); ambSync.encoded(2500);
    // Slot offered at 80250000 was 80375000; once admitted under ambient, next slot is +500 ms.
    assert(ambSync.admit(80375000, true, false)); ambSync.encoded(2300);
    assert(!ambSync.admit(80874999, true, false));
    assert(ambSync.admit(80875000, true, false)); ambSync.encoded(2100);
    // Input immediately pulls back to 32 fps.
    ambSync.boost = {81500, 60};
    assert(ambSync.admit(80906250, true, false));
    std::cout << "PASS: exact pixels, malformed/repaired FEC, burst hysteresis, frame cadence, recovery bypass, idle recovery guard, bandwidth ceilings, remote rate control, data saver cadence, ambient throttle and FEC, scroll pacing, daily traffic\n";
}
