// SPDX-License-Identifier: GPL-3.0-or-later
// Embedded into libvirtualhid macos_backend.cpp by host/overlays/patch-host-macos-virtualhid.py.
    inline std::optional<CGDirectDisplayID> resolve_target_display(const std::shared_ptr<MacosInputState> &state) {
      if (const auto *path = std::getenv("DESKPORT_CAPTURE_DISPLAY_FILE")) {
        std::ifstream target(path);
        std::uint64_t ident = 0;
        if (!(target >> ident) || !ident || ident > UINT32_MAX ||
            !CGDisplayIsActive(static_cast<CGDirectDisplayID>(ident))) {
          return std::nullopt;
        }
        int width = 0, height = 0, scale = 0;
        if (!dp_admitted_display_mode(static_cast<CGDirectDisplayID>(ident), &width, &height, &scale)) {
          return std::nullopt;
        }
        return static_cast<CGDirectDisplayID>(ident);
      }
      if (!state) {
        return std::nullopt;
      }
      return state->display;
    }

    /**
     * @brief Backend touchscreen backed by the signed DeskPortVirtualHID CoreHID helper.
     */
    class MacosTouchscreen final: public BackendTouchscreen {
    public:
      explicit MacosTouchscreen(std::shared_ptr<MacosInputState> state):
          state_ {std::move(state)},
          epoch_ {std::chrono::steady_clock::now()} {
        std::lock_guard lock {mutex_};
        static_cast<void>(ensure_attached_locked());
      }

      ~MacosTouchscreen() override {
        static_cast<void>(close());
      }

      OperationStatus place_contact(const TouchContact &contact) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS touchscreen is closed");
        }
        if (!ensure_attached_locked()) {
          return OperationStatus::failure(ErrorCode::backend_failure, "macOS virtual touchscreen display is unavailable");
        }

        deskport::virtual_hid::TouchSlotUpdate update;
        update.client_id = contact.id;
        update.x = contact.x;
        update.y = contact.y;
        update.contact_width = contact.contact_major_axis;
        update.contact_height = contact.contact_minor_axis;
        update.viewport_width = contact.viewport.width;
        update.viewport_height = contact.viewport.height;
        update.touching = contact.touching;

        const auto report = tracker_.place(update, scan_time_100us());
        if (!report) {
          return OperationStatus::success();
        }
        if (!deskport::virtual_hid::Client::get().sendTouchReport(*report)) {
          return OperationStatus::failure(ErrorCode::backend_failure, "send macOS virtual touch report");
        }
        return OperationStatus::success();
      }

      OperationStatus release_contact(std::int32_t contact_id, PointerTransition transition) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS touchscreen is closed");
        }
        const bool canceled = transition == PointerTransition::cancel;
        const auto report = tracker_.release(contact_id, canceled, scan_time_100us());
        if (!report) {
          return OperationStatus::success();
        }
        if (!deskport::virtual_hid::Client::get().sendTouchReport(*report)) {
          return OperationStatus::failure(ErrorCode::backend_failure, "send macOS virtual touch release report");
        }
        return OperationStatus::success();
      }

      OperationStatus close() override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::success();
        }
        open_ = false;
        for (const auto &report : tracker_.cancelAll(scan_time_100us())) {
          static_cast<void>(deskport::virtual_hid::Client::get().sendTouchReport(report, false));
        }
        if (!attached_uuid_.empty()) {
          deskport::virtual_hid::Client::get().detachTouch();
          attached_uuid_.clear();
          attached_display_ = 0;
        }
        return OperationStatus::success();
      }

    private:
      std::uint16_t scan_time_100us() const {
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::steady_clock::now() - epoch_
        ).count();
        return static_cast<std::uint16_t>((static_cast<std::uint64_t>(elapsed) / 100U) & 0xFFFFU);
      }

      bool ensure_attached_locked() {
        const auto display = resolve_target_display(state_);
        if (!display) {
          return false;
        }
        if (*display == attached_display_ && !attached_uuid_.empty()) {
          return true;
        }
        const auto uuid = deskport::virtual_hid::displayUuidString(*display);
        if (uuid.empty()) {
          return false;
        }
        if (!attached_uuid_.empty()) {
          for (const auto &report : tracker_.cancelAll(scan_time_100us())) {
            static_cast<void>(deskport::virtual_hid::Client::get().sendTouchReport(report, false));
          }
        }
        if (!deskport::virtual_hid::Client::get().attachTouch(uuid)) {
          return false;
        }
        tracker_.clear();
        attached_display_ = *display;
        attached_uuid_ = uuid;
        return true;
      }

      std::shared_ptr<MacosInputState> state_;
      std::chrono::steady_clock::time_point epoch_;
      deskport::virtual_hid::TouchReportTracker tracker_;
      CGDirectDisplayID attached_display_ = 0;
      std::string attached_uuid_;
      std::mutex mutex_;
      bool open_ = true;
    };

    /**
     * @brief Backend DualShock 4 gamepad backed by the signed DeskPortVirtualHID CoreHID helper.
     */
    class MacosGamepad final: public BackendGamepad {
    public:
      MacosGamepad(DeviceProfile profile, std::uint8_t slot):
          profile_ {std::move(profile)},
          slot_ {slot},
          callback_state_ {std::make_shared<CallbackState>(profile_)} {
        auto cb_state = callback_state_;
        deskport::virtual_hid::Client::get().setGamepadOutputHandler(
          slot_,
          [cb_state = std::move(cb_state)](const std::vector<std::uint8_t> &raw_report) {
            OutputCallback cb;
            DeviceProfile profile;
            {
              std::lock_guard lock {cb_state->mutex};
              if (!cb_state->alive || !cb_state->callback) {
                return;
              }
              cb = cb_state->callback;
              profile = cb_state->profile;
            }
            for (const auto &output : reports::parse_output_reports(profile, raw_report)) {
              cb(output);
            }
          }
        );
      }

      ~MacosGamepad() override {
        static_cast<void>(close());
      }

      OperationStatus submit(const GamepadState &state, const std::vector<std::uint8_t> &report) override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::failure(ErrorCode::device_closed, "macOS gamepad is closed");
        }

        const std::vector<std::uint8_t> *payload = &report;
        std::vector<std::uint8_t> repacked;
        if (report.size() != deskport::virtual_hid::kDualShock4InputReportBytes || report[0] != 0x01U) {
          repacked = reports::pack_input_report(profile_, state);
          if (repacked.size() != deskport::virtual_hid::kDualShock4InputReportBytes) {
            return OperationStatus::failure(ErrorCode::backend_failure, "pack macOS DS4 gamepad report");
          }
          payload = &repacked;
        }

        if (!deskport::virtual_hid::Client::get().sendGamepadReport(slot_, payload->data(), payload->size())) {
          return OperationStatus::failure(ErrorCode::backend_failure, "send macOS virtual gamepad report");
        }
        return OperationStatus::success();
      }

      void set_output_callback(OutputCallback callback) override {
        std::lock_guard lock {callback_state_->mutex};
        callback_state_->callback = std::move(callback);
      }

      OperationStatus close() override {
        std::lock_guard lock {mutex_};
        if (!open_) {
          return OperationStatus::success();
        }
        open_ = false;
        {
          std::lock_guard cb_lock {callback_state_->mutex};
          callback_state_->alive = false;
          callback_state_->callback = nullptr;
        }
        const auto neutral = reports::pack_input_report(profile_, GamepadState {});
        if (neutral.size() == deskport::virtual_hid::kDualShock4InputReportBytes) {
          static_cast<void>(deskport::virtual_hid::Client::get().sendGamepadReport(slot_, neutral.data(), neutral.size(), false));
        }
        deskport::virtual_hid::Client::get().releaseGamepadSlot(slot_);
        return OperationStatus::success();
      }

    private:
      struct CallbackState {
        explicit CallbackState(DeviceProfile p): profile {std::move(p)} {}
        std::mutex mutex;
        OutputCallback callback;
        bool alive = true;
        DeviceProfile profile;
      };

      DeviceProfile profile_;
      std::uint8_t slot_ = 0;
      std::shared_ptr<CallbackState> callback_state_;
      std::mutex mutex_;
      bool open_ = true;
    };

