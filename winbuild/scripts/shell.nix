# Linux build-time tools only. None of these are required by Windows users.
# Pin the cross-compilation host Qt to 6.11.1 (matching winbuild/inputs.json)
# independently of the Linux NixOS 26.11 / Qt 6.12 pin in ../../flake.lock.
let
  pkgs = import (builtins.fetchTarball {
    url = "https://github.com/NixOS/nixpkgs/archive/93108a538f079596c9a16c72cf03e9322782b6dd.tar.gz";
    sha256 = "sha256-J9oC0bKnkXUrMegqRTXVkyDFJ0gn2U/Qpoo9HgGMQmA=";
  }) { system = "x86_64-linux"; };
  cross = pkgs.pkgsCross.mingwW64;
  qtHost = pkgs.buildEnv {
    name = "deskport-windows-qt-host";
    paths = with pkgs.qt6; [
      qtbase qtbase.dev qtdeclarative qtdeclarative.dev
      qtshadertools qtshadertools.dev qtsvg qtsvg.dev qttools qttools.dev
    ];
    ignoreCollisions = true;
  };
in pkgs.mkShell {
  packages = [
    cross.buildPackages.gcc cross.buildPackages.binutils
    pkgs.cmake pkgs.ninja pkgs.pkg-config pkgs.python3 pkgs.perl pkgs.git
    pkgs.nodejs pkgs.meson pkgs.nasm pkgs.yasm pkgs.wget pkgs.curl
    pkgs.p7zip pkgs.unzip pkgs.zip pkgs.file pkgs.which pkgs.gnumake
    pkgs.gnupatch pkgs.autoconf pkgs.automake pkgs.libtool pkgs.util-linux
    pkgs.coreutils pkgs.nsis pkgs.msitools pkgs.osslsigncode pkgs.xxd
    pkgs.imagemagick pkgs.zstd
  ];
  # Toolchain notices come from the sources of the locked toolchain itself.
  shellHook = ''
    export QT_HOST_PATH=${qtHost}
    export NIX_HOST_QT=${qtHost}
    export GCC_SOURCE=${cross.buildPackages.gcc.cc.src}
    export MINGW_W64_SOURCE=${cross.windows.mingw_w64.src}
    export NSIS_SOURCE=${pkgs.nsis.src}
    export MCFGTHREAD_SOURCE=${cross.windows.mcfgthreads.src}
  '';
}
