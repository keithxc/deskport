# DeskPort 2.9.4

Desktop release for macOS Apple Silicon, Windows x64 and Linux x86_64.
This release introduces the cross-platform terminal remote desktop CLI
(`deskport key` / `deskport connect`) with zero-install launchers, major HTTPS
Browser Access improvements (clipboard, live quality switching, non-disruptive
drawers, Tailscale zero-code fixes and top-center popover notifications),
Linux KWin 6.8 virtual-display compatibility hardening, and macOS Homebrew Cask
distribution. The changes below cover the public desktop source from v2.9.3
through the v2.9.4 release commit.

## Changes since 2.9.3

- **Cross-platform terminal remote desktop CLI & zero-install launchers**
  (`745c7d40`, `082f6e8d`, `ae9d0d3d`).
  - Run `deskport key` on any macOS, Linux, or Windows host (locally or over SSH)
    to mint a single-use, five-minute connect key, then connect from another
    machine with `deskport connect dpk1.<KEY>` (or `--window` for a native GUI
    window).
  - Auto-selects Kitty Graphics POSIX shared memory, Kitty Graphics compressed
    direct transfer, Sixel, or 24-bit Unicode half-blocks; forwards pixel-accurate
    SGR mouse and Kitty/VT keyboard input (with clean button/key release on exit
    or focus loss); plays Opus audio unless muted; and dynamically resizes the
    remote virtual display with the terminal.
  - Adds `--data-saver` and live `Ctrl+] s` toggling for DeskPort's 8 fps
    low-bandwidth profile, local `Ctrl+] b` status-bar toggling without stream
    teardown, cancellable resize/reconnect transitions (`Ctrl+] q` /
    `Ctrl+] Ctrl+]`), per-attempt fresh `NvHTTP` instances to prevent Qt6/macOS
    TLS reuse failures after HTTP 503 retries, and redirected-stderr TTY trust
    prompt formatting.
  - Bundles the Windows console shim (`bin\deskport.exe`) in both Setup and
    portable ZIP packages, and provides SHA-256-verified zero-install launchers
    (`connect.sh` for macOS/Linux and `connect.ps1` for Windows PowerShell).
- **HTTPS Browser Access usability, clipboard, live quality & Tailscale fixes**
  (`082f6e8d`, `dce87233`, `ae9d0d3d`).
  - Adds same-port `http://` -> `https://` `308` redirect for permitted hosts,
    RFC 1952 `gzip` static assets, `/manifest.webmanifest` standalone install
    support, low-latency WebRTC receiver hints (`playoutDelayHint` /
    `jitterBufferTarget`), a 2 MiB video buffer with 1024-packet NACK responder,
    connected-epoch audio timestamp resync, and live Mbps/RTT telemetry.
  - Adds explicit bidirectional text clipboard (`GET`/`POST /api/session/clipboard`,
    128 KiB UTF-8 limit, active owner only), in-session live quality switching
    (`POST /api/session/quality`) without dropping WebRTC/audio/input, URL
    one-click copy and multi-address LAN/Tailscale QR switching in `HostView.qml`
    (with 22-locale catalog updates pinned in `deskport-core` `93e78be`).
  - Fixes Windows Tailscale HTTPS listener binding and macOS browser live-resize
    / drawer session drops, adds per-frame pointer coalescing, fullscreen
    `navigator.keyboard.lock()`, sticky modifier toggles, and moves session
    toast notifications to a top-center manual popover region with dismiss
    button, `ariaNotify`, focus-pause auto-dismiss, and focus restoration.
- **Linux KWin 6.8 virtual-display fallback** (`ae9d0d3d`).
  `host/linux/display-helper.cpp` binds `kde_output_management_v2` up to the
  generated protocol version and falls back to replacing the owned
  `Virtual-DeskPort` output when newer KWin releases reject `set_custom_modes`.
- **macOS Homebrew Cask distribution** (`98961730`).
  Documents installation via `brew install --cask keithxc/tap/deskport`
  (installing both `DeskPort.app` and the `deskport` CLI) across the READMEs
  and [macOS packaging guide](../MACOS_PACKAGE.md).

## Desktop downloads

Choose a package from the [v2.9.4 release](https://github.com/keithxc/deskport/releases/tag/v2.9.4).

| Target | Downloads | Scope |
| --- | --- | --- |
| macOS arm64, macOS 26+ | DMG, ZIP, or `brew install --cask keithxc/tap/deskport` | Viewer, bundled host, CLI/TUI, Web access and native virtual display. Public distribution requires Developer ID signatures, Apple notarization, stapling and Gatekeeper verification. |
| Windows x64 | Setup and portable ZIP | Setup installs the viewer, bundled host, CLI/TUI (`bin\deskport.exe`), Web access and virtual display integration. The portable ZIP provides viewing and terminal connect. The application and installer are unsigned. |
| Linux x86_64 | DEB, RPM, Arch, AppImage and tar.gz | Viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime. |
| Linux x86_64 Flatpak | Flatpak bundle | Viewer only, Freedesktop Platform 25.08. |
| Nix | `nix run github:keithxc/deskport/v2.9.4` | Pinned-source Linux build. See [Nix installation](../LINUX_PACKAGES.md#nixos-and-nix). |
| Terminal zero-install | `connect.sh` / `connect.ps1` | Downloads and SHA-256-verifies the matching v2.9.4 release package on macOS arm64, Linux x86_64, or Windows x64. |

Fully quit the previous application before upgrading. Verify the exact package
with that release's `SHA256SUMS.txt`. See the
[Linux package guide](../LINUX_PACKAGES.md) for capture, desktop and input
requirements, [CLI & terminal connect docs](../CLI.md#terminal-remote-desktop-deskport-key-and-deskport-connect),
and [Browser access guide](../BROWSER_ACCESS.md).

The Android download remains **2.9.1 (71)** (`DeskPort-2.9.1-71.apk`) on the
[v2.9.1 release](https://github.com/keithxc/deskport/releases/tag/v2.9.1).

## Verification

The desktop source pins shared core `93e78be16d84ea291e668a5d0900060c73c55e60`.
For 2.9.4, match the package to its entry in `SHA256SUMS.txt` and the source
revision in `PROVENANCE.json`. Consult the matching `VERIFICATION.txt` and
`VERIFICATION-linux.txt` for the checks performed on that package.

The [PC support matrix](../PC_SUPPORT_MATRIX.md) records platform evidence by
source and package. End-to-end terminal rendering across third-party terminal
emulators, browser audio/IME/clipboard combinations, virtual-display transitions,
and GPU capture/decode behavior remain hardware- and environment-specific.
