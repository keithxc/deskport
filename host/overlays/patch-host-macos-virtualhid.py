#!/usr/bin/env python3
"""Wire macOS CoreHID touchscreen/gamepad helper and Quartz tablet pen into libvirtualhid."""
from pathlib import Path
import sys

root = Path(sys.argv[1])


def patch(relative: str, old: str, new: str, count: int = 1) -> None:
    path = root / relative
    source = path.read_text()
    if new in source:
        return
    if source.count(old) != count:
        raise SystemExit(f"macOS virtualhid anchor mismatch: {relative}: {old[:80]!r}")
    path.write_text(source.replace(old, new))


hid = "third-party/libvirtualhid/src/platform/macos/macos_backend.cpp"

patch(
    hid,
    '#include "core/backend.hpp"',
    '#include "core/backend.hpp"\n'
    '#include "deskport-virtualhid-client.h"\n'
    '#include <libvirtualhid/profiles.hpp>\n'
    '#include <libvirtualhid/report.hpp>',
)

macos_dir = Path(__file__).resolve().parents[1] / 'macos'
backend_classes = (macos_dir / 'virtualhid-touch-gamepad.h').read_text() + (macos_dir / 'virtualhid-pen.h').read_text()

old_backend = '''    class MacosBackend final: public Backend {
    public:
      MacosBackend() {
        capabilities_.backend_name = "macos-coregraphics";
        capabilities_.supports_keyboard = true;
        capabilities_.supports_mouse = true;
      }

      const BackendCapabilities &capabilities() const override {
        return capabilities_;
      }

      BackendGamepadCreationResult create_gamepad(DeviceId /*id*/, const CreateGamepadOptions & /*options*/) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS gamepad backend is not implemented"), nullptr};
      }

      BackendKeyboardCreationResult create_keyboard(DeviceId /*id*/, const CreateKeyboardOptions &options) override {
        if (options.profile.device_type != DeviceType::keyboard) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a keyboard"), nullptr};
        }
        if (!state_->keyboard_source) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS keyboard event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosKeyboard>(state_)};
      }

      BackendMouseCreationResult create_mouse(DeviceId /*id*/, const CreateMouseOptions &options) override {
        if (options.profile.device_type != DeviceType::mouse) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a mouse"), nullptr};
        }
        if (!state_->source || !state_->mouse_event) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS mouse event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosMouse>(state_)};
      }

      BackendTouchscreenCreationResult create_touchscreen(
        DeviceId /*id*/,
        const CreateTouchscreenOptions & /*options*/
      ) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS touchscreen backend is not implemented"), nullptr};
      }

      BackendTrackpadCreationResult create_trackpad(DeviceId /*id*/, const CreateTrackpadOptions & /*options*/) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS trackpad backend is not implemented"), nullptr};
      }

      BackendPenTabletCreationResult create_pen_tablet(
        DeviceId /*id*/,
        const CreatePenTabletOptions & /*options*/
      ) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS pen tablet backend is not implemented"), nullptr};
      }

    private:
      BackendCapabilities capabilities_;
      std::shared_ptr<MacosInputState> state_ {std::make_shared<MacosInputState>()};
    };'''

