#!/bin/bash
# Run inside the pinned Ubuntu build container, with sources and work mounted.
set -euo pipefail
repo=${DESKPORT_SOURCE:-/src}
work=${DESKPORT_WORK:-/work}
format=${DESKPORT_LINUX_FORMAT:-all}
case "$format" in all|appimage) ;; *) echo "DESKPORT_LINUX_FORMAT must be all or appimage" >&2; exit 2 ;; esac
arch=$(uname -m)
case "$arch" in
    x86_64) tools_manifest="$repo/scripts/linux-tools.json" ;;
    aarch64) tools_manifest="$repo/scripts/linux-tools-aarch64.json" ;;
    *) echo "Unsupported Linux packaging architecture: $arch" >&2; exit 2 ;;
esac
version=$(cat "$repo/app/version.txt")
export DEBIAN_FRONTEND=noninteractive
apt_opts=(
    -o Acquire::Retries=5
    -o Acquire::http::Timeout=30
    -o Acquire::https::Timeout=30
    -o Acquire::http::Pipeline-Depth=0
)
apt_packages=(
    build-essential git ca-certificates curl file patch patchelf squashfs-tools zstd python3
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-svg-dev qt6-tools-dev-tools qt6-wayland qt6-wayland-dev
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts
    qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtqml-workerscript
    libssl-dev libsdl2-dev libsdl2-ttf-dev libopus-dev libavcodec-dev libavformat-dev libavutil-dev
    libswscale-dev libva-dev libvdpau-dev libdrm-dev libegl1-mesa-dev libgl1-mesa-dev
    libwayland-dev libx11-dev libx11-xcb-dev libxcb-dri3-dev libxkbcommon-dev libxcb-cursor0 libfuse2t64
    libpipewire-0.3-0t64 libpipewire-0.3-dev libpipewire-0.3-modules pipewire-bin desktop-file-utils
    cmake ninja-build pkg-config libcap-dev libcurl4-openssl-dev libevdev-dev
    libgbm-dev libminiupnpc-dev libnuma-dev libpulse-dev libsystemd-dev libudev-dev
    libxcb-shm0-dev libxcb-xfixes0-dev libxfixes-dev libxrandr-dev libxtst-dev
    libvulkan-dev libplacebo-dev glslang-tools nodejs npm python3-jinja2
)
apt_ok=0
for attempt in 1 2 3 4 5; do
    if apt-get "${apt_opts[@]}" update -qq && apt-get "${apt_opts[@]}" install -y --no-install-recommends "${apt_packages[@]}"; then
        apt_ok=1
        break
    fi
    echo "apt-get attempt ${attempt}/5 failed; retrying with cached archives..." >&2
    sleep 10
done
[ "$apt_ok" = 1 ] || { echo "apt-get install failed after 5 attempts" >&2; exit 100; }
mkdir -p "$work/build" "$work/cache" "$work/output"
# Build from one private snapshot and clean only the temporary tree owned by
# this invocation, on success or failure. Source is recovered from the pinned
# Git revision and vendor manifests; release output contains no source archive.
# Existing snapshots from older runs are deliberately untouched.
input_repo=$repo
repo=$(mktemp -d "$work/source.XXXXXX")
trap 'rm -rf "$repo"' EXIT
tar -C "$input_repo" --exclude-vcs --exclude='./winbuild' \
    --exclude='./build*' --exclude='./dist*' --exclude='./result*' \
    --exclude='*.noindex' -cf - . | tar -xf - -C "$repo"
chmod -R u+w "$repo"
python3 "$repo/scripts/check-build-privacy.py" --source-dir "$repo"
export DESKPORT_SOURCE="$repo"
case "$arch" in
    x86_64) tools_manifest="$repo/scripts/linux-tools.json" ;;
    aarch64) tools_manifest="$repo/scripts/linux-tools-aarch64.json" ;;
