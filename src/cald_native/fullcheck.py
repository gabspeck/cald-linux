"""Full-corpus acceptance check: `cald-native --full-check REPORT.json`.

Runs every resolution, rendering and search check that does not need a
display, around a checksum manifest of the original files taken before and
after, and writes counts, failures and timings. The interactive checks (the
exercise script report, cross-feature scenarios) are GUI tests; see
docs/acceptance.md.
"""

import html as htmlib
import json
import platform
import re
import sqlite3
import sys
import time
from pathlib import Path


def run(root, index_path, progress=print):
    from .catalogs import advanced_filters, study_topics
    from .content import Renderer
    from .corpus import Corpus, Table
    from .discovery import categories
    from .exercises import menu, page_counts, pages
    from .html_content import HtmlAdapter
    from .lookup import Lookup, QueryError, plain
    from .paths import compare_manifest, manifest
    from .validation import validate

    report = {"format": 1, "corpus": str(root), "index": str(index_path), "checks": {}}
    timings = {}

    def step(name, function):
        progress(f"{name}…")
        started = time.monotonic()
        report["checks"][name] = function()
        timings[name] = round(time.monotonic() - started, 1)

    before = manifest(root)
    report["checks"]["manifest_before"] = {"files": len(before["files"]), "bytes": sum(f["size"] for f in before["files"].values())}

    def validation():
        result = validate(root)
        return {"ok": result["ok"], "errors": result["errors"], "references": result["reference_counts"],
                "collections": {name: value["resources"] for name, value in result["collections"].items()},
                "reconstructed": len(result["reconstructed_resources"])}
    step("validation", validation)

    corpus = Corpus(root)
    try:
        def rendering():
            failures, ids = [], 0
            unknown = {}
            for path in sorted(corpus.collection("fs").paths):
                renderer = Renderer(corpus)
                try:
                    renderer.render_entry(path.rsplit("/", 1)[1][:-4])
                    ids += len(renderer.ids)
                    for tag, count in renderer.unknown.items():
                        unknown[tag] = unknown.get(tag, 0) + count
                except Exception as error:  # report every failure, keep going
                    failures.append({"entry": path, "error": str(error)})
            return {"entries": len(corpus.collection("fs").paths), "failures": failures, "anchors_rendered": ids, "unknown_tags": unknown}
        step("entry_rendering", rendering)

        lookup = Lookup(index_path)
        try:
            def headword_search():
                words = [plain(row[0]) for row in lookup.db.execute("SELECT label FROM headwords ORDER BY source_row")]
                empty, errors = [], []
                for word in words:
                    try:
                        if not lookup.search(word):
                            empty.append(word)
                    except QueryError as error:
                        errors.append({"headword": word, "error": str(error)})
                # Typed searches find nothing for these; the word list must still open them.
                unreachable = [word for word in empty if not lookup.headword(word)]
                return {"headwords": len(words), "without_results": empty, "errors": errors,
                        "without_results_from_word_list": unreachable}
            step("headword_search", headword_search)

            def smart():
                catalog = categories(corpus)
                empty = [code for code in catalog if not lookup.search(f'"{code}*"', "st")]
                db = sqlite3.connect(Path(index_path).resolve().as_uri() + "?mode=ro", uri=True)
                total, linked = db.execute("SELECT count(*), count(a.source_id) FROM records r LEFT JOIN anchors a "
                                           "ON a.source_id=r.source_id WHERE r.collection='st'").fetchone()
                db.close()
                return {"categories": len(catalog), "categories_without_words": empty, "records": total, "records_linked_to_entries": linked}
            step("smart_thesaurus", smart)

            def advanced():
                counts = {}
                for group in advanced_filters(corpus):
                    for name, token in group[1:]:
                        counts[f"{group[0]}: {name}"] = len(lookup.search(token, "as"))
                return {"filters": len(counts), "without_results": [name for name, count in counts.items() if not count], "results": counts}
            step("advanced_search", advanced)
        finally:
            lookup.close()

        def pictures():
            table = Table(root, root / "cald3.data/pict.skn/toc.skn")
            try:
                hotspots, failures = 0, []
                for row in range(1, len(table)):
                    reference = table.text(row, "REF")
                    try:
                        adapter = HtmlAdapter(corpus, "pict", reference)
                        adapter.render(picture=True)
                        hotspots += len(adapter.hotspots)
                        if adapter.unsupported_actions:
                            failures.append({"picture": reference, "unsupported": adapter.unsupported_actions})
                    except Exception as error:
                        failures.append({"picture": reference, "error": str(error)})
                return {"pictures": len(table) - 1, "hotspots": hotspots, "failures": failures}
            finally:
                table.close()
        step("pictures", pictures)

        def studies():
            from PySide6.QtCore import QCoreApplication
            from PySide6.QtGui import QGuiApplication
            from PySide6.QtPdf import QPdfDocument
            import tempfile
            app = QCoreApplication.instance() or QGuiApplication(["cald-native", "-platform", "offscreen"])
            results, failures = {}, []
            with tempfile.TemporaryDirectory() as folder:
                for group in study_topics(corpus):
                    for title, path in group:
                        target = Path(folder) / path
                        target.write_bytes(corpus.read("study_pages", path))
                        document = QPdfDocument()
                        document.load(str(target))
                        deadline = time.monotonic() + 10
                        while document.status() == QPdfDocument.Status.Loading and time.monotonic() < deadline:
                            app.processEvents()
                        if document.status() == QPdfDocument.Status.Ready and document.pageCount():
                            results[title] = document.pageCount()
                        else:
                            failures.append(title)
                        document.close()
            return {"documents": len(results) + len(failures), "pages": sum(results.values()), "failures": failures}
        step("study_pages", studies)

        def exercises():
            catalog = menu(corpus)
            counts = page_counts(corpus)
            reachable = {page for exercise in catalog for page in pages(exercise, counts)}
            missing = sorted(page for page in reachable if not corpus.has_resource("exercises", page))
            return {"exercises": len(catalog), "reachable_pages": len(reachable), "missing": missing}
        step("exercises", exercises)
    finally:
        corpus.close()

    def manifest_after():
        changes = compare_manifest(root, before)
        return {"changes": changes, "unchanged": not any(changes.values())}
    step("manifest_after", manifest_after)

    checks = report["checks"]
    report["ok"] = bool(checks["validation"]["ok"] and not checks["entry_rendering"]["failures"]
                        and not checks["entry_rendering"]["unknown_tags"] and not checks["headword_search"]["errors"]
                        and not checks["headword_search"]["without_results_from_word_list"]
                        and checks["smart_thesaurus"]["records"] == checks["smart_thesaurus"]["records_linked_to_entries"]
                        and not checks["pictures"]["failures"] and not checks["study_pages"]["failures"]
                        and not checks["exercises"]["missing"] and checks["manifest_after"]["unchanged"])
    report["timings_seconds"] = timings
    report["environment"] = {"python": sys.version.split()[0], "platform": platform.platform()}
    try:
        from PySide6 import __version__ as qt
        report["environment"]["pyside6"] = qt
    except ImportError:
        pass
    report["environment"]["sqlite"] = sqlite3.sqlite_version
    return report
