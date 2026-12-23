// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace deskport {

// Silence suppression for remote desktop audio.
//
// Sunshine encodes fixed-size CBR Opus frames (5 ms or 10 ms) and pairs every
// four data packets with two Reed-Solomon FEC parity shards (300 UDP packets/s
// at 5 ms). On a quiet desktop that wastes >100 MB/hour over cellular links.
//
// Stopping emission cleanly on a 4-packet FEC block boundary (without skipping
// RTP sequence numbers) preserves full compatibility with moonlight-common-c's
// RtpAudioQueue and AudioStream across PC and mobile clients:
//  1. PrimeInitial emits 1 FEC block (4 packets) so AudioStream sets
//     receivedDataFromPeer = true.
//  2. PrimeGap pauses for kAudioPrimeGapMs (> UDP_RECV_POLL_TIMEOUT_MS = 100 ms)
//     while silent so AudioStream clears its initial 500 ms packetsToDrop resync
//     window immediately instead of swallowing the first real sound later.
//  3. PrimeSync emits 2 FEC blocks (8 packets): block 1 locks RtpAudioQueue's
//     base sequence number and block 2 completes synchronization
//     (synchronizing = false), leaving the queue ready for the next sequence
//     number on a 4-packet boundary.
//  4. After active audio goes quiet, kAudioHangoverMs of real silent frames
//     drains reverb and Opus encoder state before stopping on a 4-packet
//     boundary. The first non-silent frame wakes transmission immediately with
//     zero dropped samples and contiguous RTP sequence numbers.
constexpr float kAudioSilenceThreshold = 2.5e-4f;  // ~ -72 dBFS (above 16-bit dither)
constexpr int kAudioFecDataShards = 4;             // Matches RTPA_DATA_SHARDS
constexpr int kAudioHangoverMs = 400;              // Reverb/Opus decay tail before sleep
constexpr int kAudioPrimeGapMs = 250;              // > 2x UDP_RECV_POLL_TIMEOUT_MS (100 ms)
constexpr int kAudioPrimeSyncBlocks = 2;           // 1 block to align + 1 block to exit synchronizing
constexpr int kAudioInitialSyncMs = 600;           // > 500 ms packetsToDrop + 2 sync blocks if started active

inline bool audioFrameHasSignal(const float *samples, std::size_t count,
                                float threshold = kAudioSilenceThreshold) {
  if (!samples || count == 0) return false;
  for (std::size_t i = 0; i < count; ++i) {
    const float v = samples[i];
    if (std::isfinite(v) && std::fabs(v) > threshold) return true;
  }
  return false;
}

class AudioSilenceGate {
public:
  enum class Phase {
    PrimeInitial,
    PrimeGap,
    PrimeSync,
    Active,
    Suppressed,
  };

  explicit AudioSilenceGate(int packetDurationMs = 5,
                            float threshold = kAudioSilenceThreshold)
      : packetMs_(packetDurationMs > 0 ? packetDurationMs : 5),
        threshold_(threshold) {}

  bool admit(const float *samples, std::size_t count, bool enabled) {
    const bool signal = audioFrameHasSignal(samples, count, threshold_);

    switch (phase_) {
      case Phase::PrimeInitial:
        ++emitted_;
        if (signal) activeInInitial_ = true;
        if (emitted_ >= std::uint64_t(kAudioFecDataShards)) {
          if (!enabled || activeInInitial_) {
            phase_ = Phase::Active;
            silentMs_ = 0;
          } else {
            phase_ = Phase::PrimeGap;
            gapMs_ = 0;
          }
        }
        return true;

      case Phase::PrimeGap:
        if (!enabled || signal) {
          phase_ = Phase::Active;
          silentMs_ = 0;
          ++emitted_;
          return true;
        }
        gapMs_ += packetMs_;
        if (gapMs_ <= kAudioPrimeGapMs) {
          ++suppressed_;
          return false;
        }
        phase_ = Phase::PrimeSync;
        syncRemaining_ = kAudioPrimeSyncBlocks * kAudioFecDataShards;
        [[fallthrough]];

      case Phase::PrimeSync:
        if (!enabled || signal) {
          phase_ = Phase::Active;
          silentMs_ = 0;
          ++emitted_;
          return true;
        }
        ++emitted_;
        if (--syncRemaining_ <= 0) {
          clientSynced_ = true;
          phase_ = Phase::Suppressed;
        }
        return true;

      case Phase::Active: {
        if (!enabled || signal) {
          silentMs_ = 0;
          ++emitted_;
          if (!clientSynced_ && emitted_ * std::uint64_t(packetMs_) >= std::uint64_t(kAudioInitialSyncMs)) {
            clientSynced_ = true;
          }
          return true;
        }
        silentMs_ += packetMs_;
        const bool synced = clientSynced_ ||
            emitted_ * std::uint64_t(packetMs_) >= std::uint64_t(kAudioInitialSyncMs);
        if (synced) clientSynced_ = true;
        if (synced && silentMs_ >= kAudioHangoverMs &&
            (emitted_ % std::uint64_t(kAudioFecDataShards)) == 0) {
          phase_ = Phase::Suppressed;
          ++suppressed_;
          return false;
        }
        ++emitted_;
        return true;
      }

      case Phase::Suppressed:
        if (!enabled || signal) {
          silentMs_ = 0;
          phase_ = Phase::Active;
          ++emitted_;
          return true;
        }
        ++suppressed_;
        return false;
    }

    ++emitted_;
    return true;
  }

  Phase phase() const { return phase_; }
  std::uint64_t emittedPackets() const { return emitted_; }
  std::uint64_t suppressedPackets() const { return suppressed_; }
  bool clientSynced() const { return clientSynced_; }

private:
  int packetMs_ = 5;
  float threshold_ = kAudioSilenceThreshold;
  Phase phase_ = Phase::PrimeInitial;
  bool activeInInitial_ = false;
  bool clientSynced_ = false;
  int gapMs_ = 0;
  int syncRemaining_ = 0;
  int silentMs_ = 0;
  std::uint64_t emitted_ = 0;
  std::uint64_t suppressed_ = 0;
};

}  // namespace deskport
