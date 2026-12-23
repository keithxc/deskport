#!/usr/bin/env python3
"""Unit, overlay, and real RtpAudioQueue compatibility tests for host audio silence gate."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os
import shutil
import subprocess
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMMON = ROOT / "moonlight-common-c" / "moonlight-common-c"

HARNESS_CPP = r"""
#include "host/common/audiogate.h"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "CHECK FAILED at line %d: %s\n", __LINE__, #cond); \
        std::abort(); \
    } \
} while (0)

extern "C" {
#include "Limelight-internal.h"
#include "RtpAudioQueue.h"
#include "rs.h"

int AppVersionQuad[4] = {7, 1, 431, -1};
int AudioPacketDuration = 5;
CONNECTION_LISTENER_CALLBACKS ListenerCallbacks = {};

static uint64_t g_fakeMillis = 1000;
uint64_t PltGetMillis(void) { return g_fakeMillis; }

static std::vector<std::string> g_logs;
static void captureLog(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_logs.emplace_back(buf);
}
}

static std::vector<float> makeFrame(std::size_t samples, float value) {
    return std::vector<float>(samples, value);
}

static void testGateUnit() {
    using deskport::AudioSilenceGate;
    using deskport::kAudioFecDataShards;
    using deskport::kAudioHangoverMs;
    using deskport::kAudioPrimeGapMs;

    // 1. Signal detection thresholds: zero, 16-bit dither, NaN/Inf vs audible signal.
    {
        auto zero = makeFrame(480, 0.0f);
        CHECK(!deskport::audioFrameHasSignal(zero.data(), zero.size()));
        auto dither = makeFrame(480, 1.5e-4f);
        CHECK(!deskport::audioFrameHasSignal(dither.data(), dither.size()));
        auto negNear = makeFrame(480, -2.4e-4f);
        CHECK(!deskport::audioFrameHasSignal(negNear.data(), negNear.size()));
        auto nonFinite = makeFrame(480, 0.0f);
        nonFinite[10] = std::numeric_limits<float>::quiet_NaN();
        nonFinite[20] = std::numeric_limits<float>::infinity();
        CHECK(!deskport::audioFrameHasSignal(nonFinite.data(), nonFinite.size()));

        // Multi-channel: signal only on channel 6 of 8ch frame.
        auto surround = makeFrame(240 * 8, 0.0f);
        surround[240 * 8 - 2] = -3.0e-4f;
        CHECK(deskport::audioFrameHasSignal(surround.data(), surround.size()));
    }

    // 2. Startup silent 3-stage prime: 4 pkts -> 250 ms gap -> 8 pkts -> suppressed.
    {
        AudioSilenceGate gate(5);
        auto silent = makeFrame(480, 0.0f);
        for (int i = 0; i < 4; ++i) {
            CHECK(gate.admit(silent.data(), silent.size(), true));
        }
        CHECK(gate.phase() == AudioSilenceGate::Phase::PrimeGap);
        CHECK(gate.emittedPackets() == 4);

        const int gapFrames = kAudioPrimeGapMs / 5;
        for (int i = 0; i < gapFrames; ++i) {
            CHECK(!gate.admit(silent.data(), silent.size(), true));
            CHECK((gate.emittedPackets() % kAudioFecDataShards) == 0);
        }
        CHECK(gate.suppressedPackets() == std::uint64_t(gapFrames));

        for (int i = 0; i < 8; ++i) {
            CHECK(gate.admit(silent.data(), silent.size(), true));
        }
        CHECK(gate.phase() == AudioSilenceGate::Phase::Suppressed);
        CHECK(gate.clientSynced());
        CHECK(gate.emittedPackets() == 12);

        // 10 minutes of pure silence = 120,000 frames -> 0 packets emitted!
        for (int i = 0; i < 120000; ++i) {
            CHECK(!gate.admit(silent.data(), silent.size(), true));
        }
        CHECK(gate.emittedPackets() == 12);
        CHECK(gate.suppressedPackets() == std::uint64_t(gapFrames + 120000));

        // Instant wakeup on first audible frame.
        auto tone = makeFrame(480, 0.05f);
        CHECK(gate.admit(tone.data(), tone.size(), true));
        CHECK(gate.phase() == AudioSilenceGate::Phase::Active);
        CHECK(gate.emittedPackets() == 13);
    }

    // 3. Active -> silence hangover and exact 4-packet FEC alignment for all remainders 0..3.
    for (int activeFrames = 1; activeFrames <= 8; ++activeFrames) {
        AudioSilenceGate gate(5);
        auto silent = makeFrame(480, 0.0f);
        auto tone = makeFrame(480, 0.1f);
        // Complete startup prime cleanly.
        for (int i = 0; i < 4 + (kAudioPrimeGapMs / 5) + 8; ++i) {
            gate.admit(silent.data(), silent.size(), true);
        }
        CHECK(gate.phase() == AudioSilenceGate::Phase::Suppressed);

        for (int i = 0; i < activeFrames; ++i) {
            CHECK(gate.admit(tone.data(), tone.size(), true));
        }
        int hangoverEmitted = 0;
        while (gate.admit(silent.data(), silent.size(), true)) {
            ++hangoverEmitted;
            CHECK(hangoverEmitted <= (kAudioHangoverMs / 5) + kAudioFecDataShards);
        }
        CHECK(gate.phase() == AudioSilenceGate::Phase::Suppressed);
        CHECK((gate.emittedPackets() % kAudioFecDataShards) == 0);
        // Hangover must cover at least kAudioHangoverMs - 5 ms before sleeping.
        CHECK(hangoverEmitted * 5 >= kAudioHangoverMs - 5);
    }

    // 4. Sound arriving during startup stays active until >= 600 ms emitted AND >= 400 ms hangover.
    {
        AudioSilenceGate gate(5);
        auto silent = makeFrame(480, 0.0f);
        auto tone = makeFrame(480, 0.2f);
        CHECK(gate.admit(tone.data(), tone.size(), true));
        for (int i = 0; i < 3; ++i) CHECK(gate.admit(silent.data(), silent.size(), true));
        CHECK(gate.phase() == AudioSilenceGate::Phase::Active);
        CHECK(!gate.clientSynced());

        int count = 0;
        while (gate.admit(silent.data(), silent.size(), true)) {
            ++count;
            CHECK(count < 200);
        }
        CHECK(gate.clientSynced());
        CHECK(gate.emittedPackets() * 5 >= 600);
        CHECK((gate.emittedPackets() % kAudioFecDataShards) == 0);
    }

    // 5. Dynamic Game Mode toggle (enabled=false bypasses immediately; re-enabling sleeps cleanly).
    {
        AudioSilenceGate gate(5);
        auto silent = makeFrame(480, 0.0f);
        for (int i = 0; i < 4 + (kAudioPrimeGapMs / 5) + 8; ++i) {
            gate.admit(silent.data(), silent.size(), true);
        }
        CHECK(gate.phase() == AudioSilenceGate::Phase::Suppressed);

        // Disable gate (Game Mode ON): every silent frame emits immediately.
        for (int i = 0; i < 7; ++i) {
            CHECK(gate.admit(silent.data(), silent.size(), false));
        }
        CHECK(gate.emittedPackets() == 19);

        // Re-enable gate (Game Mode OFF): drains hangover + aligns to 4-packet boundary.
        while (gate.admit(silent.data(), silent.size(), true)) {}
        CHECK(gate.phase() == AudioSilenceGate::Phase::Suppressed);
        CHECK((gate.emittedPackets() % kAudioFecDataShards) == 0);
    }

    // 6. 10 ms packet duration support.
    {
        AudioSilenceGate gate(10);
        auto silent = makeFrame(960, 0.0f);
        for (int i = 0; i < 4; ++i) CHECK(gate.admit(silent.data(), silent.size(), true));
        CHECK(gate.phase() == AudioSilenceGate::Phase::PrimeGap);
        for (int i = 0; i < 25; ++i) CHECK(!gate.admit(silent.data(), silent.size(), true));
        for (int i = 0; i < 8; ++i) CHECK(gate.admit(silent.data(), silent.size(), true));
        CHECK(gate.phase() == AudioSilenceGate::Phase::Suppressed);
        CHECK(gate.emittedPackets() == 12);
    }
}

