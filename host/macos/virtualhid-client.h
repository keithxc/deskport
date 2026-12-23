// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Host-side client for DeskPortVirtualHID.app. Spawns the signed CoreHID helper
// directly via posix_spawn so it inherits Sunshine's Accessibility TCC trust
// without extra prompts, exchanges binary frames over a UNIX socketpair, and
// routes DS4 output reports (rumble/lightbar) back to active gamepad slots.

#include "deskport-virtualhid-protocol.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <ApplicationServices/ApplicationServices.h>
#include <CoreFoundation/CoreFoundation.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace deskport::virtual_hid {

inline std::string displayUuidString(CGDirectDisplayID display_id) {
  if (!display_id) {
    return {};
  }
  const CFUUIDRef uuid = CGDisplayCreateUUIDFromDisplayID(display_id);
  if (!uuid) {
    return {};
  }
  const CFStringRef cf_str = CFUUIDCreateString(kCFAllocatorDefault, uuid);
  CFRelease(uuid);
  if (!cf_str) {
    return {};
  }
  char buffer[128] {};
  std::string result;
  if (CFStringGetCString(cf_str, buffer, sizeof(buffer), kCFStringEncodingUTF8)) {
    result = buffer;
  }
  CFRelease(cf_str);
  return result;
}

class Client {
public:
  using GamepadOutputHandler = std::function<void(const std::vector<std::uint8_t> &)>;

  static Client &get() {
    static Client instance;
    return instance;
  }

  // Non-spawning availability check safe for RTSP DESCRIBE capability queries.
  static bool isAvailable() {
    const char *env = std::getenv("DESKPORT_VIRTUAL_HID");
    if (env && std::string_view(env) == "0") {
      return false;
    }
    const std::string path = resolveHelperPath();
    return !path.empty() && ::access(path.c_str(), X_OK) == 0;
  }

  static std::string resolveHelperPath() {
    if (const char *override_path = std::getenv("DESKPORT_VIRTUAL_HID_HELPER");
        override_path && *override_path) {
      return std::string(override_path);
    }
    char exe_path[PATH_MAX] {};
    std::uint32_t exe_len = sizeof(exe_path);
    if (_NSGetExecutablePath(exe_path, &exe_len) != 0) {
      return {};
    }
    char resolved[PATH_MAX] {};
    const char *base = ::realpath(exe_path, resolved) ? resolved : exe_path;
    std::string dir(base);
    // Strip executable name: .../Helpers/Sunshine.app/Contents/MacOS/Sunshine
    // -> .../Helpers/DeskPortVirtualHID.app/Contents/MacOS/DeskPortVirtualHID
    for (int up = 0; up < 4; ++up) {
      const auto slash = dir.find_last_of('/');
      if (slash == std::string::npos) {
        return {};
      }
      dir.resize(slash);
    }
    return dir + "/DeskPortVirtualHID.app/Contents/MacOS/DeskPortVirtualHID";
  }

  bool attachTouch(const std::string &display_uuid) {
    if (display_uuid.empty() || !isAvailable()) {
      return false;
    }
    std::lock_guard lock {write_mutex_};
    if (!ensureRunningLocked()) {
      return false;
    }
    if (attached_touch_uuid_ == display_uuid) {
      return true;
    }
    if (!sendLocked(MessageType::touchAttach, display_uuid.data(), display_uuid.size())) {
      return false;
    }
    attached_touch_uuid_ = display_uuid;
    return true;
  }

  bool sendTouchReport(const std::array<std::uint8_t, kTouchReportBytes> &report, bool allow_respawn = true) {
    std::lock_guard lock {write_mutex_};
    if (fd_ < 0 || attached_touch_uuid_.empty()) {
      return false;
    }
    if (sendRawLocked(MessageType::touchReport, report.data(), report.size())) {
      return true;
    }
    if (!allow_respawn) {
      return false;
    }
    // Helper died; attempt one respawn + touch re-attach before sending.
    const std::string uuid = attached_touch_uuid_;
    stopLocked();
    if (!spawnLocked()) {
      return false;
    }
    if (!sendRawLocked(MessageType::touchAttach, uuid.data(), uuid.size())) {
      return false;
    }
    attached_touch_uuid_ = uuid;
    reattachGamepadsLocked();
    return sendRawLocked(MessageType::touchReport, report.data(), report.size());
  }

  void detachTouch() {
    std::lock_guard lock {write_mutex_};
    attached_touch_uuid_.clear();
    if (fd_ >= 0) {
      static_cast<void>(sendRawLocked(MessageType::touchDetach, nullptr, 0));
    }
  }

