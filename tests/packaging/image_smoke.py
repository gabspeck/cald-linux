#!/usr/bin/env python3
"""Run under a private dbus-run-session; never contact the user's CALD instance."""
import argparse
import json
import os
from pathlib import Path
import signal
import subprocess
import tempfile
import time


def main():
    parser = argparse.ArgumentParser()
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--image", type=Path)
    source.add_argument("--native-prefix", type=Path)
    parser.add_argument("--corpus", required=True, type=Path)
    parser.add_argument("--desktop", action="store_true", help="Use the host's normal platform instead of offscreen")
    parser.add_argument("--extract-and-run", action="store_true", help="Request the runtime's FUSE-free launch mode")
    args = parser.parse_args()
    corpus = args.corpus.resolve()
    environment = os.environ.copy()
    for name in ("QML_IMPORT_PATH", "QML2_IMPORT_PATH", "QT_PLUGIN_PATH", "NIXPKGS_QT6_QML_IMPORT_PATH",
                 "QTWEBENGINEPROCESS_PATH", "QTWEBENGINE_RESOURCES_PATH", "QTWEBENGINE_LOCALES_PATH",
                 "QTWEBENGINE_DISABLE_SANDBOX", "QTWEBENGINE_CHROMIUM_FLAGS", "LD_LIBRARY_PATH",
                 "QT_QUICK_BACKEND", "QSG_RHI_BACKEND"):
        environment.pop(name, None)
    environment["PATH"] = "/run/current-system/sw/bin:/usr/bin:/bin"
    environment["XDG_DATA_DIRS"] = "/usr/local/share:/usr/share"
    environment["QT_FORCE_STDERR_LOGGING"] = "1"
    if not args.desktop:
        environment["QT_QPA_PLATFORM"] = "offscreen"
    with tempfile.TemporaryDirectory(prefix="cald image smoke ") as directory:
        root = Path(directory)
        for variable, folder in (("XDG_CONFIG_HOME", "config"), ("XDG_DATA_HOME", "data"),
                                 ("XDG_CACHE_HOME", "cache"), ("XDG_STATE_HOME", "state")):
            environment[variable] = str(root / folder)
        if args.image:
            moved = root / "moved image.AppImage"
            # Copy rather than retaining a symlink into the developer's build tree.
            import shutil
            shutil.copy2(args.image.resolve(), moved)
            command = [str(moved)]
            if args.extract_and_run:
                command.append("--appimage-extract-and-run")
            tool = command + ["--tool"]
        else:
            prefix = args.native_prefix.resolve()
            command = [str(prefix / "bin/cald")]
            tool = [str(prefix / "bin/cald-tool")]

        def run(argv, **kwargs):
            return subprocess.run(argv, cwd=root, env=environment, text=True,
                                  capture_output=True, timeout=180, **kwargs)

        def call(method, *arguments):
            return run(["busctl", "--user", "call", "org.freedesktop.DBus", "/org/freedesktop/DBus",
                        "org.freedesktop.DBus", method, "s", "io.gabriels.cald3", *arguments])

        build = run(tool + ["--corpus", str(corpus), "build-index"])
        assert build.returncode == 0, build.stderr
        smoke = run(tool + ["--corpus", str(corpus), "smoke-test"])
        assert smoke.returncode == 0, smoke.stderr
        # The host's appimage-run prints extraction/cache messages to stdout.
        json_start = smoke.stdout.find("{")
        assert json_start >= 0, smoke.stdout
        report = json.loads(smoke.stdout[json_start:])
        assert report["ok"], smoke.stdout
        explicit = run(tool + ["--corpus", str(corpus), "--index", report["index"], "smoke-test"])
        assert explicit.returncode == 0, explicit.stderr
        assert json.loads(explicit.stdout[explicit.stdout.find("{"):])["ok"], explicit.stdout
        bad = run(tool + ["--corpus", str(root / "missing corpus"), "smoke-test"])
        assert bad.returncode == 66, (bad.returncode, bad.stderr)
        with open(root / "gui.log", "w+") as log:
            primary = subprocess.Popen(command + ["--corpus", str(corpus), "--lookup", "dictionary"],
                                       cwd=root, env=environment, stdout=log, stderr=log, start_new_session=True)
            try:
                deadline = time.monotonic() + 90
                owner = None
                while time.monotonic() < deadline and primary.poll() is None:
                    reply = call("GetNameOwner")
                    if reply.returncode == 0:
                        owner = reply.stdout
                        break
                    time.sleep(0.2)
                assert owner, "The packaged GUI did not acquire its service"
                time.sleep(2)
                assert primary.poll() is None, f"GUI exited while loading QML (exit {primary.returncode})"
                forwarded = run(command + ["--lookup", "cat", "--quickfind"])
                assert forwarded.returncode == 0, forwarded.stderr
                assert call("GetNameOwner").stdout == owner, "Second invocation replaced the service owner"
                quit_reply = run(["busctl", "--user", "call", "io.gabriels.cald3", "/MainApplication",
                                  "org.qtproject.Qt.QCoreApplication", "quit"])
                assert quit_reply.returncode == 0, quit_reply.stderr
                assert primary.wait(timeout=30) == 0, "Packaged GUI did not exit normally"
            finally:
                if primary.poll() is None:
                    os.killpg(primary.pid, signal.SIGTERM)
                    primary.wait(timeout=15)
                log.seek(0)
                messages = log.read()
                print(messages)
            for failure in ("failed to load component", "is not installed", "Could not load the Qt platform plugin"):
                assert failure not in messages, messages
        print(json.dumps({"ok": True, "mode": "desktop" if args.desktop else "offscreen",
                          "maintenance_smoke": True, "maintenance_error_exit": True,
                          "gui_started": True, "second_invocation_forwarded": True,
                          "extract_and_run_requested": args.extract_and_run,
                          "development_paths_scrubbed": True, "moved_path_with_spaces": bool(args.image)}))


if __name__ == "__main__":
    main()
