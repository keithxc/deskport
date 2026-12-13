#!/usr/bin/env bash
# Native Windows ARM64 (MSYS2 CLANGARM64) build script for DeskPort full package.
# Run inside an MSYS2 CLANGARM64 shell on Windows 11 ARM64 (e.g. via winlab).
set -euo pipefail

export PATH="/clangarm64/bin:/usr/bin:/bin"
export DESKPORT_WIN_PREFIX="/clangarm64"

SRC="${DESKPORT_SRC:-$(cd "$(dirname "$0")/../.." && pwd)}"
WORK="${DESKPORT_ARM64_WORK:-/c/arm64-build}"
JOBS="${DESKPORT_JOBS:-6}"

BUILD_APP="$WORK/build-app"
HELPERS="$WORK/helpers"
PREFIX="$WORK/prefix"
HOST_ROOT="$WORK/host"
mkdir -p "$BUILD_APP" "$HELPERS" "$PREFIX/lib" "$HOST_ROOT"

echo "[arm64] 1/4 Building DeskPort.exe + deskport-display.exe (win32-clang-g++)..."
cd "$BUILD_APP"
qmake6 -r "$SRC/moonlight-qt.pro" -spec win32-clang-g++ CONFIG+=release
mingw32-make -j"$JOBS"

echo "[arm64] 2/4 Building Windows ARM64 helper binaries..."
printf 'LIBRARY newdev.dll\nEXPORTS\nUpdateDriverForPlugAndPlayDevicesW\n' > "$PREFIX/newdev.def"
llvm-dlltool -m arm64 -d "$PREFIX/newdev.def" -l "$PREFIX/lib/libnewdev.a"

clang++ -std=c++17 -O2 -municode -include initguid.h "$SRC/host/windows/maintenance.cpp" \
  -o "$HELPERS/deskport-maintenance.exe" -lrstrtmgr -lole32 -loleaut32 -luuid -ladvapi32
clang++ -O2 -municode "$SRC/host/windows/driver-setup.cpp" \
  -o "$HELPERS/deskport-driver-setup.exe" -L"$PREFIX/lib" -lsetupapi -lcfgmgr32 -lnewdev -ladvapi32 -luuid
clang++ -std=c++17 -O2 -municode "$SRC/host/windows/display-recovery.cpp" \
  -o "$HELPERS/deskport-display-recovery.exe" -lsetupapi -lcfgmgr32 -ladvapi32 -luuid -luser32 -lshell32 -lole32 -lwtsapi32
clang++ -std=c++17 -O2 -municode "$SRC/host/windows/display-service.cpp" \
  -o "$HELPERS/deskport-display-service.exe" -ladvapi32 -lwtsapi32 -lshell32 -lole32 -luuid
clang++ -std=c++17 -O2 -municode -mconsole "$SRC/host/windows/cli-shim.cpp" \
  -o "$HELPERS/deskport-cli.exe"

echo "[arm64] 3/4 Building pinned libdatachannel v0.24.1..."
if [ ! -f "$PREFIX/lib/cmake/LibDataChannel/LibDataChannelConfig.cmake" ]; then
  if [ ! -d "$HOST_ROOT/libdatachannel" ]; then
    git clone --quiet --branch v0.24.1 https://github.com/paullouisageneau/libdatachannel.git "$HOST_ROOT/libdatachannel"
    git -C "$HOST_ROOT/libdatachannel" submodule update --quiet --init --recursive
  fi
  grep -q '<algorithm>' "$HOST_ROOT/libdatachannel/src/configuration.cpp" || \
    sed -i '1i #include <algorithm>' "$HOST_ROOT/libdatachannel/src/configuration.cpp"
  cmake -S "$HOST_ROOT/libdatachannel" -B "$HOST_ROOT/libdatachannel-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib \
    -DBUILD_SHARED_LIBS=OFF -DUSE_NICE=OFF -DUSE_GNUTLS=OFF -DUSE_MBEDTLS=OFF \
    -DNO_EXAMPLES=ON -DNO_TESTS=ON -DNO_WEBSOCKET=ON -DNO_MEDIA=OFF \
    -DENABLE_WARNINGS_AS_ERRORS=OFF
  cmake --build "$HOST_ROOT/libdatachannel-build" --parallel "$JOBS"
  cmake --install "$HOST_ROOT/libdatachannel-build"
fi

echo "[arm64] 4/4 Building patched Sunshine host (ARM64 native)..."
SUNSHINE_SRC="$HOST_ROOT/sunshine-prepared"
SUNSHINE_BUILD="$HOST_ROOT/sunshine-build"
export BUILD_VERSION=2026.906.222525 BRANCH=deskport
FFLIB="$SUNSHINE_BUILD/_deps/ffmpeg/lib"
EXTRA="mfplat;ole32;strmiids;mfuuid;vpl;bcrypt;z"
[ -f "$FFLIB/libdav1d.a" ] && EXTRA="$(cygpath -m "$FFLIB/libdav1d.a");$EXTRA" || EXTRA="dav1d;$EXTRA"
[ -f "$FFLIB/libswresample.a" ] && EXTRA="$(cygpath -m "$FFLIB/libswresample.a");$EXTRA" || EXTRA="swresample;$EXTRA"

CMAKE_FF_ARGS=()
if [ -f "$FFLIB/libavcodec.a" ]; then
  CMAKE_FF_ARGS+=(-DFFMPEG_PREPARED_BINARIES="$(cygpath -m "$SUNSHINE_BUILD/_deps/ffmpeg")")
  CMAKE_FF_ARGS+=(-DFFMPEG_PLATFORM_LIBRARIES="$EXTRA")
fi
cmake -S "$(cygpath -m "$SUNSHINE_SRC")" -B "$(cygpath -m "$SUNSHINE_BUILD")" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_RC_COMPILER=windres \
  -DCMAKE_PREFIX_PATH="$(cygpath -m "$PREFIX");C:/msys64/clangarm64" \
  -DLibDataChannel_DIR="$(cygpath -m "$PREFIX/lib/cmake/LibDataChannel")" \
  "${CMAKE_FF_ARGS[@]}" \
  -DBUILD_DOCS=OFF -DBUILD_TESTS=OFF -DSUNSHINE_ENABLE_TRAY=OFF \
  -DSUNSHINE_ENABLE_CUDA=OFF -DSUNSHINE_ASSETS_DIR=assets
cmake --build "$(cygpath -m "$SUNSHINE_BUILD")" --target sunshine --parallel "$JOBS"

echo "[arm64] Build complete."
