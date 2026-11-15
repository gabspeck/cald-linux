"""Application entry point; imports Qt only when launching the interface."""

import argparse
import sys
import json
from pathlib import Path


def main(argv=None):
    parser = argparse.ArgumentParser(description="CALD3 native dictionary")
    parser.add_argument("--smoke-test", action="store_true", help="check Qt modules and open/close a native window")
    parser.add_argument("--corpus", type=Path, help="original CALD3 directory")
    parser.add_argument("--index", type=Path, help="derived search cache outside the corpus")
    parser.add_argument("--lookup", help="look up text, forwarding to the running application when present")
    parser.add_argument("--clipboard", action="store_true", help="activate the dictionary and look up clipboard text")
    parser.add_argument("--quickfind", action="store_true", help="show the lookup in the compact QUICKfind window")
    integrity = parser.add_mutually_exclusive_group()
    integrity.add_argument("--manifest", action="store_true", help="print original-file checksums as JSON")
    integrity.add_argument("--verify-manifest", type=Path, help="verify original files against a JSON manifest")
    integrity.add_argument("--validate", action="store_true", help="validate all corpus collections and known XML references")
    integrity.add_argument("--build-index", type=Path, help="build a disposable search database outside the corpus")
    integrity.add_argument("--full-check", type=Path, metavar="REPORT", help="run the full-corpus acceptance checks and write a JSON report")
    integrity.add_argument("--rebuild-thesaurus", type=Path, help="export reconstructed missing SMART pages and their provenance outside the corpus")
    desktop = parser.add_mutually_exclusive_group()
    desktop.add_argument("--install-desktop-entry", action="store_true", help="add CALD3 to your desktop's application menu")
    desktop.add_argument("--uninstall-desktop-entry", action="store_true", help="remove the application menu entry")
    parser.add_argument("--resource-manifest", type=Path, help="write resource SHA-256 records as JSON Lines during validation")
    args = parser.parse_args(argv)
    try:
        if args.install_desktop_entry or args.uninstall_desktop_entry:
            from . import desktop
            print(json.dumps(desktop.install(args.corpus) if args.install_desktop_entry else desktop.uninstall(), indent=2))
            return 0
        if args.manifest or args.verify_manifest or args.validate or args.build_index or args.rebuild_thesaurus or args.full_check:
            from .paths import UserPaths, manifest, compare_manifest
            root = UserPaths.discover().selected_corpus(args.corpus)
            if args.full_check:
                from .cache import ensure_index
                from .fullcheck import run
                index = args.index or UserPaths.discover().cache / "search.sqlite"
                if not args.index:
                    ensure_index(root, index, progress=lambda name, done, total: None)
                report = run(root, index, progress=lambda message: print(message, file=sys.stderr))
                args.full_check.write_text(json.dumps(report, indent=1, ensure_ascii=False) + "\n")
                print(json.dumps({"ok": report["ok"], "report": str(args.full_check)}))
                return int(not report["ok"])
            if args.rebuild_thesaurus:
                from .corpus import Corpus
                from .thesaurus import export_reconstructed
                corpus = Corpus(root)
                try:
                    result = export_reconstructed(corpus, args.rebuild_thesaurus)
                finally:
                    corpus.close()
                print(json.dumps(result, indent=2))
                return 0
            if args.build_index:
                from .search import build_index
                result = build_index(root, args.build_index, progress=lambda name, done, total: print(f"{name}: {done}/{total}", file=sys.stderr))
                print(json.dumps(result, indent=2))
                return 0
            if args.validate:
                from contextlib import nullcontext
                from .validation import validate
                if args.resource_manifest and args.resource_manifest.resolve().is_relative_to(root):
                    parser.error("Write resource manifests outside the original corpus.")
                with args.resource_manifest.open("w") if args.resource_manifest else nullcontext(None) as stream:
                    result = validate(root, resource_stream=stream,
                                      progress=lambda name, count: print(f"{name}: {count} resources", file=sys.stderr))
                print(json.dumps(result, indent=2))
                return int(not result["ok"])
            if args.manifest:
                print(json.dumps(manifest(root), indent=2))
                return 0
            changes = compare_manifest(root, json.loads(args.verify_manifest.read_text()))
            print(json.dumps(changes, indent=2))
            return int(any(changes.values()))
        from .runtime import launch
        return launch(smoke_test=args.smoke_test, corpus=args.corpus, index_path=args.index, lookup=args.lookup, clipboard=args.clipboard, quick=args.quickfind)
    except ImportError as error:
        print(f"CALD3 could not load its desktop runtime: {error}\nInstall the dependencies from pyproject.toml.", file=sys.stderr)
        return 1
    except (OSError, ValueError, KeyError) as error:
        print(f"CALD3: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