struct WirePacket {
    std::vector<uint8_t> bytes;
    uint16_t seq;
    bool isFec;
};

// End-to-end simulation of Sunshine audioBroadcastThread -> moonlight-common-c AudioStream + RtpAudioQueue.
static void testRealRtpAudioQueueCompat() {
    ListenerCallbacks.logMessage = captureLog;
    g_logs.clear();
    g_fakeMillis = 1000;
    AudioPacketDuration = 5;

    reed_solomon_init();
    reed_solomon* hostRs = reed_solomon_new(RTPA_DATA_SHARDS, RTPA_FEC_SHARDS);
    const unsigned char parity[8] = {0x77, 0x40, 0x38, 0x0e, 0xc7, 0xa7, 0x0d, 0x6c};
    std::memcpy(hostRs->p, parity, sizeof(parity));

    RTP_AUDIO_QUEUE clientQueue;
    RtpaInitializeQueue(&clientQueue);

    constexpr std::size_t kPayloadSize = 64; // Typical AES-padded 96 kbps 5 ms Opus frame
    uint16_t hostSeq = 0;
    uint32_t hostTs = 0;
    std::vector<std::vector<uint8_t>> blockBuf(RTPA_TOTAL_SHARDS, std::vector<uint8_t>(kPayloadSize, 0));

    // Exact AudioStream.c initial state
    bool receivedDataFromPeer = false;
    uint32_t packetsToDrop = 500 / AudioPacketDuration; // 100
    uint16_t lastDecodedSeq = 0;
    bool hasLastDecodedSeq = false;
    int decodedCount = 0;
    std::vector<uint32_t> decodedTags;

    auto feedClient = [&](const WirePacket& pkt) {
        if (!receivedDataFromPeer) {
            receivedDataFromPeer = true;
        }
        PRTP_PACKET rtp = reinterpret_cast<PRTP_PACKET>(const_cast<uint8_t*>(pkt.bytes.data()));
        if (packetsToDrop > 0) {
            if (rtp->packetType == 97) packetsToDrop--;
            return;
        }
        std::vector<uint8_t> copy = pkt.bytes;
        PRTP_PACKET hostOrder = reinterpret_cast<PRTP_PACKET>(copy.data());
        hostOrder->sequenceNumber = BE16(hostOrder->sequenceNumber);
        hostOrder->timestamp = BE32(hostOrder->timestamp);
        hostOrder->ssrc = BE32(hostOrder->ssrc);

        int status = RtpaAddPacket(&clientQueue, hostOrder, static_cast<uint16_t>(copy.size()));
        if (RTPQ_HANDLE_NOW(status)) {
            if (hasLastDecodedSeq) {
                CHECK(static_cast<uint16_t>(lastDecodedSeq + 1) == hostOrder->sequenceNumber);
            }
            lastDecodedSeq = hostOrder->sequenceNumber;
            hasLastDecodedSeq = true;
            uint32_t tag = 0;
            std::memcpy(&tag, copy.data() + sizeof(RTP_PACKET), sizeof(tag));
            decodedTags.push_back(tag);
            decodedCount++;
        } else if (RTPQ_PACKET_READY(status)) {
            uint16_t len = 0;
            PRTP_PACKET qpkt = nullptr;
            while ((qpkt = RtpaGetQueuedPacket(&clientQueue, 0, &len)) != nullptr) {
                CHECK(len == sizeof(RTP_PACKET) + kPayloadSize);
                if (hasLastDecodedSeq) {
                    CHECK(static_cast<uint16_t>(lastDecodedSeq + 1) == qpkt->sequenceNumber);
                }
                lastDecodedSeq = qpkt->sequenceNumber;
                hasLastDecodedSeq = true;
                uint32_t tag = 0;
                std::memcpy(&tag, reinterpret_cast<uint8_t*>(qpkt) + sizeof(RTP_PACKET), sizeof(tag));
                decodedTags.push_back(tag);
                decodedCount++;
                free(qpkt);
            }
        }
    };

    auto emitHostFrame = [&](uint32_t tag, int dropMask = 0) {
        const uint16_t seq = hostSeq++;
        const uint32_t ts = hostTs;
        hostTs += AudioPacketDuration;

        auto& shard = blockBuf[seq % RTPA_DATA_SHARDS];
        std::fill(shard.begin(), shard.end(), static_cast<uint8_t>(seq & 0xFF));
        std::memcpy(shard.data(), &tag, sizeof(tag));

        WirePacket dataPkt;
        dataPkt.seq = seq;
        dataPkt.isFec = false;
        dataPkt.bytes.resize(sizeof(RTP_PACKET) + kPayloadSize);
        PRTP_PACKET rtp = reinterpret_cast<PRTP_PACKET>(dataPkt.bytes.data());
        rtp->header = 0x80;
        rtp->packetType = 97;
        rtp->sequenceNumber = BE16(seq);
        rtp->timestamp = BE32(ts);
        rtp->ssrc = 0;
        std::memcpy(dataPkt.bytes.data() + sizeof(RTP_PACKET), shard.data(), kPayloadSize);
        if ((dropMask & (1 << (seq % RTPA_DATA_SHARDS))) == 0) {
            feedClient(dataPkt);
        }

        if ((seq + 1) % RTPA_DATA_SHARDS == 0) {
            uint8_t* ptrs[RTPA_TOTAL_SHARDS];
            for (int i = 0; i < RTPA_TOTAL_SHARDS; ++i) ptrs[i] = blockBuf[i].data();
            reed_solomon_encode(hostRs, ptrs, RTPA_TOTAL_SHARDS, kPayloadSize);

            uint16_t baseSeq = seq - (RTPA_DATA_SHARDS - 1);
            uint32_t baseTs = ts - (RTPA_DATA_SHARDS - 1) * AudioPacketDuration;
            for (int x = 0; x < RTPA_FEC_SHARDS; ++x) {
                WirePacket fecPkt;
                fecPkt.seq = static_cast<uint16_t>(seq + x + 1);
                fecPkt.isFec = true;
                fecPkt.bytes.resize(sizeof(RTP_PACKET) + sizeof(AUDIO_FEC_HEADER) + kPayloadSize);
                PRTP_PACKET frtp = reinterpret_cast<PRTP_PACKET>(fecPkt.bytes.data());
                frtp->header = 0x80;
                frtp->packetType = 127;
                frtp->sequenceNumber = BE16(fecPkt.seq);
                frtp->timestamp = 0;
                frtp->ssrc = 0;
                PAUDIO_FEC_HEADER fhdr = reinterpret_cast<PAUDIO_FEC_HEADER>(fecPkt.bytes.data() + sizeof(RTP_PACKET));
                fhdr->fecShardIndex = static_cast<uint8_t>(x);
                fhdr->payloadType = 97;
                fhdr->baseSequenceNumber = BE16(baseSeq);
                fhdr->baseTimestamp = BE32(baseTs);
                fhdr->ssrc = 0;
                std::memcpy(fecPkt.bytes.data() + sizeof(RTP_PACKET) + sizeof(AUDIO_FEC_HEADER),
                            blockBuf[RTPA_DATA_SHARDS + x].data(), kPayloadSize);
                if ((dropMask & (1 << (RTPA_DATA_SHARDS + x))) == 0) {
                    feedClient(fecPkt);
                }
            }
        }
    };

    deskport::AudioSilenceGate gate(AudioPacketDuration);
    auto silent = makeFrame(480, 0.0f);
    auto tone = makeFrame(480, 0.25f);
    int idleSinceLastPacketMs = 0;

    auto step = [&](const std::vector<float>& pcm, uint32_t tag, int dropMask = 0) {
        g_fakeMillis += AudioPacketDuration;
        if (gate.admit(pcm.data(), pcm.size(), true)) {
            emitHostFrame(tag, dropMask);
            idleSinceLastPacketMs = 0;
        } else {
            idleSinceLastPacketMs += AudioPacketDuration;
            if (idleSinceLastPacketMs >= UDP_RECV_POLL_TIMEOUT_MS) {
                // Exact AudioStream.c line 284 timeout behavior when packet->header.size == 0.
                if (receivedDataFromPeer) {
                    packetsToDrop = 0;
                }
            }
        }
    };

    // Run startup silent prime (4 pkts + 50 quiet frames + 8 sync pkts).
    for (int i = 0; i < 4 + 50 + 8; ++i) {
        step(silent, 0);
    }
    CHECK(receivedDataFromPeer);
    CHECK(packetsToDrop == 0);
    CHECK(!clientQueue.synchronizing);
    CHECK(clientQueue.nextRtpSequenceNumber == 12);
    CHECK(decodedCount == 4); // Block 2 (seq 8..11) decoded smoothly
    CHECK(gate.phase() == deskport::AudioSilenceGate::Phase::Suppressed);

    // 10 minutes of total silence -> 0 packets sent, 0 logs.
    const uint16_t seqBeforeSilence = hostSeq;
    for (int i = 0; i < 120000; ++i) {
        step(silent, 0);
    }
    CHECK(hostSeq == seqBeforeSilence);
    CHECK(g_logs.empty());

    // First real sound arrives! Verify ZERO ms dropped (tag 0xCAFE0001 is immediately decoded!).
    const int beforeSoundDecoded = decodedCount;
    step(tone, 0xCAFE0001u);
    CHECK(decodedCount == beforeSoundDecoded + 1);
    CHECK(decodedTags.back() == 0xCAFE0001u);
    CHECK(lastDecodedSeq == 12);
    CHECK(g_logs.empty());

    // Send 15 more active frames, dropping 2 data shards inside a 4-packet block (shards 0 & 2)
    // to prove RS FEC still recovers 100% cleanly after silence wakeup!
    for (int i = 1; i < 16; ++i) {
        int mask = (i >= 4 && i < 8) ? ((1 << 0) | (1 << 2)) : 0;
        step(tone, 0xCAFE0001u + static_cast<uint32_t>(i), mask);
    }
    CHECK(decodedCount == beforeSoundDecoded + 16);
    CHECK(decodedTags.back() == 0xCAFE0010u);

    // Go silent again until suppressed (with 1 packet dropped in the final hangover block).
    int hangoverSteps = 0;
    while (gate.phase() != deskport::AudioSilenceGate::Phase::Suppressed) {
        // Drop shard 1 in the last block right around 400 ms hangover.
        int mask = (hangoverSteps >= 76 && hangoverSteps < 80) ? (1 << 1) : 0;
        step(silent, 0, mask);
        hangoverSteps++;
        CHECK(hangoverSteps < 100);
    }
    CHECK((hostSeq % RTPA_DATA_SHARDS) == 0);

    // Another 5 minutes of silence, then a second sound burst -> immediate wakeup!
    const uint16_t seqBeforeSilence2 = hostSeq;
    for (int i = 0; i < 60000; ++i) {
        step(silent, 0);
    }
    CHECK(hostSeq == seqBeforeSilence2);

    const int beforeSecondBurst = decodedCount;
    step(tone, 0xBEEF0001u);
    CHECK(decodedCount == beforeSecondBurst + 1);
    CHECK(decodedTags.back() == 0xBEEF0001u);
    CHECK(g_logs.empty());

    RtpaCleanupQueue(&clientQueue);
    reed_solomon_release(hostRs);
}

