from pathlib import Path

import pytest

from cald_native.corpus import Corpus
from cald_native.html_content import HtmlAdapter


ROOT = Path(__file__).resolve().parents[1] / "CALD3"


@pytest.fixture
def corpus():
    source = Corpus(ROOT)
    yield source
    source.close()


def test_word_building_and_verb_endings_preserve_content_and_source_links(corpus):
    adapter = HtmlAdapter(corpus, "extra/wordbuild", "WB000001.HTM")
    output = adapter.render()
    assert "Word building" in output and "disability" in output
    assert "cald://source/3001715" in output
    assert "wordbuilding.css" not in output
    forms = HtmlAdapter(corpus, "extra/vending", "V0000001.HTM").render()
    assert "Verb endings of abandon" in forms
    assert all(word in forms for word in ("abandons", "abandoning", "abandoned"))


def test_picture_hotspots_highlights_and_keyboard_links(corpus):
    adapter = HtmlAdapter(corpus, "pict", "foot.htm")
    output = adapter.render(title="Foot", picture=True, focus="680")
    assert len(adapter.hotspots) == 9
    target = next(item for item in adapter.hotspots if item["id"] == "680")
    assert target["label"] == "Achilles tendon"
    assert target["entry_id"] == "000005483"
    assert target["sense_id"] == "000005490"
    assert target["url"] in output
    assert "<map" in output and "<area" in output
    assert '<svg class="selected-area"' in output
    assert "<polygon" in output
    assert "Words in this picture" in output
    assert "graphics.js" not in output
    assert " area_click=" not in output and " onclick=" not in output


def test_empty_source_hotspots_are_inert_and_partial_targets_retain_lookup(corpus):
    adapter = HtmlAdapter(corpus, "pict", "planes.htm")
    output = adapter.render(picture=True)
    assert "cald://sense/000589837" in output
    assert not adapter.unsupported_actions
    empty = HtmlAdapter(corpus, "pict", "cars and trucks 1.htm")
    empty.render(picture=True)
    assert empty.inert_targets
    assert not empty.unsupported_actions


def test_html_scripts_events_and_external_resources_do_not_execute(corpus, monkeypatch):
    source = b'<html><head><script>alert(1)</script></head><body><p onclick="bad()">Words</p><a href="javascript:bad()">link</a></body></html>'
    monkeypatch.setattr(corpus, "read", lambda *args: source)
    adapter = HtmlAdapter(corpus, "pict", "test.htm")
    output = adapter.render()
    assert "alert(1)" not in output and "javascript:bad()" not in output
    assert ' onclick=' not in output
    assert adapter.unsupported_actions == ["bad()"]
    monkeypatch.setattr(corpus, "read", lambda *args: b'<img src="file:///etc/passwd">')
    with pytest.raises(ValueError):
        HtmlAdapter(corpus, "pict", "test.htm").render()


def test_source_url_resolves_to_correct_entry(index_path):
    from cald_native.lookup import Lookup
    lookup = Lookup(index_path)
    try:
        row = lookup.db.execute("SELECT e.title FROM source_urls u JOIN entries e ON e.source_id=u.entry_id WHERE u.url='3001715'").fetchone()
        assert row[0] == "ability"
    finally:
        lookup.close()
