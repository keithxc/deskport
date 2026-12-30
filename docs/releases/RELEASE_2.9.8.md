# DeskPort 2.9.8

Desktop release for macOS Apple Silicon, Windows x64, Windows ARM64, Linux x86_64 and Linux ARM64 (`aarch64`).
This release adds a native stdio MCP server (`deskport mcp`) for headless remote desktop control,
hardens macOS CoreHID virtual touchscreen reliability across long sessions and multi-finger input,
completes cross-platform touchscreen and stylus pen passthrough across Linux Wayland, GNOME, Windows, and macOS,
accelerates Data Saver touch and pen responsiveness,
adds a 120-second bounded session recovery budget with anti-fighting takeover protection,
and restores macOS title-bar double-click zoom and drag hit-testing.
The changes below cover the public desktop source from v2.9.7 through the v2.9.8 release commit.

## Changes since 2.9.7

- **Native stdio MCP server for headless remote desktop control** (`6dd94027`, `0fafacb9`).
  - Adds `deskport mcp` over standard input/output so automation tools and local
    workflows can inspect connected desktops, capture frames, and send bounded
    keyboard/pointer input without launching the full GUI window.
- **macOS virtual touchscreen stability & HID descriptor fixes** (`56645dd5`, `7dabfb4f`).
  - Caps virtual touchscreen `Contact Identifier` values below macOS BackBoard's
    `MAX_PATH_COUNT = 30` limit (`kMaxHidContactId = 24`), syncs the CoreHID
    Report Descriptor `Logical Maximum`, resets tracker state when re-attaching
    to a new virtual display UUID, and resets HID global items across multi-finger
    collections so direct touch stays responsive indefinitely.
- **Cross-platform touchscreen & stylus pen passthrough** (`06733d27`, `b01eeecf`, `80775bbc`).
  - Improves Linux Wayland touchscreen passthrough with multi-finger coalescing,
    completes cross-platform pen pressure/tilt/eraser/button fidelity, and adds
    GNOME touch and stylus output binding.
- **Data Saver touch & pen responsiveness** (`deeeb2f6`, `23dee0ce`).
  - Boosts host capture cadence during active touch/pen motion, relaxes motion QP
    while preventing stationary duplicate frames from extending VBV cooldown, and
    bypasses client frame pacing in Data Saver for lower interactive input latency.
- **Bounded 120-second recovery & macOS title-bar polish** (`ccd8ec3e`, `12ae2676`, `4a362fff`, `d57324ed`).
  - Extends automatic reconnect recovery to a bounded 120-second budget with
    anti-fighting takeover detection and preserved cancellation reasons, restores
    macOS top-bar double-click maximize/zoom and drag hit-testing, and splits CI
    display contract jobs cleanly across Ubuntu and macOS runners.

## Desktop downloads

Choose a package from the [v2.9.8 release](https://github.com/keithxc/deskport/releases/tag/v2.9.8).

| Target | Downloads | Scope |
| --- | --- | --- |
| macOS arm64, macOS 26+ | DMG or ZIP | Viewer, bundled host, CLI/TUI, MCP server, Web access, native virtual display and VirtualHID helper. Public distribution requires Developer ID signatures, Apple notarization, stapling and Gatekeeper verification. |
| Windows x64 | Setup and portable ZIP | Setup installs the viewer, bundled host, CLI/TUI (`bin\deskport.exe`), MCP server, Web access and virtual display integration. The portable ZIP provides viewing and terminal connect. The application and installer are unsigned. |
| Windows ARM64 | Setup and portable ZIP | Native ARM64 Windows package built and verified on Windows 11 ARM64. See `VERIFICATION.txt` for exact component scope. The application and installer are unsigned. |
| Linux x86_64 | DEB, RPM, Arch, AppImage and tar.gz | Viewer, CLI/TUI, MCP server, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime. |
| Linux ARM64 (`aarch64`) | DEB, RPM, Arch ARM, AppImage and tar.gz | Native ARM64 viewer, CLI/TUI, MCP server, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime (including `libGLESv2.so.2` and `ossl-modules/legacy.so`). See `VERIFICATION-linux-arm64.txt`. |
| Linux Flatpak (`x86_64` / `aarch64`) | Flatpak bundle | Viewer only, Freedesktop Platform 25.08. |
| Nix | `nix run github:keithxc/deskport/v2.9.8` | Pinned-source Linux build (`x86_64-linux` and `aarch64-linux`). See [Nix installation](../LINUX_PACKAGES.md#nixos-and-nix). |

Fully quit the previous application before upgrading. Verify the exact package
with that release's `SHA256SUMS.txt`. See the
[Linux package guide](../LINUX_PACKAGES.md) for capture, desktop and input
requirements, [CLI & terminal connect docs](../CLI.md#terminal-remote-desktop-deskport-key-and-deskport-connect),
[MCP server guide](../MCP.md), and [Browser access guide](../BROWSER_ACCESS.md).

The Android download listed alongside the desktop packages is
**2.9.8 (76)** (`DeskPort-2.9.8-76.apk`, signed with the Google Play app signing key).

## Verification

The desktop source pins shared core `ed4a79b466c1934c259f063f16ed913d00686200`.
For 2.9.8, match the package to its entry in `SHA256SUMS.txt` and the source
revision in `PROVENANCE.json`. Consult the matching `VERIFICATION.txt`, `VERIFICATION-linux.txt`, and
`VERIFICATION-linux-arm64.txt` for the checks performed on that package.

The [PC support matrix](../PC_SUPPORT_MATRIX.md) records platform evidence by
source and package. End-to-end terminal rendering across third-party terminal
emulators, browser audio/IME/clipboard combinations, virtual-display transitions,
and GPU capture/decode behavior remain hardware- and environment-specific.
