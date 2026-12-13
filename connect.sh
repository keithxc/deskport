#!/bin/sh
# DeskPort zero-install terminal launcher for macOS (arm64) and Linux (x86_64/aarch64).
# Usage:
#   curl -fsSL https://keithxc.github.io/deskport/connect.sh | sh -s -- dpk1.<KEY>
#   curl -fsSL https://keithxc.github.io/deskport/connect.sh | sh -s -- --window dpk1.<KEY>
#   DESKPORT_KEY="dpk1.<KEY>" curl -fsSL https://keithxc.github.io/deskport/connect.sh | sh
#
# Environment overrides:
#   DESKPORT_BIN                Use a specific local deskport binary without downloading.
#   DESKPORT_VERSION            Pin a release version (e.g. 2.9.5 or v2.9.5; default: latest).
#   DESKPORT_DOWNLOAD_BASE_URL  Base URL containing release assets and SHA256SUMS.txt.
#   DESKPORT_CACHE_DIR          Override local cache directory.
#   DESKPORT_FORCE_DOWNLOAD=1   Skip pre-installed system binaries and use cached download.
#   DESKPORT_KEY                Connect key or saved host when not passed on the command line.
set -eu

REPO="keithxc/deskport"
DEFAULT_VERSION="2.9.5"
PAGES_URL="https://keithxc.github.io/deskport/connect.sh"

say() { printf '%s\n' "$*" >&2; }
die() { say "deskport-connect: $*"; exit 1; }

need_cmd() {
    command -v "$1" >/dev/null 2>&1 || die "Required command '$1' is not installed."
}

