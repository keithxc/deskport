// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Binary IPC framing and HID report state helpers shared between the macOS
// libvirtualhid backend and the signed DeskPortVirtualHID helper bundle.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace deskport::virtual_hid {

constexpr std::size_t kHeaderBytes = 5;
constexpr std::size_t kMaxPayloadBytes = 4096;
constexpr std::size_t kMaxTouchContacts = 10;
// macOS WindowServer/BackBoard indexes its touch path table directly by HID
// Contact Identifier with MAX_PATH_COUNT = 30 (IDs >= 30 are dropped). Keep
// allocated IDs strictly below 30 while leaving headroom over 10 simultaneous
// contacts so rapid adjacent taps do not reuse the immediately preceding ID.
constexpr std::uint8_t kMaxHidContactId = 24;
static_assert(kMaxHidContactId >= kMaxTouchContacts && kMaxHidContactId < 30);
constexpr std::size_t kTouchSlotBytes = 10;
// Report ID (1) + 10 * finger slot (100) + contact count (1) + scan time (2).
constexpr std::size_t kTouchReportBytes = 1 + kMaxTouchContacts * kTouchSlotBytes + 1 + 2;
constexpr std::size_t kMaxGamepads = 4;
constexpr std::size_t kDualShock4InputReportBytes = 64;

enum class MessageType : std::uint8_t {
  // Host -> Helper
  touchAttach = 1,    // payload: UTF-8 displayUUID
  touchReport = 2,    // payload: 104-byte HID Input Report ID 0x01
  touchDetach = 3,    // payload: empty
  gamepadAttach = 4,  // payload: [slot: uint8_t]
  gamepadReport = 5,  // payload: [slot: uint8_t] + 64-byte DS4 USB Input Report ID 0x01
  gamepadDetach = 6,  // payload: [slot: uint8_t]
  // Helper -> Host
  gamepadOutput = 7,  // payload: [slot: uint8_t] + raw HID Output Report bytes (starting with Report ID)
};

inline bool validMessageType(std::uint8_t raw) {
  return raw >= static_cast<std::uint8_t>(MessageType::touchAttach) &&
         raw <= static_cast<std::uint8_t>(MessageType::gamepadOutput);
}

inline std::vector<std::uint8_t> frameMessage(MessageType type, const void *data, std::size_t size) {
  std::vector<std::uint8_t> out;
  if (size > kMaxPayloadBytes || (size > 0 && !data)) {
    return out;
  }
  out.reserve(kHeaderBytes + size);
  out.push_back(static_cast<std::uint8_t>(type));
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>((size >> (8 * i)) & 0xFFU));
  }
  if (size > 0) {
    const auto *bytes = static_cast<const std::uint8_t *>(data);
    out.insert(out.end(), bytes, bytes + size);
  }
  return out;
}

inline std::vector<std::uint8_t> frameMessage(MessageType type, std::string_view text) {
  return frameMessage(type, text.data(), text.size());
}

class FrameReader {
public:
  void feed(const std::uint8_t *data, std::size_t size) {
    if (!data || size == 0 || failed_) {
      return;
    }
    buffer_.insert(buffer_.end(), data, data + size);
  }

  bool broken() const {
    return failed_;
  }

  std::optional<std::pair<MessageType, std::vector<std::uint8_t>>> next() {
    if (failed_ || buffer_.size() - offset_ < kHeaderBytes) {
      return std::nullopt;
    }
    const std::uint8_t *head = buffer_.data() + offset_;
    const std::uint8_t raw_type = head[0];
    std::size_t payload_size = 0;
    for (int i = 0; i < 4; ++i) {
      payload_size |= static_cast<std::size_t>(head[1 + i]) << (8 * i);
    }
    if (!validMessageType(raw_type) || payload_size > kMaxPayloadBytes) {
      failed_ = true;
      return std::nullopt;
    }
    if (buffer_.size() - offset_ < kHeaderBytes + payload_size) {
      return std::nullopt;
    }
    std::vector<std::uint8_t> payload(head + kHeaderBytes, head + kHeaderBytes + payload_size);
    offset_ += kHeaderBytes + payload_size;
    if (offset_ == buffer_.size()) {
      buffer_.clear();
      offset_ = 0;
    } else if (offset_ > 4096) {
      buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(offset_));
      offset_ = 0;
    }
    return std::make_pair(static_cast<MessageType>(raw_type), std::move(payload));
  }

