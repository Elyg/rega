{
  description = "rega — terminal image viewer (C++20 + FTXUI + OpenEXR)";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs =
    {
      self,
      nixpkgs,
      flake-utils,
    }:
    let
      # Nix builds have no tags; identify them by commit instead. A release passes its tag
      # in: REGA_VERSION=0.1.0 nix build --impure .#static (getEnv is "" when pure).
      version =
        let
          tag = builtins.getEnv "REGA_VERSION";
        in
        if tag != "" then tag else "git-${self.shortRev or self.dirtyShortRev or "dev"}";

      # pkgsStatic libraries aren't in the binary cache, so `.#static` compiles them from
      # source; skip their test suites (rega's own still run). Non-static packages are
      # left untouched so they keep coming from the cache.
      skipStaticDepTests =
        final: prev:
        let
          noTests =
            name: extra:
            if prev.stdenv.hostPlatform.isStatic then
              prev.${name}.overrideAttrs (old: { doCheck = false; } // extra old)
            else
              prev.${name};
          flags = fs: old: { cmakeFlags = (old.cmakeFlags or [ ]) ++ fs; };
          none = _: { };
          # catch2 is only there for the tests. The static stdenv moves buildInputs into
          # propagatedBuildInputs, so drop it from both.
          noCatch2 =
            old:
            let
              keep = builtins.filter (p: (p.pname or "") != "catch2");
            in
            {
              buildInputs = keep (old.buildInputs or [ ]);
              propagatedBuildInputs = keep (old.propagatedBuildInputs or [ ]);
            };
        in
        {
          fmt = noTests "fmt" (flags [ "-DFMT_TEST=OFF" ]);
          spdlog = noTests "spdlog" (old: flags [ "-DSPDLOG_BUILD_TESTS=OFF" ] old // noCatch2 old);
          cli11 = noTests "cli11" (old: flags [ "-DCLI11_BUILD_TESTS=OFF" ] old // noCatch2 old);
          libdeflate = noTests "libdeflate" (flags [ "-DLIBDEFLATE_BUILD_TESTS=OFF" ]);
          imath = noTests "imath" (flags [ "-DBUILD_TESTING=OFF" ]);
          openexr = noTests "openexr" (flags [ "-DBUILD_TESTING=OFF" ]);
          # These derive their test build flags from doCheck.
          ftxui = noTests "ftxui" none;
          yaml-cpp = noTests "yaml-cpp" none;
          minizip-ng = noTests "minizip-ng" none;
          pystring = noTests "pystring" none;
        };
    in
    {
      overlays.default = final: prev: {
        rega = final.callPackage ./nix/package.nix { inherit version; };
      };
    }
    // flake-utils.lib.eachDefaultSystem (
      system:
      let
        pkgs = import nixpkgs {
          inherit system;
          overlays = [ skipStaticDepTests ];
        };
        hostLlvm = pkgs.llvmPackages_20;

        tools = with pkgs; [
          cmake
          ninja
          just
          conan
          git
          hostLlvm.clang-tools # clang-format / clang-tidy
          doxygen # just docs
        ];

        # The user guide (docs/): just guide, and the Pages workflow.
        guideTools = with pkgs; [
          mdbook
          mdbook-mermaid
        ];

        # Day to day: also the guide, ffmpeg for just guide-record, and what
        # `just package-gui` / `just windows-installer` use (icons, NSIS).
        devTools = tools ++ guideTools ++ [
          pkgs.ffmpeg
          pkgs.librsvg
          pkgs.nsis
        ];

        # `just package-gui` on Linux (an AppImage, quickrecord's way): the nix glibc and C++
        # runtime the build used go in, so it runs on hosts with older ones; the GL
        # dispatch libraries SDL3 loads are bundled, the drivers come from the host.
        appImageLibs = [
          "${pkgs.libglvnd}/lib/libGL.so.1"
          "${pkgs.libglvnd}/lib/libEGL.so.1"
          "${pkgs.libglvnd}/lib/libGLX.so.0"
          "${pkgs.libglvnd}/lib/libOpenGL.so.0"
          "${pkgs.libglvnd}/lib/libGLdispatch.so.0"
          # linuxdeploy leaves it to the host, but nixpkgs' SDL3 needs a newer one than
          # many hosts have (wl_display_create_queue_with_name: wayland 1.23).
          "${pkgs.wayland}/lib/libwayland-client.so.0"
        ];
        # rega plays no sound: SDL3 for the window, keyboard, mouse and file dialog. nixpkgs'
        # links every audio backend (and libusb, for game controllers) directly, and
        # linuxdeploy leaves JACK and ALSA to the host: the AppImage wouldn't start without them.
        # Its own test suite expects the audio it no longer has.
        sdl3Window =
          (pkgs.sdl3.override {
            alsaSupport = false;
            jackSupport = false;
            pipewireSupport = false;
            pulseaudioSupport = false;
            libusbSupport = false;
          }).overrideAttrs
            { doCheck = false; };
        appImageSetup = pkgs.lib.optionalString pkgs.stdenv.hostPlatform.isLinux ''
          export GLIBC_LIB_PATH="${pkgs.glibc.out}/lib"
          export GCC_LIB_PATH="${pkgs.stdenv.cc.cc.lib}/lib"
          export APPIMAGE_LIBS_ARGS="${
            builtins.concatStringsSep " " (map (l: "--library ${l}") appImageLibs)
          }"
          # linuxdeploy into .sdk/tools, extracted so it runs without FUSE.
          if [ ! -e "$PWD/.sdk/tools/linuxdeploy" ]; then
            ( set -e
              mkdir -p "$PWD/.sdk/tools"
              tmp=$(mktemp -d)
              curl -fsSL "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$(uname -m).AppImage" -o "$tmp/linuxdeploy.AppImage"
              chmod +x "$tmp/linuxdeploy.AppImage"
              (cd "$tmp" && ./linuxdeploy.AppImage --appimage-extract >/dev/null)
              rm -rf "$PWD/.sdk/tools/linuxdeploy-root"
              mv "$tmp/squashfs-root" "$PWD/.sdk/tools/linuxdeploy-root"
              ln -sf "$PWD/.sdk/tools/linuxdeploy-root/AppRun" "$PWD/.sdk/tools/linuxdeploy"
              rm -rf "$tmp"
            ) || echo "linuxdeploy: download failed (only just package-gui needs it)" >&2
          fi
          export PATH="$PWD/.sdk/tools:$PATH"
        '';

        commonSetup = ''
          export SHELL_TYPE="host"
          export CONAN_HOME="''${CONAN_HOME:-$HOME/.conan2}"
        '';
        rega = pkgs.callPackage ./nix/package.nix { inherit version; };
      in
      {
        packages =
          {
            default = rega;
            rega = rega;
            # Attached to each release (release.yml), as the LGPL asks.
            ffmpeg-source = pkgs.callPackage ./nix/ffmpeg-source.nix { };
          }
          // pkgs.lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
            # Fully static musl binary: copy anywhere, no runtime deps.
            static = pkgs.pkgsStatic.callPackage ./nix/package.nix { inherit version; };
          };

        apps.default = flake-utils.lib.mkApp { drv = rega; };

        # Deps from nixpkgs instead of conan: what CI and `nix build` use. clang-tidy parses
        # this tree cleanly (on macOS the Apple-clang compile DB trips nix clang-tidy).
        devShells.ci = pkgs.mkShell {
          inputsFrom = [ rega ];
          packages = tools ++ [ pkgs.gtest ];
        };

        devShells.guide = pkgs.mkShellNoCC { packages = guideTools; };

        # The `ci` shell with clang: libFuzzer (-fsanitize=fuzzer) is clang's. What the
        # fuzz job in ci.yml builds the loader fuzz targets in.
        devShells.fuzz = (pkgs.mkShell.override { stdenv = hostLlvm.stdenv; }) {
          inputsFrom = [ rega ];
          packages = tools;
        };

        devShells.default =
          if pkgs.stdenv.hostPlatform.isDarwin then
            # On macOS build with Apple's clang (Xcode CLT) so binaries link against the system SDK.
            pkgs.mkShellNoCC {
              packages = devTools;
              shellHook = commonSetup + ''
                export CC=/usr/bin/clang
                export CXX=/usr/bin/clang++
                unset SDKROOT DEVELOPER_DIR
              '';
            }
          else
            (pkgs.mkShell.override { stdenv = hostLlvm.stdenv; }) {
              packages = devTools;
              # rega --gui's window: SDL3 from nixpkgs on Linux (conan's recipe wants the
              # distro's X11 / Wayland dev packages); macOS and Windows get it from conan.
              buildInputs = [ sdl3Window ];
              shellHook = commonSetup + appImageSetup + ''
                export CC=clang
                export CXX=clang++
                # find_package(SDL3) next to conan's packages (CMP0074).
                export SDL3_ROOT=${sdl3Window.dev}
              '';
            };
      }
    );
}
