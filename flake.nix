{
  description = "Cambridge Advanced Learner's Dictionary 3 for Linux (Qt 6, QML, Kirigami)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  inputs.nix-appimage.url = "github:ralismark/nix-appimage";
  inputs.nix-appimage.inputs.nixpkgs.follows = "nixpkgs";

  outputs = { self, nixpkgs, nix-appimage }:
    let
      systems = [ "x86_64-linux" ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
      # Build and runtime dependencies, shared by the dev shell and the package.
      deps = pkgs: with pkgs.kdePackages; [
        qtbase qtdeclarative qtmultimedia qtwebengine qtsvg qtwayland
        kirigami kirigami-addons kcoreaddons kconfig kdbusaddons ki18n kcolorscheme kwindowsystem
        qqc2-desktop-style breeze-icons breeze
        pkgs.zlib
      ];
      # Packages that install QML modules. kirigami is a wrapper whose QML
      # files are in its unwrapped output.
      qmlDeps = pkgs: with pkgs.kdePackages; [
        qtbase qtdeclarative qtmultimedia qtwebengine qtwayland
        kirigami.unwrapped kirigami-addons kcoreaddons kconfig ki18n kitemmodels
        qqc2-desktop-style sonnet
      ];
    in {
      packages = forAll (pkgs:
        let
          native = pkgs.callPackage ./nix/package.nix {
            runtimeDeps = deps pkgs;
            qmlPackages = qmlDeps pkgs;
          };
          patchedBundler = pkgs.applyPatches {
            name = "nix-appimage-cald3";
            src = nix-appimage;
            patches = [ ./packaging/nix-appimage-store-mount.patch ];
          };
          imageFonts = pkgs.makeFontsConf {
            fontDirectories = [ pkgs.dejavu_fonts ];
          };
          entrypoint = pkgs.runCommand "cald3-appimage-entrypoint-${native.version}" { } ''
            mkdir -p $out/bin $out/share
            cat > $out/bin/cald <<'EOF'
            #!${pkgs.runtimeShell}
            export FONTCONFIG_FILE=${imageFonts}
            # NixOS binfmt/appimage-run may forward this runtime flag to AppRun.
            if [ "''${1-}" = --appimage-extract-and-run ]; then
              shift
            fi
            if [ "''${1-}" = --tool ]; then
              shift
              exec ${native}/bin/cald-tool "$@"
            fi
            exec ${native}/bin/cald "$@"
            EOF
            chmod +x $out/bin/cald
            cp -r ${native}/share/applications ${native}/share/icons $out/share/
            mkdir -p $out/share/doc/cald3-appimage
            cp ${nix-appimage}/LICENCE $out/share/doc/cald3-appimage/nix-appimage-MIT.txt
            cp ${nix-appimage.inputs.appimage-type2-runtime}/LICENSE $out/share/doc/cald3-appimage/type2-runtime-MIT.txt
          '';
        in {
          cald3 = native;
          default = native;
          appimage = nix-appimage.lib.${pkgs.stdenv.hostPlatform.system}.mkAppImage {
            program = "${entrypoint}/bin/cald";
            name = "CALD3-${native.version}-x86_64.AppImage";
            apprun = (pkgs.pkgsStatic.callPackage "${patchedBundler}/appruns/userns-chroot" { }).overrideAttrs (_: {
              buildCommand = ''
                mkdir -p $out/mountroot
                cp ${patchedBundler}/appruns/userns-chroot/main.c main.c
                substituteInPlace main.c --replace-fail \
                  'die_if(mount(nix_from, nix_to, "none", MS_BIND | MS_REC, 0) < 0, "mount %s -> %s", nix_from, nix_to);' \
                  'cald_bind_store_union(nix_from, nix_to);'
                $CC -D_GNU_SOURCE -include ${./packaging/store-union.h} main.c -o $out/AppRun
              '';
            });
          };
        });
      devShells = forAll (pkgs: {
        default = pkgs.mkShell {
          packages = deps pkgs ++ (with pkgs; [
            cmake ninja pkg-config kdePackages.extra-cmake-modules kdePackages.qttools
            gdb appstream desktop-file-utils
          ]);
          # Lets an uninstalled build find QML modules, Qt plugins and icons.
          shellHook = ''
            export QML_IMPORT_PATH=${pkgs.lib.makeSearchPath "lib/qt-6/qml" (qmlDeps pkgs)}
            export QT_PLUGIN_PATH=${pkgs.lib.makeSearchPath "lib/qt-6/plugins" (qmlDeps pkgs ++ deps pkgs)}
            export XDG_DATA_DIRS=${pkgs.lib.makeSearchPath "share" [ pkgs.kdePackages.breeze-icons pkgs.kdePackages.breeze ]}''${XDG_DATA_DIRS:+:$XDG_DATA_DIRS}
          '';
        };
      });
    };
}