private:
  std::vector<std::uint8_t> buffer_;
  std::size_t offset_ = 0;
  bool failed_ = false;
};

struct TouchSlotUpdate {
  std::int32_t client_id = 0;
  float x = 0.0F;
  float y = 0.0F;
  float contact_width = 0.0F;
  float contact_height = 0.0F;
  std::int32_t viewport_width = 0;
  std::int32_t viewport_height = 0;
  bool touching = true;
};

// Tracks up to 10 simultaneous multi-touch contacts and encodes the 104-byte
// parallel-mode Digitizer Touch Screen HID Input Report (Report ID 0x01).
class TouchReportTracker {
public:
  static constexpr std::uint8_t kFlagTip = 0x01;
  static constexpr std::uint8_t kFlagInRange = 0x02;
  static constexpr std::uint8_t kFlagConfidence = 0x04;
  static constexpr std::uint16_t kDefaultContactSize = 80;

  std::optional<std::array<std::uint8_t, kTouchReportBytes>> place(
    const TouchSlotUpdate &update,
    std::uint16_t scan_time_100us
  ) {
    Slot *slot = findSlot(update.client_id);
    if (!slot) {
      slot = allocateSlot(update.client_id);
      if (!slot) {
        return std::nullopt;
      }
    }

    slot->x = toHidCoord(update.x);
    slot->y = toHidCoord(update.y);
    slot->width = toContactExtent(update.contact_width, update.viewport_width);
    slot->height = toContactExtent(update.contact_height, update.viewport_height);
    slot->touching = update.touching;

    return buildReport(scan_time_100us, nullptr, 0);
  }

  std::optional<std::array<std::uint8_t, kTouchReportBytes>> release(
    std::int32_t client_id,
    bool canceled,
    std::uint16_t scan_time_100us
  ) {
    Slot *slot = findSlot(client_id);
    if (!slot) {
      return std::nullopt;
    }

    const Slot released = *slot;
    slot->active = false;
    slot->client_id = 0;
    slot->touching = false;

    const std::uint8_t lift_flags = canceled ? 0x00U : kFlagConfidence;
    return buildReport(scan_time_100us, &released, lift_flags);
  }

  std::vector<std::array<std::uint8_t, kTouchReportBytes>> cancelAll(std::uint16_t scan_time_100us) {
    std::vector<std::array<std::uint8_t, kTouchReportBytes>> reports;
    std::array<std::int32_t, kMaxTouchContacts> ids {};
    std::size_t count = 0;
    for (const auto &slot : slots_) {
      if (slot.active) {
        ids[count++] = slot.client_id;
      }
    }
    if (count == 0) {
      return reports;
    }
    std::array<std::uint8_t, kTouchReportBytes> report {};
    report[0] = 0x01;
    std::size_t out_index = 0;
    for (auto &slot : slots_) {
      if (!slot.active) {
        continue;
      }
      writeFinger(report, out_index++, 0x00U, slot.hid_id, slot.x, slot.y, 0, 0);
      slot.active = false;
      slot.client_id = 0;
      slot.touching = false;
    }
    report[101] = static_cast<std::uint8_t>(out_index);
    report[102] = static_cast<std::uint8_t>(scan_time_100us & 0xFFU);
    report[103] = static_cast<std::uint8_t>((scan_time_100us >> 8U) & 0xFFU);
    reports.push_back(report);
    return reports;
  }

  std::size_t activeCount() const {
    std::size_t count = 0;
    for (const auto &slot : slots_) {
      if (slot.active) {
        ++count;
      }
    }
    return count;
  }

  void clear() {
    for (auto &slot : slots_) {
      slot = {};
    }
    next_hid_id_ = 1;
  }

private:
  struct Slot {
    bool active = false;
    std::int32_t client_id = 0;
    std::uint8_t hid_id = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint16_t width = kDefaultContactSize;
    std::uint16_t height = kDefaultContactSize;
    bool touching = false;
  };

  static std::uint16_t toHidCoord(float normalized) {
    if (!std::isfinite(normalized)) {
      return 0;
    }
    const float clamped = std::clamp(normalized, 0.0F, 1.0F);
    return static_cast<std::uint16_t>(std::lround(clamped * 32767.0F));
  }

