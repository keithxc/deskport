# DeskPort 2.9.7

Desktop release for macOS Apple Silicon, Windows x64, Windows ARM64, Linux x86_64 and Linux ARM64 (`aarch64`).
This release adds built-in Tailscale networking (`TSNetKit`) with automatic system VPN coexistence and live route display,
optional client-driven remote window auto-maximization,
native macOS 27 CoreHID virtual multi-touch and DualShock 4 gamepad injection paired with Quartz tablet stylus support,
faster connect-to-first-frame handshake pipelining,
and refined Data Saver static sharpening, ambient micro-animation throttling, and silence-gated audio.
The changes below cover the public desktop source from v2.9.6 through the v2.9.7 release commit.

## Changes since 2.9.6

- **macOS CoreHID virtual multi-touch / gamepad helper & Quartz tablet pen** (`e74d7d8b`).
  - Bundles `DeskPortVirtualHID.app` (CoreHID `HIDVirtualDevice`) for native macOS 27
    10-finger multi-touch bound to the active virtual display UUID and up to four
    virtual DualShock 4 gamepads with rumble and lightbar feedback.
  - Adds a Quartz `CGEvent` tablet stylus backend supporting proximity, pressure,
    tilt, eraser and barrel buttons, with automatic provisioning profile matching,
    Developer ID signing, and bundle validation.
- **Built-in Tailscale (`TSNetKit`) & live route display** (`aa31ce3d`, `43cfb9e5`, `876632d8`).
  - Integrates embedded Tailscale (`TSNetKit`) with automatic system VPN auto-yield,
    live P2P/DERP route display, a polished desktop settings dialog, and full
    22-locale UI translations.
- **Faster connect-to-first-frame handshake pipelining** (`19c3e17e`, `21314443`, `a7b7f1b4`).
  - Adds shell snapshot reuse, 1-RTT control negotiation, pipelined RTSP setup,
    and event-driven display wakeup to cut desktop connect-to-first-frame latency.
- **Data Saver sharpening, ambient throttling & silence-gated audio**
  (`b6a6a106`, `00e99cb4`, `7c683e7d`, `b44dd63e`, `a3ba7a54`, `0560e796`).
  - Preserves native HiDPI sharpness and bounds recovery IDR QP in desktop Data Saver,
    throttles idle 2 fps ambient micro-animations (including GPU-composited windows)
    and unpads tail video packets, and adds host-side FEC-aligned audio silence gating
    so `remoteAudio` stays active for seamless Standard ↔ Data Saver switching.
- **Optional client-driven remote window auto-maximization & macOS safety**
  (`97a92ef8`, `22bab92b`, `a4cd712f`).
  - Supports optional client-requested auto-maximization of open and newly created
    windows on macOS and Windows hosts, hardens macOS workspace observer lifetimes,
    and updates pinned `deskport-core` to `ed4a79b466c1934c259f063f16ed913d00686200`.

## Desktop downloads

Choose a package from the [v2.9.7 release](https://github.com/keithxc/deskport/releases/tag/v2.9.7).

| Target | Downloads | Scope |
| --- | --- | --- |
| macOS arm64, macOS 26+ | DMG or ZIP | Viewer, bundled host, CLI/TUI, Web access, native virtual display and VirtualHID helper. Public distribution requires Developer ID signatures, Apple notarization, stapling and Gatekeeper verification. |
| Windows x64 | Setup and portable ZIP | Setup installs the viewer, bundled host, CLI/TUI (`bin\deskport.exe`), Web access and virtual display integration. The portable ZIP provides viewing and terminal connect. The application and installer are unsigned. |
| Windows ARM64 | Setup and portable ZIP | Native ARM64 Windows package built and verified on Windows 11 ARM64. See `VERIFICATION.txt` for exact component scope. The application and installer are unsigned. |
| Linux x86_64 | DEB, RPM, Arch, AppImage and tar.gz | Viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime. |
| Linux ARM64 (`aarch64`) | DEB, RPM, Arch ARM, AppImage and tar.gz | Native ARM64 viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime (including `libGLESv2.so.2` and `ossl-modules/legacy.so`). See `VERIFICATION-linux-arm64.txt`. |
| Linux Flatpak (`x86_64` / `aarch64`) | Flatpak bundle | Viewer only, Freedesktop Platform 25.08. |
| Nix | `nix run github:keithxc/deskport/v2.9.7` | Pinned-source Linux build (`x86_64-linux` and `aarch64-linux`). See [Nix installation](../LINUX_PACKAGES.md#nixos-and-nix). |

Fully quit the previous application before upgrading. Verify the exact package
with that release's `SHA256SUMS.txt`. See the
[Linux package guide](../LINUX_PACKAGES.md) for capture, desktop and input
requirements, [CLI & terminal connect docs](../CLI.md#terminal-remote-desktop-deskport-key-and-deskport-connect),
and [Browser access guide](../BROWSER_ACCESS.md).

## Verification

The desktop source pins shared core `ed4a79b466c1934c259f063f16ed913d00686200`.
For 2.9.7, match the package to its entry in `SHA256SUMS.txt` and the source
revision in `PROVENANCE.json`. Consult the matching `VERIFICATION.txt`, `VERIFICATION-linux.txt`, and
`VERIFICATION-linux-arm64.txt` for the checks performed on that package.

The [PC support matrix](../PC_SUPPORT_MATRIX.md) records platform evidence by
source and package. End-to-end terminal rendering across third-party terminal
emulators, browser audio/IME/clipboard combinations, virtual-display transitions,
and GPU capture/decode behavior remain hardware- and environment-specific.
