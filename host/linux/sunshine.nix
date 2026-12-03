{
  pkgs,
  hostPatchInputs,
  memoryDiagnostics ? false,
}:
let
  inherit (pkgs) lib stdenv;

  # Pinned prebuilt FFmpeg matching the vendored Sunshine 2026.516.143833 source
  # and the Vulkan encoder lifetime backport in ffmpeg-vulkan-cbs.nix.
  buildDepsTag = "v2026.516.30821";
  ffmpegArch =
    {
      x86_64-linux = "Linux-x86_64";
      aarch64-linux = "Linux-aarch64";
    }
    .${stdenv.hostPlatform.system}
      or (throw "deskport-host: unsupported system ${stdenv.hostPlatform.system} for prebuilt ffmpeg");
  ffmpegPrebuilt = pkgs.fetchzip {
    url = "https://github.com/LizardByte/build-deps/releases/download/${buildDepsTag}/${ffmpegArch}-ffmpeg.tar.gz";
    hash =
      {
        x86_64-linux = "sha256-VT+4qP2FaizCoIBBbBkzbYw4YOvGhuBUoZxWL0IYVZo=";
        aarch64-linux = "sha256-X5v/GsJy8G3/LHW/8s0VAS0Vegr7JhZSqYotXL/s81o=";
      }
      .${stdenv.hostPlatform.system};
  };
  fixedFFmpeg = import ./ffmpeg-vulkan-cbs.nix {
    inherit pkgs;
    prebuilt = ffmpegPrebuilt;
  };
  vendoredSource = pkgs.runCommand "deskport-sunshine-vendored-source" { } ''
    mkdir -p "$out"
    tar -xzf ${../vendor/sunshine-nix.tar.gz} --strip-components=1 -C "$out"
  '';