new_backend = backend_classes + '''
    class MacosBackend final: public Backend {
    public:
      MacosBackend() {
        capabilities_.backend_name = "macos-coregraphics";
        capabilities_.supports_keyboard = true;
        capabilities_.supports_mouse = true;
        capabilities_.supports_pen_tablet = true;
        if (deskport::virtual_hid::Client::isAvailable()) {
          capabilities_.backend_name = "macos-corehid";
          capabilities_.supports_virtual_hid = true;
          capabilities_.supports_touchscreen = true;
          capabilities_.supports_gamepad = true;
          capabilities_.supports_output_reports = true;
        }
      }

      const BackendCapabilities &capabilities() const override {
        return capabilities_;
      }

      BackendGamepadCreationResult create_gamepad(DeviceId /*id*/, const CreateGamepadOptions &options) override {
        if (options.profile.device_type != DeviceType::gamepad) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a gamepad"), nullptr};
        }
        if (!deskport::virtual_hid::Client::isAvailable()) {
          return {OperationStatus::failure(ErrorCode::backend_unavailable, "macOS virtual HID helper is unavailable"), nullptr};
        }
        const auto slot = deskport::virtual_hid::Client::get().allocateGamepadSlot();
        if (!slot) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "allocate macOS virtual gamepad slot"), nullptr};
        }
        auto effective = profiles::dualshock4_usb();
        effective.product_id = 0x09CC;
        effective.name = options.profile.name;
        return {
          OperationStatus::success(),
          std::make_unique<MacosGamepad>(effective, *slot),
          effective
        };
      }

      BackendKeyboardCreationResult create_keyboard(DeviceId /*id*/, const CreateKeyboardOptions &options) override {
        if (options.profile.device_type != DeviceType::keyboard) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a keyboard"), nullptr};
        }
        if (!state_->keyboard_source) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS keyboard event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosKeyboard>(state_)};
      }

      BackendMouseCreationResult create_mouse(DeviceId /*id*/, const CreateMouseOptions &options) override {
        if (options.profile.device_type != DeviceType::mouse) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a mouse"), nullptr};
        }
        if (!state_->source || !state_->mouse_event) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS mouse event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosMouse>(state_)};
      }

      BackendTouchscreenCreationResult create_touchscreen(
        DeviceId /*id*/,
        const CreateTouchscreenOptions &options
      ) override {
        if (options.profile.device_type != DeviceType::touchscreen) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a touchscreen"), nullptr};
        }
        if (!deskport::virtual_hid::Client::isAvailable()) {
          return {OperationStatus::failure(ErrorCode::backend_unavailable, "macOS virtual HID helper is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosTouchscreen>(state_)};
      }

      BackendTrackpadCreationResult create_trackpad(DeviceId /*id*/, const CreateTrackpadOptions & /*options*/) override {
        return {OperationStatus::failure(ErrorCode::unsupported_profile, "macOS trackpad backend is not implemented"), nullptr};
      }

      BackendPenTabletCreationResult create_pen_tablet(
        DeviceId /*id*/,
        const CreatePenTabletOptions &options
      ) override {
        if (options.profile.device_type != DeviceType::pen_tablet) {
          return {OperationStatus::failure(ErrorCode::unsupported_profile, "device profile is not a pen tablet"), nullptr};
        }
        if (!state_->source) {
          return {OperationStatus::failure(ErrorCode::backend_failure, "macOS event source is unavailable"), nullptr};
        }

        return {OperationStatus::success(), std::make_unique<MacosPenTablet>(state_)};
      }

    private:
      BackendCapabilities capabilities_;
      std::shared_ptr<MacosInputState> state_ {std::make_shared<MacosInputState>()};
    };'''

# Normalize CRLF before patching macos_backend.cpp if vendored file uses CRLF.
hid_path = root / hid
hid_text = hid_path.read_text()
if "\r\n" in hid_text:
    hid_text = hid_text.replace("\r\n", "\n")
    hid_path.write_text(hid_text)

patch(hid, old_backend, new_backend)

# Gate platform_caps::pen_touch on supports_touchscreen so unsigned builds
# without DeskPortVirtualHID.app do not advertise native touch and drop packets.
# Also advertise platform_caps::controller_touch whenever supports_gamepad is true
# because MacosBackend always exposes DualShock 4 over CoreHID regardless of the
# default gamepad config string.
input_cpp = root / "src/platform/macos/input.cpp"
input_text = input_cpp.read_text()
if "\r\n" in input_text:
    input_cpp.write_text(input_text.replace("\r\n", "\n"))

patch(
    "src/platform/macos/input.cpp",
    "if (capabilities.supports_gamepad && virtualhid::configured_gamepad_supports_controller_extensions()) {",
    "if (capabilities.supports_gamepad) {",
)
patch(
    "src/platform/macos/input.cpp",
    "if (config::input.native_pen_touch && (capabilities.supports_touchscreen || capabilities.supports_pen_tablet)) {",
    "if (config::input.native_pen_touch && capabilities.supports_touchscreen) {",
)

# Upstream Sunshine's input_t aggregate initializer in src/config.cpp omits
# key_rightalt_to_key_win (field 6 in src/config.h), shifting every later bool
# and zero-initializing native_pen_touch to false by default.
config_cpp = root / "src/config.cpp"
if config_cpp.exists():
    config_text = config_cpp.read_text()
    if "\r\n" in config_text:
        config_cpp.write_text(config_text.replace("\r\n", "\n"))
    patch(
        "src/config.cpp",
        "    true,  // keyboard enabled\n"
        "    true,  // mouse enabled\n"
        "    true,  // controller enabled\n"
        "    true,  // always send scancodes\n"
        "    true,  // high resolution scrolling\n"
        "    true,  // native pen/touch support\n",
        "    true,  // keyboard enabled\n"
        "    false,  // map right alt to win\n"
        "    true,  // mouse enabled\n"
        "    true,  // controller enabled\n"
        "    true,  // always send scancodes\n"
        "    true,  // high resolution scrolling\n"
        "    true,  // native pen/touch support\n",
    )
