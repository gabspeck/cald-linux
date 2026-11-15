from pathlib import Path

import pytest

from cald_native.catalogs import advanced_filters, study_topics
from cald_native.corpus import Corpus
from cald_native.discovery import categories, category
from cald_native.lookup import Lookup


ROOT = Path(__file__).resolve().parents[1] / "CALD3"


def test_all_original_filters_and_study_topics_are_loaded():
    filters = advanced_filters(ROOT)
    assert [row[0] for row in filters] == ["Category", "Frequency", "Part of speech", "Grammar", "Usage", "Region", "Topic"]
    assert sum(len(row) - 1 for row in filters) == 99
    assert {token for row in filters for _, token in row[1:]} == {f"|{i}|" for i in range(1, 100)}
    groups = study_topics(ROOT)
    assert [len(group) for group in groups] == [14, 18]
    assert groups[1][1] == ["Geographical names", "CD_GeogNames.pdf"]
    corpus = Corpus(ROOT)
    assert {path for group in groups for _, path in group} == set(corpus.collection("study_pages").paths)
    corpus.close()


def test_complete_smart_hierarchy_and_reconstructed_pages():
    corpus = Corpus(ROOT)
    catalog = categories(corpus)
    assert len(catalog) == 2177
    assert catalog["KJA"].title == "Drawing and painting"
    assert catalog["KJA"].parent == "KJ"
    assert catalog["IID"].notice.startswith("Reconstructed")
    for item in catalog.values():
        for kind, code, title in item.relations:
            assert not code or code in catalog, (item.code, kind, code)
    corpus.close()


def test_advanced_filter_combinations_match_original_posting_intersections(index_path):
    lookup = Lookup(index_path)
    try:
        nouns = set(lookup.term("|15|", "as"))
        headwords = set(lookup.term("|1|", "as"))
        expected = nouns & headwords
        results = lookup.search("|15| |1|", "as")
        assert results
        assert {r.source_row for r in results} <= expected
        assert all(r.sense_id for r in results)
        assert lookup.search("dictionary |15|", "as")
        assert lookup.search("|10|", "as")
    finally:
        lookup.close()


def wait_for(app, condition, timeout=10):
    import time
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if condition():
            return
        time.sleep(0.01)
    raise AssertionError("discovery state did not settle")


def test_smart_dialog_relations_see_also_counts_and_focused_links(index_path, qt_app):
    from PySide6.QtCore import QCoreApplication, QEvent, Qt
    from PySide6.QtWidgets import QMainWindow
    from cald_native.discovery import DiscoveryDialog
    window = QMainWindow()
    window.root, window.index_path = ROOT, index_path
    opened = []
    window.open_entry = lambda *args, **kwargs: opened.append((args, kwargs))
    lookup = Lookup(index_path)
    expected = {code: len(lookup.search(f'"{code}*"', "st")) for code in ("KJA", "KJAF")}
    lookup.close()
    dialog = DiscoveryDialog(window, code="KJA", also=("DC", "KJA"))
    wait_for(qt_app, lambda: dialog.message.text().startswith(f"{expected['KJA']:,} matches"))
    assert dialog.model.rowCount() == expected["KJA"] == 219
    assert dialog.expanded.isChecked()  # original default: full entries
    labels = [dialog.related.item(i).text() for i in range(dialog.related.count())]
    assert labels[:3] == ["Broader: Art and entertainment", "Parent: Art", "This category: Drawing and painting"]
    assert "Narrower: Artists" in labels and "Related: Crafts" in labels
    assert "See also: General words for movement" in labels and "See also: Drawing and painting" not in labels
    artists = next(dialog.related.item(i) for i in range(dialog.related.count()) if dialog.related.item(i).text() == "Narrower: Artists")
    dialog.related_activated(artists)
    assert dialog.tree.currentItem().data(0, Qt.ItemDataRole.UserRole) == "KJAF"
    wait_for(qt_app, lambda: dialog.message.text().startswith(f"{expected['KJAF']:,} matches"))
    parent = next(dialog.related.item(i) for i in range(dialog.related.count()) if dialog.related.item(i).text().startswith("Parent:"))
    dialog.related_activated(parent)
    assert dialog.tree.currentItem().data(0, Qt.ItemDataRole.UserRole) == "KJA"
    wait_for(qt_app, lambda: dialog.model.rowCount() == expected["KJA"])
    # Expanded rows render the source sense; results open focused in the main window.
    assert dialog.model.data(dialog.model.index(0, 0), dialog.model.HtmlRole)
    result = dialog.model.values[0]
    dialog.open_result(dialog.model.index(0, 0))
    assert opened[-1] == ((result.entry_id, result.sense_id), {"context": result.context, "highlight": result.highlight})
    dialog.expanded.setChecked(False)
    assert dialog.results.itemDelegate() is dialog.compact_delegate
    # Reconstructed pages say their hierarchy is unavailable.
    dialog.tree.setCurrentItem(dialog.items["IID"])
    assert any("unavailable" in dialog.related.item(i).text() for i in range(dialog.related.count()))
    # Category search filters the hierarchy by title, keeping ancestors visible.
    dialog.query.setText("painting")
    assert not dialog.items["KJA"].isHidden() and not dialog.items["KJ"].isHidden()
    assert dialog.items["DC"].isHidden()
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)