usage() {
    cat <<EOF >&2
DeskPort zero-install terminal launcher

Usage:
  curl -fsSL ${PAGES_URL} | sh -s -- <KEY|HOST> [connect options]
  curl -fsSL ${PAGES_URL} | sh -s -- --window <KEY|HOST>
  DESKPORT_KEY="<KEY>" curl -fsSL ${PAGES_URL} | sh

One-line SSH flow:
  KEY=\$(ssh user@host deskport key --raw) && curl -fsSL ${PAGES_URL} | sh -s -- "\$KEY"

All extra flags (--renderer, --fps, --data-saver, --no-audio, --no-resize, --window, --takeover, -y)
are forwarded directly to \`deskport connect\`.
EOF
}

supports_connect() {
    [ -n "$1" ] && [ -x "$1" ] && "$1" connect --help >/dev/null 2>&1
}

find_installed_bin() {
    if [ -n "${DESKPORT_BIN:-}" ]; then
        [ -x "$DESKPORT_BIN" ] || die "DESKPORT_BIN is not executable: $DESKPORT_BIN"
        printf '%s\n' "$DESKPORT_BIN"
        return 0
    fi
    [ "${DESKPORT_FORCE_DOWNLOAD:-0}" = "1" ] && return 1
    if command -v deskport >/dev/null 2>&1; then
        cand=$(command -v deskport)
        if supports_connect "$cand"; then printf '%s\n' "$cand"; return 0; fi
    fi
    for cand in \
        "/Applications/DeskPort.app/Contents/MacOS/DeskPort" \
        "$HOME/Applications/DeskPort.app/Contents/MacOS/DeskPort"; do
        if supports_connect "$cand"; then printf '%s\n' "$cand"; return 0; fi
    done
    return 1
}

sha256_file() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{print tolower($1)}'
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "$1" | awk '{print tolower($1)}'
    elif command -v openssl >/dev/null 2>&1; then
        openssl dgst -sha256 "$1" | awk '{print tolower($NF)}'
    else
        die "No SHA-256 tool found (need sha256sum, shasum, or openssl)."
    fi
}

lookup_sha256() {
    sums_file=$1
    asset_name=$2
    awk -v target="$asset_name" '
        NF >= 2 {
            name = $2
            sub(/^\*/, "", name)
            sub(/^.*\//, "", name)
            if (name == target) { print tolower($1); exit }
        }
    ' "$sums_file"
}

glibc_at_least_239() {
    ver=$(ldd --version 2>&1 | head -n 1 | sed -n 's/.* \([0-9][0-9]*\.[0-9][0-9]*\).*/\1/p')
    [ -n "$ver" ] || return 1
    maj=$(printf '%s' "$ver" | cut -d. -f1)
    min=$(printf '%s' "$ver" | cut -d. -f2)
    [ "$maj" -gt 2 ] || { [ "$maj" -eq 2 ] && [ "$min" -ge 39 ]; }
}

resolve_version() {
    if [ -n "${DESKPORT_VERSION:-}" ]; then
        printf '%s\n' "${DESKPORT_VERSION#v}"
        return 0
    fi
    if [ -n "${DESKPORT_DOWNLOAD_BASE_URL:-}" ]; then
        printf '%s\n' "$DEFAULT_VERSION"
        return 0
    fi
    eff=$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/${REPO}/releases/latest" 2>/dev/null || true)
    tag=$(printf '%s' "$eff" | sed -n 's|.*/releases/tag/v\{0,1\}\([^/?#]*\).*|\1|p')
    if [ -n "$tag" ]; then
        printf '%s\n' "$tag"
    else
        printf '%s\n' "$DEFAULT_VERSION"
    fi
}

locate_cached_bin() {
    root=$1
    os=$2
    if [ "$os" = "Darwin" ]; then
        for cand in \
            "$root/deskport-connect" \
            "$root/bin/deskport" \
            "$root/DeskPort.app/Contents/MacOS/DeskPort"; do
            if [ -x "$cand" ]; then printf '%s\n' "$cand"; return 0; fi
        done
    else
        for cand in \
            "$root/deskport-connect" \
            "$root/bin/deskport" \
            "$root/usr/bin/deskport" \
            "$root/DeskPort.AppDir/AppRun" \
            "$root/AppRun"; do
            if [ -x "$cand" ]; then printf '%s\n' "$cand"; return 0; fi
        done
        for sub in "$root"/DeskPort-*/bin/deskport; do
            if [ -x "$sub" ]; then printf '%s\n' "$sub"; return 0; fi
        done
    fi
    return 1
}

download_and_cache() {
    os=$1
    arch=$2
    version=$3
    cache_base=$4
    base_url=$5

    cache_dir="${cache_base}/${version}-${os}-${arch}"
    if existing=$(locate_cached_bin "$cache_dir" "$os" 2>/dev/null); then
        printf '%s\n' "$existing"
        return 0
    fi

    need_cmd curl
    mkdir -p "$cache_base"
    tmp=$(mktemp -d "${cache_base}/.download.XXXXXX")
    cleanup_tmp() { rm -rf "$tmp" 2>/dev/null || true; }
    trap cleanup_tmp EXIT INT TERM

    sums="$tmp/SHA256SUMS.txt"
    sums_ok=0
    for sum_name in SHA256SUMS.txt SHA256SUMS-macos.txt SHA256SUMS-linux-portable.txt; do
        if curl -fsSL "${base_url}/${sum_name}" -o "$sums" 2>/dev/null && [ -s "$sums" ]; then
            sums_ok=1
            break
        fi
    done
    [ "$sums_ok" = 1 ] || die "Could not fetch release SHA256SUMS from ${base_url}."

    candidates=""
    if [ "$os" = "Darwin" ]; then
        candidates="deskport-connect-${version}-macos-arm64.zip DeskPort-${version}-macos-arm64.zip DeskPort-${version}-macos-arm64.dmg"
    else
        if glibc_at_least_239; then
            candidates="deskport-connect-${version}-linux-${arch}.tar.gz DeskPort-${version}-linux-${arch}.tar.gz DeskPort-${version}-${arch}.AppImage DeskPort-${version}-linux-${arch}.AppImage"
        else
            candidates="deskport-connect-${version}-linux-${arch}.tar.gz DeskPort-${version}-${arch}.AppImage DeskPort-${version}-linux-${arch}.AppImage DeskPort-${version}-linux-${arch}.tar.gz"
        fi
    fi

    asset=""
    expected_sha=""
    for cand in $candidates; do
        sha=$(lookup_sha256 "$sums" "$cand")
        if [ -n "$sha" ]; then
            asset="$cand"
            expected_sha="$sha"
            break
        fi
    done
    [ -n "$asset" ] || die "No matching ${os}/${arch} asset found in ${base_url}/SHA256SUMS.txt (version ${version})."

    say "Downloading ${asset} (DeskPort ${version})..."
    archive="$tmp/$asset"
    curl -fL --progress-bar "${base_url}/${asset}" -o "$archive" || die "Failed to download ${base_url}/${asset}."

    actual_sha=$(sha256_file "$archive")
    [ "$actual_sha" = "$expected_sha" ] || die "SHA-256 verification failed for ${asset} (expected ${expected_sha}, got ${actual_sha})."
    say "Verified SHA-256 for ${asset}."

    stage="$tmp/stage"
    mkdir -p "$stage"
    case "$asset" in
        *.tar.gz)
            tar -xzf "$archive" -C "$stage"
            ;;
        *.zip)
            if command -v ditto >/dev/null 2>&1; then
                ditto -x -k "$archive" "$stage"
            else
                need_cmd unzip
                unzip -q "$archive" -d "$stage"
            fi
            ;;
        *.dmg)
            need_cmd hdiutil
            mnt="$tmp/mnt"
            mkdir -p "$mnt"
            hdiutil attach -nobrowse -readonly -mountpoint "$mnt" "$archive" >/dev/null
            ditto "$mnt/DeskPort.app" "$stage/DeskPort.app" || { hdiutil detach "$mnt" -quiet || true; die "Failed to copy DeskPort.app from DMG."; }
            hdiutil detach "$mnt" -quiet || true
            ;;
        *.AppImage)
            chmod +x "$archive"
            (cd "$stage" && "$archive" --appimage-extract >/dev/null)
            mv "$stage/squashfs-root"/* "$stage/"
            rmdir "$stage/squashfs-root" 2>/dev/null || true
            ;;
        *)
            die "Unsupported package format: ${asset}"
            ;;
    esac

    rm -rf "$cache_dir"
    mv "$stage" "$cache_dir"
    for cand in "$cache_dir/deskport-connect" "$cache_dir/bin/deskport" "$cache_dir/DeskPort.AppDir/AppRun" "$cache_dir/AppRun" "$cache_dir/DeskPort.app/Contents/MacOS/DeskPort"; do
        [ -f "$cand" ] && chmod +x "$cand" 2>/dev/null || true
    done
    trap - EXIT INT TERM
    cleanup_tmp

    bin=$(locate_cached_bin "$cache_dir" "$os") || die "Could not find DeskPort executable inside ${asset}."
    printf '%s\n' "$bin"
}

main() {
    for arg in "$@"; do
        if [ "$arg" = "--script-help" ]; then
            usage
            exit 0
        fi
    done

    if [ "$#" -eq 0 ]; then
        if [ -n "${DESKPORT_KEY:-}" ]; then
            set -- "$DESKPORT_KEY"
        else
            usage
            exit 2
        fi
    fi

    # Detect piped `curl ... | sh -s -- -` conflict where curl already owns stdin.
    wants_stdin=0
    for arg in "$@"; do
        if [ "$arg" = "-" ] || [ "$arg" = "--key-stdin" ]; then
            wants_stdin=1
        fi
    done
    if [ "$wants_stdin" = 1 ] && [ ! -t 0 ]; then
        die "Cannot read key from stdin while this script itself is piped via stdin. Pass the key as an argument instead: KEY=\$(ssh host deskport key --raw) && curl -fsSL ${PAGES_URL} | sh -s -- \"\$KEY\""
    fi

    os=$(uname -s)
    arch=$(uname -m)
    case "${os}:${arch}" in
        Darwin:arm64) ;;
        Linux:x86_64|Linux:aarch64) ;;
        *) die "Unsupported platform ${os}/${arch}. Supported zero-install targets: macOS arm64, Linux x86_64/aarch64 (Windows x64 uses connect.ps1)." ;;
    esac

    if ! bin=$(find_installed_bin); then
        version=$(resolve_version)
        base_url="${DESKPORT_DOWNLOAD_BASE_URL:-https://github.com/${REPO}/releases/download/v${version}}"
        if [ "$os" = "Darwin" ]; then
            cache_base="${DESKPORT_CACHE_DIR:-$HOME/Library/Caches/DeskPort}/connect.noindex"
        else
            cache_base="${DESKPORT_CACHE_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/deskport}/connect"
        fi
        bin=$(download_and_cache "$os" "$arch" "$version" "$cache_base" "$base_url")
    fi

    supports_connect "$bin" || die "Selected DeskPort binary (${bin}) does not support \`deskport connect\`. Set DESKPORT_FORCE_DOWNLOAD=1 or upgrade DeskPort."

    if [ ! -t 0 ] && [ "$wants_stdin" = 0 ] && (exec </dev/tty) 2>/dev/null; then
        exec "$bin" connect "$@" </dev/tty
    fi
    exec "$bin" connect "$@"
}

main "$@"