  static std::uint16_t toContactExtent(float axis_pixels, std::int32_t viewport_extent) {
    if (!std::isfinite(axis_pixels) || axis_pixels <= 0.0F) {
      return kDefaultContactSize;
    }
    if (viewport_extent > 0) {
      const float ratio = std::clamp(axis_pixels / static_cast<float>(viewport_extent), 0.002F, 0.25F);
      return static_cast<std::uint16_t>(std::clamp<long>(std::lround(ratio * 1023.0F), 1, 1023));
    }
    return static_cast<std::uint16_t>(std::clamp<long>(std::lround(axis_pixels), 1, 1023));
  }

  static void writeFinger(
    std::array<std::uint8_t, kTouchReportBytes> &report,
    std::size_t index,
    std::uint8_t flags,
    std::uint8_t hid_id,
    std::uint16_t x,
    std::uint16_t y,
    std::uint16_t width,
    std::uint16_t height
  ) {
    const std::size_t off = 1 + index * kTouchSlotBytes;
    report[off + 0] = flags;
    report[off + 1] = hid_id;
    report[off + 2] = static_cast<std::uint8_t>(x & 0xFFU);
    report[off + 3] = static_cast<std::uint8_t>((x >> 8U) & 0xFFU);
    report[off + 4] = static_cast<std::uint8_t>(y & 0xFFU);
    report[off + 5] = static_cast<std::uint8_t>((y >> 8U) & 0xFFU);
    report[off + 6] = static_cast<std::uint8_t>(width & 0xFFU);
    report[off + 7] = static_cast<std::uint8_t>((width >> 8U) & 0xFFU);
    report[off + 8] = static_cast<std::uint8_t>(height & 0xFFU);
    report[off + 9] = static_cast<std::uint8_t>((height >> 8U) & 0xFFU);
  }

  std::array<std::uint8_t, kTouchReportBytes> buildReport(
    std::uint16_t scan_time_100us,
    const Slot *lifting_slot,
    std::uint8_t lift_flags
  ) const {
    std::array<std::uint8_t, kTouchReportBytes> report {};
    report[0] = 0x01;
    std::size_t out_index = 0;
    for (const auto &slot : slots_) {
      if (!slot.active || out_index >= kMaxTouchContacts) {
        continue;
      }
      const std::uint8_t flags = slot.touching
        ? static_cast<std::uint8_t>(kFlagTip | kFlagInRange | kFlagConfidence)
        : static_cast<std::uint8_t>(kFlagInRange | kFlagConfidence);
      writeFinger(report, out_index++, flags, slot.hid_id, slot.x, slot.y, slot.width, slot.height);
    }
    if (lifting_slot && out_index < kMaxTouchContacts) {
      writeFinger(report, out_index++, lift_flags, lifting_slot->hid_id, lifting_slot->x, lifting_slot->y, 0, 0);
    }
    report[101] = static_cast<std::uint8_t>(out_index);
    report[102] = static_cast<std::uint8_t>(scan_time_100us & 0xFFU);
    report[103] = static_cast<std::uint8_t>((scan_time_100us >> 8U) & 0xFFU);
    return report;
  }

  Slot *findSlot(std::int32_t client_id) {
    for (auto &slot : slots_) {
      if (slot.active && slot.client_id == client_id) {
        return &slot;
      }
    }
    return nullptr;
  }

  bool hidIdInUse(std::uint8_t candidate) const {
    for (const auto &slot : slots_) {
      if (slot.active && slot.hid_id == candidate) {
        return true;
      }
    }
    return false;
  }

  Slot *allocateSlot(std::int32_t client_id) {
    for (auto &slot : slots_) {
      if (!slot.active) {
        std::uint8_t id = next_hid_id_;
        for (int tries = 0; tries < static_cast<int>(kMaxHidContactId); ++tries) {
          if (id == 0 || id > kMaxHidContactId) {
            id = 1;
          }
          if (!hidIdInUse(id)) {
            break;
          }
          ++id;
        }
        next_hid_id_ = (id >= kMaxHidContactId) ? 1 : static_cast<std::uint8_t>(id + 1);
        slot.active = true;
        slot.client_id = client_id;
        slot.hid_id = id;
        return &slot;
      }
    }
    return nullptr;
  }

  std::array<Slot, kMaxTouchContacts> slots_ {};
  std::uint8_t next_hid_id_ = 1;
};

}  // namespace deskport::virtual_hid
