{
  description = "DeskPort — remote desktop development client based on Moonlight";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/ddb397fda8b255035d717e1d2b9170f57a8edfc7";

  inputs.deskport-core = { url = "github:keithxc/deskport-core/ed4a79b466c1934c259f063f16ed913d00686200"; flake = false; };

  inputs.tsnetkit.url = "github:keithxc/tsnetkit/b69d095f6c1bc38863b4a95bd40ac202fd15b776";

  outputs = { self, nixpkgs, deskport-core, tsnetkit }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = nixpkgs.lib.genAttrs systems;
      packageFor = system: memoryDiagnostics:
        let
          pkgs = import nixpkgs { inherit system; };
          tsnetkitPkg = tsnetkit.packages.${system}.default;
          hostPatchInputs = pkgs.lib.fileset.toSource {
            root = ./.;
            fileset = pkgs.lib.fileset.unions [
              ./host/series
              ./host/common
              ./host/browser
              ./host/linux/vulkan-driver-lifetime.h
              ./host/overlays
              ./scripts/apply-host-patches.py
            ];
          };
          defaultSessionHost = import ./host/linux/sunshine.nix {
            inherit pkgs hostPatchInputs memoryDiagnostics;
          };
        in pkgs.lib.makeOverridable ({ sessionHost ? defaultSessionHost }: pkgs.stdenv.mkDerivation {
          pname = "deskport";
          version = "2.9.8";
          src = pkgs.lib.cleanSourceWith {
            src = pkgs.lib.cleanSource self;
            # Documentation, CI edits and the vendored macOS prebuilts do not
            # change the Linux client binary.
            filter = path: type: !(builtins.elem (baseNameOf path) [
              ".github" "docs" "AGENTS.md" "README.md"
              "flake.nix" "flake.lock" "sunshine.nix" "libs"
              # Isolated desktop test drivers/tool staging are not app runtime.
              "run-linux-desktop-lifecycle.py" "test-linux-desktop-lifecycle.py"
              "prepare-linux-desktop-media.py"
              "test-browser-native.py" "test-browser-native.mjs"
              # Portable-only launchers are checked by the package VM scenarios.
              "package-linux-container.sh"
            ]);
          };
          # Every third-party dependency is vendored in this repository; only the
          # shared core is still a submodule, so it comes from its own input.
          postUnpack = ''
            mkdir -p "$sourceRoot/shared/deskport-core"
            cp -R --no-preserve=mode ${deskport-core}/. "$sourceRoot/shared/deskport-core/"
          '';
          nativeBuildInputs = [
            pkgs.qt6.qmake
            pkgs.qt6.wrapQtAppsHook
            pkgs.pkg-config
            pkgs.vulkan-headers
            pkgs.python3
            pkgs.qt6.qttools
          ];
          buildInputs = [
            pkgs.SDL2
            pkgs.SDL2_ttf
            pkgs.ffmpeg
            pkgs.libopus
            pkgs.libplacebo
            pkgs.qt6.qtdeclarative
            pkgs.qt6.qtsvg
            pkgs.openssl
            pkgs.alsa-lib
            pkgs.libpulseaudio
            pkgs.libva
            pkgs.libvdpau
            pkgs.libxkbcommon
            pkgs.qt6.qtwayland
            pkgs.wayland
            pkgs.libdrm
            pkgs.pipewire
            pkgs.libxrandr
            pkgs.libx11
            tsnetkitPkg
          ];
          TSNETKIT_PREFIX = "${tsnetkitPkg}";
          qmakeFlags = [ "CONFIG+=disable-prebuilts" ];
          preBuild = ''
            python3 tests/test-live-rate-fallback.py
            python3 scripts/sync-icons.py --check
            python3 scripts/sync-translations.py --check
            python3 tests/test-browser-translations.py
            python3 tests/test-translations.py
            python3 shared/deskport-core/tests/test_workspace.py --qt-header app/backend/workspaceresolution.h
          '';
          postInstall = ''
            mkdir -p "$out/libexec" "$out/share/doc/deskport/licenses"
            cp LICENSE COPYING "$out/share/doc/deskport/licenses/"
            cp "${tsnetkitPkg}/share/tsnetkit/licenses/THIRD_PARTY_NOTICES.md" \
              "$out/share/doc/deskport/licenses/TSNetKit-THIRD_PARTY_NOTICES.md"
            if [ -f TEST_BUILD_ID ]; then
              mkdir -p "$out/share/deskport"
              cp TEST_BUILD_ID "$out/share/deskport/TEST_BUILD_ID"
            fi
            ln -s ${sessionHost}/bin/sunshine "$out/libexec/deskport-host"
            cat > "$out/share/applications/io.github.keithxc.DeskPort.display.desktop" <<EOF
            [Desktop Entry]
            Type=Application
            Name=DeskPort virtual display permission
            Exec=$out/libexec/deskport-display
            NoDisplay=true
            X-KDE-Wayland-Interfaces=zkde_screencast_unstable_v1
            EOF
          '';
          postFixup = ''
            # NixOS KWin unwraps executable paths; upstream KWin uses /proc/pid/exe.
            # Provide an exact entry for each, without disabling permission checks.
            cp "$out/share/applications/io.github.keithxc.DeskPort.display.desktop" \
              "$out/share/applications/io.github.keithxc.DeskPort.display-native.desktop"
            substituteInPlace "$out/share/applications/io.github.keithxc.DeskPort.display-native.desktop" \
              --replace-fail "$out/libexec/deskport-display" "$out/libexec/.deskport-display-wrapped"
          '';
          meta = {
            description = "Experimental remote desktop development client based on Moonlight";
            homepage = "https://github.com/keithxc/deskport";
            changelog = "https://github.com/keithxc/deskport/blob/main/docs/ROADMAP.md";
            license = {
              fullName = "GNU General Public License v3.0 + NO CLAUDE Exclusion";
              shortName = "GPL-3.0-No-Claude";
              spdxId = "LicenseRef-GPL-3.0-No-Claude";
              url = "https://github.com/keithxc/deskport/blob/main/LICENSE";
              redistributable = true;
            };
            mainProgram = "deskport";
            platforms = systems;
            maintainers = [ ];
          };
          passthru = { inherit sessionHost; };
        }) { };
      # Experimental Seamless sidecar on its own, for native Linux debugging
      # without building the Moonlight client or the patched session host.
      seamlessHostFor = system:
        let pkgs = import nixpkgs { inherit system; };
        in pkgs.stdenv.mkDerivation {
          pname = "deskport-seamless-host";
          version = "0.0.0-m3";
          src = pkgs.lib.fileset.toSource {
            root = ./.;
            fileset = pkgs.lib.fileset.unions [ ./host/linux/seamless ./app/seamless ];
          };
          nativeBuildInputs = [ pkgs.qt6.qtbase pkgs.qt6.wrapQtAppsHook ];
          buildInputs = [ pkgs.qt6.qtbase pkgs.qt6.qtwayland pkgs.wayland ];
          configurePhase = ''
            runHook preConfigure
            qmake PREFIX=$out host/linux/seamless/seamless.pro
            runHook postConfigure
          '';
          meta.platforms = systems;
        };
      # Debug server bundle: the sidecar plus a small launcher catalog of
      # software-rendered (wl_shm) applications. weston-terminal binds lower
      # wl_seat versions; foot requires wl_seat v5, which QtWaylandCompositor
      # (hard-coded v4) does not provide. The GTK 3 apps exercise xdg_popup.
      seamlessLabServerFor = system:
        let
          pkgs = import nixpkgs { inherit system; };
          host = seamlessHostFor system;
          apps = {
            terminal = "${pkgs.weston}/bin/weston-terminal";
            editor = "${pkgs.mousepad}/bin/mousepad";
            calculator = "${pkgs.galculator}/bin/galculator";
          };
          appArgs = pkgs.lib.concatStringsSep " "
            (pkgs.lib.mapAttrsToList (id: program: "--app ${id}=${program}") apps);
        in pkgs.writeShellScriptBin "seamless-lab-server" ''
          export PATH=${pkgs.lib.makeBinPath [ pkgs.weston ]}:$PATH
          # The launcher catalog is stream-only; --self-test runs without it.
          for argument in "$@"; do
            [ "$argument" = -- ] && break
            if [ "$argument" = --stream ]; then
              exec ${host}/libexec/deskport-seamless-host ${appArgs} "$@"
            fi
          done
          exec ${host}/libexec/deskport-seamless-host "$@"
        '';
    in {
      overlays.mutterStreamLifetime = import ./host/linux/mutter-stream-lifetime-overlay.nix;
      packages = forAllSystems (system: {
        default = packageFor system false;
        diagnostics = packageFor system true;
        deskport = self.packages.${system}.default;
        seamless-host = seamlessHostFor system;
        seamless-lab-server = seamlessLabServerFor system;
      });
      apps = forAllSystems (system: {
        default = {
          type = "app";
          program = "${self.packages.${system}.default}/bin/deskport";
        };
      });
      devShells = forAllSystems (system:
        let pkgs = import nixpkgs { inherit system; };
        in { default = pkgs.mkShell {
          inputsFrom = [ self.packages.${system}.default ];
          packages = [ pkgs.git pkgs.python3 pkgs.desktop-file-utils pkgs.lsof pkgs.dbus pkgs.libdatachannel pkgs.nlohmann_json ];
        }; }) // {
          aarch64-darwin.default =
            let
              pkgs = import nixpkgs { system = "aarch64-darwin"; };
              tsnetkitPkg = tsnetkit.packages."aarch64-darwin".default;
            in pkgs.mkShellNoCC {
              packages = with pkgs; [
                qt6.qtbase qt6.qtdeclarative qt6.qtshadertools qt6.qtsvg qt6.qttools
                cmake pkg-config python3 git gnumake nodejs openssl libopus miniupnpc icu boost libdatachannel
                tsnetkitPkg
              ];
              # Apple SDK/compiler and signing use the installed Xcode/Aqua
              # session. Third-party tools and libraries come from this lock.
              shellHook = ''
                export DEVELOPER_DIR="''${DESKPORT_DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
                export DESKPORT_NIX_DEPS=1
                export TSNETKIT_PREFIX="${tsnetkitPkg}"
                export PATH="${pkgs.lib.makeBinPath [ pkgs.qt6.qtbase pkgs.qt6.qttools pkgs.cmake pkgs.pkg-config pkgs.python3 pkgs.git pkgs.gnumake pkgs.nodejs ]}:/usr/bin:/bin:/usr/sbin:/sbin:/run/current-system/sw/bin:/nix/var/nix/profiles/default/bin"
                export DESKPORT_QT_BIN=${pkgs.qt6.qtbase}/bin
                export DESKPORT_QML_IMPORT_PATH=${pkgs.qt6.qtdeclarative}/lib/qt-6/qml
                export DESKPORT_QML_CACHEGEN=${pkgs.qt6.qtdeclarative}/libexec/qmlcachegen
                export DESKPORT_QT_PLUGIN_PATH="${pkgs.qt6.qtbase}/lib/qt-6/plugins:${pkgs.qt6.qtsvg}/lib/qt-6/plugins"
                export QML_IMPORT_PATH="$DESKPORT_QML_IMPORT_PATH"
                export QT_PLUGIN_PATH="$DESKPORT_QT_PLUGIN_PATH"
                export DESKPORT_QML_SCANNER=${pkgs.qt6.qtdeclarative}/libexec/qmlimportscanner
                export DESKPORT_OPENSSL_ROOT=${pkgs.openssl.dev}
                export DESKPORT_OPUS_ROOT=${pkgs.libopus.dev}
                export DESKPORT_ICU_ROOT=${pkgs.icu.dev}
                export DESKPORT_BOOST_VERSION=${pkgs.boost.version}
                export DESKPORT_CMAKE_PREFIX_PATH="${pkgs.openssl.dev};${pkgs.openssl.out};${pkgs.libopus.dev};${pkgs.libopus};${pkgs.miniupnpc};${pkgs.icu.dev};${pkgs.icu};${pkgs.boost.dev};${pkgs.boost};${pkgs.libdatachannel}"
              '';
            };
        };
    };
}