  std::optional<std::uint8_t> allocateGamepadSlot() {
    if (!isAvailable()) {
      return std::nullopt;
    }
    std::lock_guard lock {write_mutex_};
    std::optional<std::uint8_t> chosen;
    for (std::uint8_t slot = 0; slot < kMaxGamepads; ++slot) {
      if (!gamepad_slots_[slot]) {
        chosen = slot;
        break;
      }
    }
    if (!chosen) {
      return std::nullopt;
    }
    if (!ensureRunningLocked()) {
      return std::nullopt;
    }
    const std::uint8_t slot_byte = *chosen;
    if (!sendLocked(MessageType::gamepadAttach, &slot_byte, 1)) {
      return std::nullopt;
    }
    gamepad_slots_[slot_byte] = true;
    return chosen;
  }

  bool sendGamepadReport(std::uint8_t slot, const std::uint8_t *report, std::size_t size, bool allow_respawn = true) {
    if (slot >= kMaxGamepads || !report || size != kDualShock4InputReportBytes) {
      return false;
    }
    std::array<std::uint8_t, 1 + kDualShock4InputReportBytes> payload {};
    payload[0] = slot;
    std::memcpy(payload.data() + 1, report, size);

    std::lock_guard lock {write_mutex_};
    if (!gamepad_slots_[slot]) {
      return false;
    }
    if (fd_ >= 0 && sendRawLocked(MessageType::gamepadReport, payload.data(), payload.size())) {
      return true;
    }
    if (!allow_respawn) {
      return false;
    }
    stopLocked();
    if (!spawnLocked()) {
      return false;
    }
    if (!attached_touch_uuid_.empty()) {
      static_cast<void>(sendRawLocked(MessageType::touchAttach, attached_touch_uuid_.data(), attached_touch_uuid_.size()));
    }
    reattachGamepadsLocked();
    return sendRawLocked(MessageType::gamepadReport, payload.data(), payload.size());
  }

  void releaseGamepadSlot(std::uint8_t slot) {
    if (slot >= kMaxGamepads) {
      return;
    }
    {
      std::lock_guard cb_lock {callback_mutex_};
      gamepad_callbacks_[slot] = nullptr;
    }
    std::lock_guard lock {write_mutex_};
    if (!gamepad_slots_[slot]) {
      return;
    }
    gamepad_slots_[slot] = false;
    if (fd_ >= 0) {
      static_cast<void>(sendRawLocked(MessageType::gamepadDetach, &slot, 1));
    }
  }

  void setGamepadOutputHandler(std::uint8_t slot, GamepadOutputHandler handler) {
    if (slot >= kMaxGamepads) {
      return;
    }
    std::lock_guard lock {callback_mutex_};
    gamepad_callbacks_[slot] = std::move(handler);
  }

  ~Client() {
    std::lock_guard lock {write_mutex_};
    stopLocked();
  }

private:
  Client() = default;
  Client(const Client &) = delete;
  Client &operator=(const Client &) = delete;

  bool ensureRunningLocked() {
    if (fd_ >= 0) {
      return true;
    }
    return spawnLocked();
  }

  void reattachGamepadsLocked() {
    for (std::uint8_t slot = 0; slot < kMaxGamepads; ++slot) {
      if (gamepad_slots_[slot]) {
        static_cast<void>(sendRawLocked(MessageType::gamepadAttach, &slot, 1));
      }
    }
  }

  bool writeAllLocked(const std::vector<std::uint8_t> &bytes) {
    std::size_t done = 0;
    while (fd_ >= 0 && done < bytes.size()) {
      pollfd ready {fd_, POLLOUT, 0};
      if (::poll(&ready, 1, 100) <= 0) {
        return false;
      }
      const ssize_t written = ::write(fd_, bytes.data() + done, bytes.size() - done);
      if (written < 0) {
        if (errno == EINTR || errno == EAGAIN) {
          continue;
        }
        return false;
      }
      done += static_cast<std::size_t>(written);
    }
    return done == bytes.size();
  }

  bool sendRawLocked(MessageType type, const void *data, std::size_t size) {
    const auto framed = frameMessage(type, data, size);
    return !framed.empty() && writeAllLocked(framed);
  }

