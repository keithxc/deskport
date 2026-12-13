# DeskPort 2.9.5

Desktop release for macOS Apple Silicon, Windows x64, Windows ARM64, Linux x86_64 and Linux ARM64 (`aarch64`).
This release introduces **three streaming modes** (Standard, Game, and 1x Data Saver)
with desktop system-tray mode switching, exclusive virtual display as the default
session policy, dramatically improved Data Saver scrolling speed and static-text
clarity, low-latency LAN and Game-mode pacing/audio improvements, SIMD Reed-Solomon
FEC, native PC multi-touch & stylus passthrough, **Windows ARM64** desktop packages,
and an expanded 15-chapter / 22-language offline manual. The changes below cover the
public desktop source from v2.9.4 through the v2.9.5 release commit.

## Changes since 2.9.4

- **Three streaming modes (Standard, Game, Data Saver) & system-tray switcher**
  (`20ee2936`, `538b5ad0`, `05ce5664`, `6f463523`).
  - **Standard** balances adaptive quality and smooth frame pacing on both LAN and
    WAN links.
  - **Game** prioritizes continuous full frame rate, low-latency SDL audio buffering,
    adaptive Reed-Solomon FEC burst protection, and lowest input latency without
    artificial frame-pacing delay.
  - **Data Saver** drops HiDPI workspaces to 1x logical resolution (a quarter of the
    pixels), caps motion at ≤8 fps, mutes audio, and applies a 400 ms sliding
    motion-drop cooldown before sharpening stationary text (`[18, 26]` QP) so
    cellular / SIM-data coding and reading stays sharp at ~8–15 kbps idle and
    smooth while scrolling (`c429d06d`, `c756937f`, `452f114a`).
  - Switch modes live across all open sessions from the PC system tray menu or
    Settings, including forwarding mode changes to starting sessions and automatic
    tray fallback on disconnect.
- **Exclusive virtual display default & capture/stability fixes**
  (`e54bbb4d`, `0982d7d8`, `941c0c3f`, `6f463523`).
  - Policy-capable hosts now default to **Main only** (exclusive virtual display)
    and restore physical screens on disconnect, with an explicit reset control in
    per-device settings (`deskport-core` `e63f5d3`).
  - Fixes Linux AMD RADV Vulkan DCC black frames and bounded-VBR QP clamping,
    inhibits host screen sleep during remote sessions, fixes 5K snapshot stalls and
    low-RTT LAN pacing caps, and fixes non-saver LAN stalls.
  - Fixes multi-session background viewer concurrency, host `videoRate` handling on
    Linux VA-API, Windows Browser HTTPS listener startup, and `bindingStatus`
    reporting.
- **SIMD FEC, native multi-touch/stylus & platform upgrades**
  (`16419b72`, `d7a2496e`, `eee7307f`, `169a520f`).
  - Upgrades `moonlight-common-c` Reed-Solomon FEC to SIMD `nanors`.
  - Adds native PC multi-touch and stylus passthrough with Linux output binding.
  - Adds NixOS 26.11, FFmpeg 9, Qt 6.12, OpenSSL 3 provider pinning, and GCC 16
    compatibility.
- **Windows ARM64 & Linux ARM64 packages & multi-arch zero-install launchers**.
  - Adds native **Windows ARM64** packages built and verified on Windows 11 ARM64,
    plus automatic x64 / ARM64 detection in `connect.ps1`.
  - Adds native **Linux ARM64 (`aarch64`)** packages (AppImage, DEB, RPM, Arch ARM
    `.pkg.tar.zst`, portable `.tar.gz`, and client-only Flatpak) plus automatic
    `x86_64` / `aarch64` detection in `connect.sh`. Also bundles `libGLESv2.so.2`
    and OpenSSL 3 `ossl-modules/legacy.so` inside the AppImage runtime for Wayland
    EGL/GLES2 fallback and self-contained older-distro compatibility.
- **Expanded 15-chapter offline manual & modular codebase** (`e68ff3a2`, `1721cd14`).
  - Pins `deskport-core` `0341b0a6096f6aaccbe40e2a65eeab7004d1dce6`, expanding the
    offline manual to 15 chapters / 82 steps across 22 languages (Quick Start,
    macOS/Linux/Windows installation & permissions, multi-session background tray,
    streaming modes, and a dedicated Terminal/TUI chapter).

## Desktop downloads

Choose a package from the [v2.9.5 release](https://github.com/keithxc/deskport/releases/tag/v2.9.5).

| Target | Downloads | Scope |
| --- | --- | --- |
| macOS arm64, macOS 26+ | DMG, ZIP, or `brew install --cask keithxc/tap/deskport` | Viewer, bundled host, CLI/TUI, Web access and native virtual display. Public distribution requires Developer ID signatures, Apple notarization, stapling and Gatekeeper verification. |
| Windows x64 | Setup and portable ZIP | Setup installs the viewer, bundled host, CLI/TUI (`bin\deskport.exe`), Web access and virtual display integration. The portable ZIP provides viewing and terminal connect. The application and installer are unsigned. |
| Windows ARM64 | Setup and portable ZIP | Native ARM64 Windows package built and verified on Windows 11 ARM64. See `VERIFICATION.txt` for exact component scope. The application and installer are unsigned. |
| Linux x86_64 | DEB, RPM, Arch, AppImage and tar.gz | Viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime. |
| Linux ARM64 (`aarch64`) | DEB, RPM, Arch ARM, AppImage and tar.gz | Native ARM64 viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime (including `libGLESv2.so.2` and `ossl-modules/legacy.so`). See `VERIFICATION-linux-arm64.txt`. |
| Linux Flatpak (`x86_64` / `aarch64`) | Flatpak bundle | Viewer only, Freedesktop Platform 25.08. |
| Nix | `nix run github:keithxc/deskport/v2.9.5` | Pinned-source Linux build (`x86_64-linux` and `aarch64-linux`). See [Nix installation](../LINUX_PACKAGES.md#nixos-and-nix). |
| Terminal zero-install | `connect.sh` / `connect.ps1` | Downloads and SHA-256-verifies the matching v2.9.5 release package on macOS arm64, Linux x86_64, Linux aarch64, Windows x64, or Windows ARM64. |

Fully quit the previous application before upgrading. Verify the exact package
with that release's `SHA256SUMS.txt`. See the
[Linux package guide](../LINUX_PACKAGES.md) for capture, desktop and input
requirements, [CLI & terminal connect docs](../CLI.md#terminal-remote-desktop-deskport-key-and-deskport-connect),
and [Browser access guide](../BROWSER_ACCESS.md).

The Android download remains **2.9.1 (71)** (`DeskPort-2.9.1-71.apk`) on the
[v2.9.1 release](https://github.com/keithxc/deskport/releases/tag/v2.9.1).

## Verification

The desktop source pins shared core `0341b0a6096f6aaccbe40e2a65eeab7004d1dce6`.
For 2.9.5, match the package to its entry in `SHA256SUMS.txt` and the source
revision in `PROVENANCE.json`. Consult the matching `VERIFICATION.txt`, `VERIFICATION-linux.txt`, and
`VERIFICATION-linux-arm64.txt` for the checks performed on that package.

The [PC support matrix](../PC_SUPPORT_MATRIX.md) records platform evidence by
source and package. End-to-end terminal rendering across third-party terminal
emulators, browser audio/IME/clipboard combinations, virtual-display transitions,
and GPU capture/decode behavior remain hardware- and environment-specific.