esac
python3 - "$tools_manifest" "$work/cache" <<'PY'
import hashlib,json,pathlib,subprocess,sys
for name,item in json.load(open(sys.argv[1])).items():
    path=pathlib.Path(sys.argv[2])/name
    def verified():
        return path.exists() and hashlib.sha256(path.read_bytes()).hexdigest()==item['sha256']
    # Upstream files can move or vanish; the mirror keeps the verified build.
    for url in [item['url']]+([item['mirror']] if 'mirror' in item else []):
        if verified():
            break
        path.unlink(missing_ok=True)
        subprocess.run(['curl','-fL','--retry','3','-o',str(path),url],check=False)
    if not verified():
        raise SystemExit(f'Checksum mismatch: {name}; review upstream tool changes before updating lock')
    path.chmod(0o755)
PY
bash "$repo/scripts/build-linux-host.sh"
cd "$work/build"
# The embedded Linux canvas presents through libplacebo's Vulkan swapchain.
# A package without this frontend can launch but cannot display remote frames.
pkg-config --exists libplacebo
qmake6 -r "$repo/moonlight-qt.pro" CONFIG+=release CONFIG+=disable-cuda PREFIX=/usr
make -j"${DESKPORT_JOBS:-4}"
appdir="$work/DeskPort.AppDir"
rm -rf "$appdir"
mkdir -p "$appdir"
make INSTALL_ROOT="$appdir" install
for tool in linuxdeploy linuxdeploy-plugin-qt appimagetool; do
    if [ ! -d "$work/cache/$tool.dir" ]; then
        python3 "$repo/scripts/extract-appimage.py" "$work/cache/$tool" "$work/cache/$tool.dir"
    fi
done
mkdir -p "$work/cache/bin"
ln -sf "$work/cache/linuxdeploy-plugin-qt.dir/AppRun" "$work/cache/bin/linuxdeploy-plugin-qt"
export QMAKE=/usr/bin/qmake6
export QML_SOURCES_PATHS="$repo/app/gui"
export EXTRA_QT_MODULES='waylandcompositor;svg'
export EXTRA_PLATFORM_PLUGINS='libqwayland-egl.so;libqwayland-generic.so;libqoffscreen.so;libqminimal.so'
export PATH="$work/cache/bin:$PATH"
"$work/cache/linuxdeploy.dir/AppRun" --appdir "$appdir" --plugin qt \
    --desktop-file "$appdir/usr/share/applications/io.github.keithxc.DeskPort.desktop" \
    --icon-file "$repo/app/res/deskport.svg"
# Keep the host's dependency tree separate from the viewer's Qt/media libraries.
mkdir -p "$appdir/usr/libexec"
if [ "$arch" = x86_64 ]; then
    python3 "$repo/scripts/extract-appimage.py" "$work/cache/sunshine.AppImage" "$appdir/usr/libexec/sunshine"
    # Keep upstream assets, but replace the executable with our patched host.
    install -m755 "$work/host-build/sunshine" "$appdir/usr/libexec/sunshine/usr/bin/sunshine"
else
    # Upstream does not publish an aarch64 Sunshine AppImage; reuse only its
    # architecture-independent share/sunshine assets (web UI, shaders, defaults)
    # and deploy native shared libraries for our compiled aarch64 host binary.
    sunshine_assets="$work/sunshine-assets-stage"
    rm -rf "$sunshine_assets"
    python3 "$repo/scripts/extract-appimage.py" "$work/cache/sunshine.AppImage" "$sunshine_assets"
    mkdir -p "$appdir/usr/libexec/sunshine/usr/bin" "$appdir/usr/libexec/sunshine/usr/lib" "$appdir/usr/libexec/sunshine/usr/share"
    cp -a "$sunshine_assets/usr/share/sunshine" "$appdir/usr/libexec/sunshine/usr/share/sunshine"
    rm -rf "$sunshine_assets"
    install -m755 "$work/host-build/sunshine" "$appdir/usr/libexec/sunshine/usr/bin/sunshine"
fi
LD_LIBRARY_PATH="$work/cache/libdatachannel-0.24.1/lib" "$work/cache/linuxdeploy.dir/AppRun" --appdir "$appdir/usr/libexec/sunshine" \
    --executable "$appdir/usr/libexec/sunshine/usr/bin/sunshine"
