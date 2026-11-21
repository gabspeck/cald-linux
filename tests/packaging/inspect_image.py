#!/usr/bin/env python3
"""Inspect the actual SquashFS payload and validate the app's metadata."""
import argparse
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    image = args.image.resolve()
    with image.open("rb") as stream:
        header = stream.read(64)
    assert header[:5] == b"\x7fELF\x02" and header[8:11] == b"AI\x02", "Expected a 64-bit type-2 AppImage"
    offset = struct.unpack_from("<Q", header, 40)[0] + struct.unpack_from("<H", header, 58)[0] * struct.unpack_from("<H", header, 60)[0]

    def squash(*argv):
        return subprocess.check_output(["unsquashfs", "-o", str(offset), *argv, str(image)], text=True)

    listing = squash("-lls")
    paths = [line.split("squashfs-root/", 1)[1].split(" -> ", 1)[0]
             for line in listing.splitlines() if "squashfs-root/" in line]
    native = next(path.split("/share/metainfo/", 1)[0] for path in paths
                  if path.endswith("/share/metainfo/io.gabriels.cald3.metainfo.xml"))
    required = ["AppRun", "entrypoint", "io.gabriels.cald3.desktop", ".DirIcon",
                f"{native}/bin/cald", f"{native}/bin/cald-tool", f"{native}/libexec/cald-gui",
                f"{native}/share/doc/cald3/THIRD-PARTY.md", f"{native}/share/doc/cald3/dependencies.json"]
    for path in required:
        assert path in paths, f"Missing payload: {path}"
    for license_file in ("nix-appimage-MIT.txt", "type2-runtime-MIT.txt"):
        assert any(path.endswith("/share/doc/cald3-appimage/" + license_file) for path in paths), license_file
    for suffix in ("/libexec/QtWebEngineProcess", "/resources/qtwebengine_resources.pak",
                   "/qtwebengine_locales/en-US.pak", "/sqldrivers/libqsqlite.so",
                   "/platforms/libqwayland.so", "/multimedia/libffmpegmediaplugin.so",
                   "/qml/org/kde/kirigami/qmldir", "/qml/QtQuick/Pdf/qmldir"):
        assert any(path.endswith(suffix) for path in paths), f"Missing runtime family: {suffix}"
    for path in paths:
        assert not re.search(r"/(CALD3|cald_native|test-install)/", path), path
        if path.startswith(native + "/"):
            # Dependencies can legitimately ship their own build support files.
            assert "/build/" not in path and "/tests/" not in path, path
            assert not path.endswith((".cidx", ".sqlite")), path
            assert not Path(path).name.startswith(("tst_", "cald-bench")), path
    with tempfile.TemporaryDirectory(prefix="cald-image-metadata-") as directory:
        for relative, validator in (
            ("share/applications/io.gabriels.cald3.desktop", ["desktop-file-validate"]),
            ("share/metainfo/io.gabriels.cald3.metainfo.xml", ["appstreamcli", "validate", "--no-net", "--override=url-homepage-missing=info"]),
        ):
            path = Path(directory) / Path(relative).name
            content = subprocess.check_output(["unsquashfs", "-o", str(offset), "-cat", str(image), f"{native}/{relative}"])
            path.write_bytes(content)
            subprocess.run(validator + [str(path)], check=True)
    print(json.dumps({"ok": True, "size_bytes": image.stat().st_size, "payload_entries": len(paths),
                      "native_payload": native, "metadata_validated": True,
                      "runtime_families_present": True, "local_data_excluded": True}))


if __name__ == "__main__":
    main()