  bool sendLocked(MessageType type, const void *data, std::size_t size) {
    if (fd_ >= 0 && sendRawLocked(type, data, size)) {
      return true;
    }
    stopLocked();
    if (!spawnLocked()) {
      return false;
    }
    if (type != MessageType::touchAttach && !attached_touch_uuid_.empty()) {
      static_cast<void>(sendRawLocked(MessageType::touchAttach, attached_touch_uuid_.data(), attached_touch_uuid_.size()));
    }
    reattachGamepadsLocked();
    return sendRawLocked(type, data, size);
  }

  bool spawnLocked() {
    const auto now = std::chrono::steady_clock::now();
    if (last_spawn_ != std::chrono::steady_clock::time_point {} &&
        now - last_spawn_ < std::chrono::seconds(1)) {
      return false;
    }
    last_spawn_ = now;

    const std::string helper = resolveHelperPath();
    if (helper.empty() || ::access(helper.c_str(), X_OK) != 0) {
      return false;
    }

    int pair[2] {-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) {
      return false;
    }
    ::fcntl(pair[0], F_SETFD, FD_CLOEXEC);
    int no_sigpipe = 1;
    ::setsockopt(pair[0], SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attrs;
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_init(&attrs);
    posix_spawnattr_setflags(&attrs, POSIX_SPAWN_CLOEXEC_DEFAULT);
    for (int stdio_fd = 0; stdio_fd < 3; ++stdio_fd) {
      posix_spawn_file_actions_addinherit_np(&actions, stdio_fd);
    }
    posix_spawn_file_actions_adddup2(&actions, pair[1], 3);

    std::string exe = helper;
    std::string flag = "--fd";
    std::string fd_arg = "3";
    std::vector<char *> argv {exe.data(), flag.data(), fd_arg.data(), nullptr};

    pid_t child = -1;
    const int status = ::posix_spawn(&child, helper.c_str(), &actions, &attrs, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attrs);
    ::close(pair[1]);

    if (status != 0) {
      ::close(pair[0]);
      std::fprintf(stderr, "DeskPortVirtualHID: posix_spawn failed (errno=%d)\n", status);
      return false;
    }

    fd_ = pair[0];
    pid_ = child;
    const int read_fd = fd_;
    std::fprintf(stderr, "DeskPortVirtualHID: started pid=%d\n", static_cast<int>(pid_));

    reader_thread_ = std::thread([this, read_fd]() {
      readLoop(read_fd);
    });
    return true;
  }

  void stopLocked() {
    const int old_fd = fd_;
    fd_ = -1;
    if (old_fd >= 0) {
      ::shutdown(old_fd, SHUT_RDWR);
      ::close(old_fd);
    }
    if (reader_thread_.joinable() && reader_thread_.get_id() != std::this_thread::get_id()) {
      reader_thread_.join();
    }
    if (pid_ > 0) {
      ::kill(pid_, SIGTERM);
      int status = 0;
      bool exited = false;
      for (int i = 0; i < 20; ++i) {
        if (::waitpid(pid_, &status, WNOHANG) == pid_) {
          exited = true;
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      if (!exited) {
        ::kill(pid_, SIGKILL);
        ::waitpid(pid_, &status, 0);
      }
      pid_ = -1;
    }
    attached_touch_uuid_.clear();
  }

  void readLoop(int read_fd) {
    FrameReader reader;
    std::array<std::uint8_t, 1024> buf {};
    for (;;) {
      const ssize_t received = ::read(read_fd, buf.data(), buf.size());
      if (received < 0 && errno == EINTR) {
        continue;
      }
      if (received <= 0) {
        break;
      }
      reader.feed(buf.data(), static_cast<std::size_t>(received));
      while (auto msg = reader.next()) {
        if (msg->first == MessageType::gamepadOutput && msg->second.size() > 1) {
          const std::uint8_t slot = msg->second[0];
          if (slot < kMaxGamepads) {
            std::vector<std::uint8_t> report(msg->second.begin() + 1, msg->second.end());
            GamepadOutputHandler handler;
            {
              std::lock_guard lock {callback_mutex_};
              handler = gamepad_callbacks_[slot];
            }
            if (handler) {
              handler(report);
            }
          }
        }
      }
      if (reader.broken()) {
        break;
      }
    }
  }

  std::mutex write_mutex_;
  std::mutex callback_mutex_;
  int fd_ = -1;
  pid_t pid_ = -1;
  std::thread reader_thread_;
  std::chrono::steady_clock::time_point last_spawn_ {};
  std::string attached_touch_uuid_;
  std::array<bool, kMaxGamepads> gamepad_slots_ {};
  std::array<GamepadOutputHandler, kMaxGamepads> gamepad_callbacks_ {};
};

}  // namespace deskport::virtual_hid
