{ lib, stdenv, cmake, ninja, kdePackages, zlib, runtimeDeps, qmlPackages }:
let
  projectLine = lib.findFirst (lib.hasPrefix "project(cald3 VERSION ")
    (throw "Cannot read CALD3 version from CMakeLists.txt")
    (lib.splitString "\n" (builtins.readFile ../CMakeLists.txt));
  version = builtins.elemAt (lib.splitString " " projectLine) 2;
  webengine = kdePackages.qtwebengine;
  notices = builtins.toJSON (map (package: {
    name = lib.getName package;
    licenses = map (license: {
      name = license.fullName or license.shortName or "See upstream";
      spdx = license.spdxId or null;
      url = license.url or null;
    }) (lib.toList (package.meta.license or []));
    homepage = package.meta.homepage or null;
  }) runtimeDeps);
in stdenv.mkDerivation {
  pname = "cald3";
  inherit version;
  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../CMakeLists.txt ../cald3config.h.in ../src/core ../src/app
      ../src/qml ../src/assets ../src/tool ../bench ../cmake
    ];
  };
  nativeBuildInputs = [ cmake ninja kdePackages.extra-cmake-modules kdePackages.wrapQtAppsHook ];
  buildInputs = lib.unique (runtimeDeps ++ qmlPackages ++ [ zlib ]);
  cmakeFlags = [ "-DBUILD_TESTING=OFF" "-DCMAKE_BUILD_TYPE=Release" "-DKDE_INSTALL_LIBEXECDIR=libexec" ];
  buildFlags = [ "cald" "cald-tool" ];
  qtWrapperArgs = [
    "--prefix" "QML_IMPORT_PATH" ":" (lib.makeSearchPath "lib/qt-6/qml" qmlPackages)
    "--prefix" "XDG_DATA_DIRS" ":" (lib.makeSearchPath "share" [ kdePackages.breeze-icons kdePackages.breeze ])
    "--set" "QTWEBENGINEPROCESS_PATH" "${webengine}/libexec/QtWebEngineProcess"
    "--set" "QTWEBENGINE_RESOURCES_PATH" "${webengine}/resources"
    "--set" "QTWEBENGINE_LOCALES_PATH" "${webengine}/qtwebengine_locales"
  ];
  postInstall = ''
    mkdir -p $out/share/doc/cald3
    cp ${../packaging/THIRD-PARTY.md} $out/share/doc/cald3/THIRD-PARTY.md
    printf '%s\n' ${lib.escapeShellArg notices} > $out/share/doc/cald3/dependencies.json
  '';
  meta = {
    description = "Offline native reader for a user-supplied CALD3 dictionary";
    mainProgram = "cald";
    platforms = [ "x86_64-linux" ];
  };
}
