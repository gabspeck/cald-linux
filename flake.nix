{
  description = "Cambridge Advanced Learner's Dictionary 3 for Linux (Qt 6, QML, Kirigami)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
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