cat > "$appdir/usr/libexec/deskport-host" <<'SH'
#!/bin/sh
unset APPIMAGE APPDIR LD_LIBRARY_PATH QT_PLUGIN_PATH QML2_IMPORT_PATH QML_IMPORT_PATH
root=$(CDPATH= cd -- "$(dirname -- "$0")/sunshine" && pwd)
unset CONFIGURATION_DIRECTORY
export SUNSHINE_MIGRATE_CONFIG=0
case "${1:-}" in
    /*.conf) export XDG_CONFIG_HOME="$(dirname -- "$1")/runtime" ;;
    *) export XDG_CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}/DeskPort/host-runtime" ;;
esac
mkdir -p "$XDG_CONFIG_HOME"
cd "$root"
# System utilities above must use the system runtime, including newer coreutils.
export APPDIR="$root"
export LD_LIBRARY_PATH="$root/usr/lib"
export QT_PLUGIN_PATH="$root/usr/plugins"
# Upstream AppRun creates ~/.config/sunshine and exposes --install service changes.
# Call its executable directly, with the AppDir library/assets environment only.
exec "$root/usr/bin/sunshine" "$@"
SH
chmod +x "$appdir/usr/libexec/deskport-host"
mkdir -p "$appdir/usr/share/doc/deskport"
cp "$repo/LICENSE" "$repo/docs/BUNDLED_COMPONENTS.md" "$appdir/usr/share/doc/deskport/"
cp -r "$work/cache/libdatachannel-notices" "$appdir/usr/share/doc/deskport/libdatachannel"
bash "$repo/scripts/build-appimage-libva.sh"
python3 "$repo/scripts/install-linux-libva.py" "$appdir" "$work/cache/libva-2.23.0-runtime"
python3 "$repo/scripts/check-linux-package.py" "$appdir" "$version"
# All portable formats share libva; only AppImage bundles glibc.
appimage_dir="$work/DeskPort-AppImage.AppDir"
rm -rf "$appimage_dir"
cp -a "$appdir" "$appimage_dir"
bash "$repo/scripts/build-appimage-qt-wayland.sh"
python3 "$repo/scripts/bundle-appimage-runtime.py" "$appimage_dir" "$work/cache/sharun" \
    --libva-prefix "$work/cache/libva-2.23.0-runtime" \
    --qt-wayland-prefix "$work/cache/qtwayland-6.4.2-runtime"
mkdir -p "$work/build/appimage-runtime-test"
TMPDIR="$work/build/appimage-runtime-test" PYTHONPYCACHEPREFIX="$work/cache/pycache" \
    DESKPORT_TEST_SHARUN="$work/cache/sharun" python3 "$repo/tests/test-appimage-runtime.py"
cp "$repo/packaging/SHARUN-LICENSE" "$appimage_dir/usr/share/doc/deskport/"
# Exact source URLs and Ubuntu copyright notices accompany the runtime binaries.
sed 's/^Types: deb$/Types: deb-src/' /etc/apt/sources.list.d/ubuntu.sources > /etc/apt/sources.list.d/deskport-source.sources
apt-get update -qq
python3 "$repo/scripts/appimage-source-index.py" "$appimage_dir" "$work/output/AppImage-runtime-sources.json"
cp "$work/output/AppImage-runtime-sources.json" "$appimage_dir/usr/share/doc/deskport/"

python3 "$repo/scripts/check-linux-package.py" "$appimage_dir" "$version"
ARCH="$arch" "$work/cache/appimagetool.dir/AppRun" --runtime-file "$work/cache/appimage-runtime" "$appimage_dir" "$work/output/DeskPort-$version-$arch.AppImage"
if [ "$format" = all ]; then
    python3 "$repo/scripts/package-linux-native.py" "$appdir" "$work" "$version"
fi
dpkg-query -W > "$work/output/build-packages.txt"
cd "$work/output"
if [ "$format" = appimage ]; then
    sha256sum "DeskPort-$version-$arch.AppImage" > SHA256SUMS-linux.txt
else
    sha256sum *.AppImage *.deb *.rpm *.pkg.tar.zst > SHA256SUMS-linux.txt
fi