in
stdenv.mkDerivation {
  pname = "sunshine";
  version = "2026.516.143833";
  src = vendoredSource;

  NIX_CFLAGS_COMPILE = lib.optionalString memoryDiagnostics " -DDESKPORT_ENABLE_MEMORY_DIAGNOSTICS=1";

  # DeskPort manages the host headlessly: skip upstream's npm WebUI and tray
  # integration so the build remains independent of nixpkgs Sunshine drift.
  postPatch = ''
    substituteInPlace cmake/targets/common.cmake \
      --replace-fail 'find_program(NPM npm REQUIRED)' ""

    python3 - <<'PY'
from pathlib import Path
path = Path("cmake/packaging/common.cmake")
target = 'install(DIRECTORY "''${CMAKE_CURRENT_BINARY_DIR}/assets/web"\n        DESTINATION "''${SUNSHINE_ASSETS_DIR}")'
text = path.read_text()
assert text.count(target) == 1, "unexpected assets/web install anchor"
path.write_text(text.replace(target, "# web-ui assets skipped for DeskPort host", 1))
PY

    sed -i -E 's/set\(BOOST_VERSION "[^"]*"\)/set(BOOST_VERSION "${pkgs.boost.version}")/' \
      cmake/dependencies/Boost_Sunshine.cmake
    echo 'set(FETCH_CONTENT_BOOST_USED TRUE)' >> cmake/dependencies/Boost_Sunshine.cmake

    substituteInPlace cmake/packaging/linux.cmake \
      --replace-fail 'find_package(Systemd)' "" \
      --replace-fail 'find_package(Udev)' ""

    substituteInPlace packaging/linux/dev.lizardbyte.app.Sunshine.desktop \
      --replace-fail '/usr/bin/env systemctl start --u app-@PROJECT_FQDN@' 'sunshine'

    substituteInPlace packaging/linux/app-dev.lizardbyte.app.Sunshine.service.in \
      --replace-fail '/bin/sleep' '${lib.getExe' pkgs.coreutils "sleep"}'

    python3 ${hostPatchInputs}/scripts/apply-host-patches.py \
      --platform linux-nix --repo ${hostPatchInputs} .
  '';

  nativeBuildInputs = [
    pkgs.cmake
    pkgs.pkg-config
    (pkgs.python3.withPackages (ps: [
      ps.jinja2
      ps.setuptools
    ]))
    pkgs.wayland-scanner
    pkgs.shaderc
    pkgs.autoPatchelfHook
    pkgs.git
  ];

  buildInputs = [
    pkgs.boost
    pkgs.curl
    pkgs.miniupnpc
    pkgs.nlohmann_json
    pkgs.openssl
    pkgs.libopus
    pkgs.libdatachannel
    pkgs.vulkan-headers
    pkgs.avahi
    pkgs.libevdev
    pkgs.libpulseaudio
    pkgs.libx11
    pkgs.libxcb
    pkgs.libxfixes
    pkgs.libxrandr
    pkgs.libxtst
    pkgs.libxi
    pkgs.libxdmcp
    pkgs.libdrm
    pkgs.wayland
    pkgs.glib
    pkgs.libffi
    pkgs.libcap
    pkgs.pcre2
    pkgs.libuuid
    pkgs.libselinux
    pkgs.libsepol
    pkgs.libthai
    pkgs.libdatrie
    pkgs.libxkbcommon
    pkgs.libepoxy
    pkgs.libva
    pkgs.libvdpau
    pkgs.numactl
    pkgs.libgbm
    pkgs.amf-headers
    pkgs.svt-av1
    pkgs.vulkan-loader
    pkgs.pipewire
  ];

  runtimeDependencies = [
    pkgs.avahi
    pkgs.libgbm
    pkgs.libxrandr
    pkgs.libxcb
    pkgs.libglvnd
  ];

  cmakeFlags = [
    "-Wno-dev"
    (lib.cmakeBool "BOOST_USE_STATIC" false)
    (lib.cmakeBool "BUILD_DOCS" false)
    (lib.cmakeBool "BUILD_TESTS" false)
    (lib.cmakeBool "SUNSHINE_ENABLE_TRAY" false)
    (lib.cmakeBool "SUNSHINE_ENABLE_CUDA" false)
    (lib.cmakeFeature "SUNSHINE_PUBLISHER_NAME" "DeskPort")
    (lib.cmakeFeature "SUNSHINE_PUBLISHER_WEBSITE" "https://github.com/keithxc/deskport")
    (lib.cmakeFeature "SUNSHINE_PUBLISHER_ISSUE_URL" "https://github.com/keithxc/deskport/issues")
    (lib.cmakeFeature "FFMPEG_PREPARED_BINARIES" "${fixedFFmpeg}")
    (lib.cmakeBool "GLAD_SKIP_PIP_INSTALL" true)
    (lib.cmakeBool "UDEV_FOUND" true)
    (lib.cmakeBool "SYSTEMD_FOUND" true)
    (lib.cmakeFeature "UDEV_RULES_INSTALL_DIR" "lib/udev/rules.d")
    (lib.cmakeFeature "SYSTEMD_USER_UNIT_INSTALL_DIR" "lib/systemd/user")
    (lib.cmakeFeature "SYSTEMD_MODULES_LOAD_DIR" "lib/modules-load.d")
    (lib.cmakeFeature "SUNSHINE_EXECUTABLE_PATH" "${placeholder "out"}/bin/sunshine")
  ];

  env = {
    BUILD_VERSION = "2026.516.143833";
    BRANCH = "master";
    COMMIT = "";
  };

  buildFlags = [ "sunshine" ];

  installPhase = ''
    runHook preInstall
    cmake --install .
    runHook postInstall
  '';

  doInstallCheck = true;
  nativeInstallCheckInputs = [ pkgs.udevCheckHook ];

  meta = {
    description = "DeskPort embedded Linux session host derived from Sunshine";
    homepage = "https://github.com/LizardByte/Sunshine";
    license = lib.licenses.gpl3Only;
    mainProgram = "sunshine";
    platforms = [
      "x86_64-linux"
      "aarch64-linux"
    ];
  };
}