int main() {
    testGateUnit();
    testRealRtpAudioQueueCompat();
    std::printf("PASS: AudioSilenceGate unit + real RtpAudioQueue/FEC end-to-end tests\n");
    return 0;
}
"""


def run_cpp_and_rtpa_tests() -> None:
    with tempfile.TemporaryDirectory(prefix="deskport-audio-silence-") as tmp:
        td = Path(tmp)
        harness = td / "harness.cpp"
        harness.write_text(HARNESS_CPP)
        cc = os.environ.get("CC", "cc")
        cxx = os.environ.get("CXX", "c++")

        inc = [
            f"-I{ROOT}",
            f"-I{COMMON / 'src'}",
            f"-I{COMMON / 'enet' / 'include'}",
            f"-I{COMMON / 'nanors'}",
            f"-I{COMMON / 'nanors' / 'deps' / 'obl'}",
        ]
        rtpa_obj = td / "RtpAudioQueue.o"
        rs_obj = td / "rs.o"
        oblas_common_obj = td / "oblas_common.o"
        oblas_lite_obj = td / "oblas_lite.o"
        exe = td / "test_audio_silence"

        subprocess.run([cc, "-O2", "-Wall", "-c", *inc, str(COMMON / "src" / "RtpAudioQueue.c"), "-o", str(rtpa_obj)], check=True)
        subprocess.run([cc, "-O2", "-c", *inc, str(COMMON / "nanors" / "rs.c"), "-o", str(rs_obj)], check=True)
        subprocess.run([cc, "-O2", "-c", *inc, str(COMMON / "nanors" / "deps" / "obl" / "oblas_common.c"), "-o", str(oblas_common_obj)], check=True)
        subprocess.run([cc, "-O2", "-c", *inc, str(COMMON / "nanors" / "deps" / "obl" / "oblas_lite.c"), "-o", str(oblas_lite_obj)], check=True)
        subprocess.run(
            [cxx, "-O2", "-std=c++17", "-Wall", "-Wextra", *inc, str(harness), str(rtpa_obj), str(rs_obj), str(oblas_common_obj), str(oblas_lite_obj), "-o", str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)


def run_overlay_tests() -> None:
    for archive, platform in (("sunshine-nix.tar.gz", "linux-nix"), ("sunshine.tar.gz", "macos")):
        with tempfile.TemporaryDirectory(prefix=f"deskport-audio-overlay-{platform}-") as tmp:
            target = Path(tmp)
            with tarfile.open(ROOT / "host/vendor" / archive) as tf:
                tf.extractall(target, filter="data")
            if not (target / "src").exists():
                target = next(p for p in target.iterdir() if (p / "src").exists())
            subprocess.run(
                ["python3", str(ROOT / "scripts/apply-host-patches.py"), "--platform", platform, str(target)],
                check=True,
            )
            # Reapply audio silence overlay to verify idempotency.
            subprocess.run(
                ["python3", str(ROOT / "host/overlays/patch-host-audio-silence.py"), str(target)],
                check=True,
            )
            audio_h = (target / "src/audio.h").read_text()
            audio_cpp = (target / "src/audio.cpp").read_text()
            rtsp_cpp = (target / "src/rtsp.cpp").read_text()
            assert audio_h.count("bool deskport_silence_gate = false;") == 1
            assert rtsp_cpp.count("config.audio.deskport_silence_gate = true;") == 1
            assert audio_cpp.count('#include "deskport/common/audiogate.h"') == 1
            assert audio_cpp.count("deskport::AudioSilenceGate deskport_silence_gate(") == 1
            assert audio_cpp.count("deskport_silence_gate.admit(") == 1
            assert (target / "src/deskport/common/audiogate.h").is_file()
    print("PASS: patch-host-audio-silence overlay applied cleanly and idempotently on both pinned Sunshine revisions")


if __name__ == "__main__":
    run_cpp_and_rtpa_tests()
    run_overlay_tests()