def test_entry_smart_links_carry_see_also_and_are_validated():
    import xml.etree.ElementTree as ET
    from types import SimpleNamespace
    from cald_native.content import Renderer
    from cald_native.window import MainWindow
    corpus = Corpus(ROOT)
    renderer = Renderer(corpus)
    renderer.entry_id = "000000000"
    html = renderer.node(ET.fromstring('<smartt><mcat><cat-xref code="DC">Move</cat-xref><cat-xref code="F+B">Weather</cat-xref></mcat></smartt>'))
    corpus.close()
    assert 'href="cald://category/DC?also=F%2BB"' in html
    assert 'href="cald://category/F%2BB?also=DC"' in html
    calls, messages = [], []
    stub = SimpleNamespace(thesaurus=lambda code, also: calls.append((code, also)),
                           statusBar=lambda: SimpleNamespace(showMessage=messages.append))
    MainWindow.navigate(stub, "cald://category/F%2BB?also=DC")
    assert calls == [("F+B", ("DC",))]
    MainWindow.navigate(stub, "cald://category/DC?also=../x")
    MainWindow.navigate(stub, "cald://category/DC?other=1")
    assert len(calls) == 1 and len(messages) == 2


def test_every_smart_category_is_reachable_and_every_result_links_to_an_entry(index_path):
    import sqlite3
    corpus = Corpus(ROOT)
    catalog = categories(corpus)
    corpus.close()
    # Every category's parent chain ends at a root, so the tree shows all of them.
    for code, item in catalog.items():
        seen, parent = {code}, item.parent
        while parent:
            assert parent in catalog and parent not in seen, code
            seen.add(parent)
            parent = catalog[parent].parent
    db = sqlite3.connect(Path(index_path).resolve().as_uri() + "?mode=ro", uri=True)
    total, linked = db.execute("SELECT count(*), count(a.source_id) FROM records r LEFT JOIN anchors a ON a.source_id=r.source_id WHERE r.collection='st'").fetchone()
    db.close()
    assert total == linked == 80250


def expected_rows(index_path, tokens):
    """Original semantics: intersect the postings, then drop repeated GUID/display pairs."""
    import re
    import sqlite3
    lookup = Lookup(index_path)
    try:
        rows = None
        for token in tokens:
            found = set(lookup.term(token, "as"))
            rows = found if rows is None else rows & found
    finally:
        lookup.close()
    db = sqlite3.connect(Path(index_path).resolve().as_uri() + "?mode=ro", uri=True)
    seen, kept = set(), []
    for row in sorted(rows):
        source_id, display = db.execute("SELECT source_id, display FROM records WHERE collection='as' AND source_row=?", (row,)).fetchone()
        key = (source_id, re.sub(r"^<span[^>]+>", "", display))
        if key not in seen:
            seen.add(key)
            kept.append(row)
    db.close()
    return kept


def test_advanced_search_form_matches_source_filters_and_combines_them(index_path, qt_app):
    from PySide6.QtCore import QCoreApplication, QEvent
    from PySide6.QtWidgets import QMainWindow
    from cald_native.discovery import DiscoveryDialog
    window = QMainWindow()
    window.root, window.index_path = ROOT, index_path
    dialog = DiscoveryDialog(window, advanced=True)
    source = advanced_filters(ROOT)
    # The form offers exactly the original g_AS_Array, in order, each with "any".
    assert [control.accessibleName() for control in dialog.filters] == [group[0] for group in source]
    for control, group in zip(dialog.filters, source):
        assert [(control.itemText(i), control.itemData(i)) for i in range(control.count())] == [("any", "")] + [tuple(pair) for pair in group[1:]]
    assert dialog.expanded.isChecked()

    def run(text, **choices):
        dialog.query.setText(text)
        for control in dialog.filters:
            label = choices.get(control.accessibleName(), "any")
            control.setCurrentIndex(control.findText(label))
        dialog.message.setText("")
        dialog.search()
        wait_for(qt_app, lambda: dialog.message.text() not in ("", "Searching…"))
        return [result.source_row for result in dialog.model.values]

    # Filter-only search with one facet.
    rows = run("", **{"Part of speech": "all nouns"})
    assert rows == expected_rows(index_path, ["|15|"]) and rows
    assert dialog.message.text() == f"{len(rows):,} matches"
    # Several facets intersect.
    rows = run("", **{"Category": "headwords", "Part of speech": "all verbs", "Usage": "informal"})
    assert rows == expected_rows(index_path, ["|1|", "|23|", "|61|"]) and rows
    # Optional words combine with facets.
    rows = run("run", **{"Part of speech": "all verbs"})
    assert rows == expected_rows(index_path, ["run", "|23|"]) and rows
    assert len(rows) < len(expected_rows(index_path, ["run"]))
    # A combination with no entries reports zero, and malformed words an error.
    run("", **{"Region": "American English only", "Topic": "Weather & climate", "Frequency": "Essential", "Grammar": "+ speech"})
    assert dialog.message.text() == "0 matches" and dialog.model.rowCount() == 0
    run('"unclosed', **{"Part of speech": "all nouns"})
    assert dialog.message.text().startswith("Unclosed quotation mark")
    # Nothing chosen: no search.
    run("")
    assert dialog.message.text() == "Choose at least one filter or enter a word."
    # Clear resets every filter, the words, the results and the count.
    run("dog", **{"Part of speech": "all nouns"})
    assert dialog.model.rowCount()
    dialog.clear()
    assert dialog.query.text() == "" and all(control.currentIndex() == 0 for control in dialog.filters)
    assert dialog.model.rowCount() == 0 and dialog.message.text() == "0 matches"
    dialog.close()
    window.close()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
