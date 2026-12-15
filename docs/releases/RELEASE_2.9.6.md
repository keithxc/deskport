# DeskPort 2.9.6

Desktop release for macOS Apple Silicon, Windows x64, Windows ARM64, Linux x86_64 and Linux ARM64 (`aarch64`).
This release unifies desktop and browser UI iconography on a single MIT/ISC Lucide vector set,
introduces compact anchored option popovers that open beside the clicked control,
replaces macOS host hard 16 ms scroll lockout with a continuous token-bucket scroll pacer,
centers the cursor when entering a macOS virtual display from off-screen,
and includes native Linux ARM64 (`aarch64`) packaging and Wayland GLES2 / OpenSSL 3 AppImage runtime support.
The changes below cover the public desktop source from v2.9.5 through the v2.9.6 release commit.

## Changes since 2.9.5

- **macOS host smooth scroll pacing (`ScrollPacer`)** (`b8dc9f36`).
  - Replaces the hard 16 ms virtual scroll lockout in the patched macOS host HID
    bridge with a continuous sliding pixel budget (`40 px / 16 ms`), eliminating
    stutter during high-rate trackpad and mobile floating-ball scrolling while
    still protecting macOS AppKit / Electron apps from burst scroll floods.
- **macOS host initial cursor centering** (`3e107164`).
  - Centers relative pointer entry to the virtual display midpoint when the
    pointer crosses in from outside the active display bounds, pairing with
    mobile trackpad session start so the remote cursor begins in view rather
    than pinned at a screen corner.
- **Unified Lucide icon catalog & concentric anchored option popovers**
  (`a6fd15bd`, `9b471372`, `d5563f98`).
  - Pins `deskport-core` `9cbfc2f5494868bad017e851d9b84e71ae9bd262` and migrates
    55 desktop UI SVGs plus 3 browser UI SVGs onto the shared Lucide icon set
    for consistent visual language across desktop, Web, and mobile clients.
  - Replaces center-screen option modal pickers with compact, concentric
    anchored popovers that open directly beside the clicked button or setting
    row (including streaming mode switching in the top bar).
- **Native Linux ARM64 (`aarch64`) packaging & AppImage runtime** (`041f558e`).
  - Ships native `aarch64` DEB, RPM, Arch ARM `.pkg.tar.zst`, AppImage,
    portable `.tar.gz`, and client-only Flatpak packages built in a pinned
    Ubuntu 24.04 ARM64 container.
  - Bundles `libGLESv2.so.2` and OpenSSL 3 `ossl-modules/legacy.so` in both
    viewer and host AppImage runtimes for Wayland EGL/GLES2 fallback and
    self-contained older-distro compatibility.

## Desktop downloads

Choose a package from the [v2.9.6 release](https://github.com/keithxc/deskport/releases/tag/v2.9.6).

| Target | Downloads | Scope |
| --- | --- | --- |
| macOS arm64, macOS 26+ | DMG or ZIP | Viewer, bundled host, CLI/TUI, Web access and native virtual display. Public distribution requires Developer ID signatures, Apple notarization, stapling and Gatekeeper verification. |
| Windows x64 | Setup and portable ZIP | Setup installs the viewer, bundled host, CLI/TUI (`bin\deskport.exe`), Web access and virtual display integration. The portable ZIP provides viewing and terminal connect. The application and installer are unsigned. |
| Windows ARM64 | Setup and portable ZIP | Native ARM64 Windows package built and verified on Windows 11 ARM64. See `VERIFICATION.txt` for exact component scope. The application and installer are unsigned. |
| Linux x86_64 | DEB, RPM, Arch, AppImage and tar.gz | Viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime. |
| Linux ARM64 (`aarch64`) | DEB, RPM, Arch ARM, AppImage and tar.gz | Native ARM64 viewer, CLI/TUI, Web access and bundled host. Native packages and tar.gz require glibc 2.39+. AppImage carries a private runtime (including `libGLESv2.so.2` and `ossl-modules/legacy.so`). See `VERIFICATION-linux-arm64.txt`. |
| Linux Flatpak (`x86_64` / `aarch64`) | Flatpak bundle | Viewer only, Freedesktop Platform 25.08. |
| Nix | `nix run github:keithxc/deskport/v2.9.6` | Pinned-source Linux build (`x86_64-linux` and `aarch64-linux`). See [Nix installation](../LINUX_PACKAGES.md#nixos-and-nix). |

Fully quit the previous application before upgrading. Verify the exact package
with that release's `SHA256SUMS.txt`. See the
[Linux package guide](../LINUX_PACKAGES.md) for capture, desktop and input
requirements, [CLI & terminal connect docs](../CLI.md#terminal-remote-desktop-deskport-key-and-deskport-connect),
and [Browser access guide](../BROWSER_ACCESS.md).

## Verification

The desktop source pins shared core `9cbfc2f5494868bad017e851d9b84e71ae9bd262`.
For 2.9.6, match the package to its entry in `SHA256SUMS.txt` and the source
revision in `PROVENANCE.json`. Consult the matching `VERIFICATION.txt`, `VERIFICATION-linux.txt`, and
`VERIFICATION-linux-arm64.txt` for the checks performed on that package.

The [PC support matrix](../PC_SUPPORT_MATRIX.md) records platform evidence by
source and package. End-to-end terminal rendering across third-party terminal
emulators, browser audio/IME/clipboard combinations, virtual-display transitions,
and GPU capture/decode behavior remain hardware- and environment-specific.
