from pathlib import Path
import xml.etree.ElementTree as ET

import pytest

from cald_native.content import Renderer, action_url, document, parse_action, parse_xml, resource_url
from cald_native.corpus import Corpus
from cald_native.paths import CorpusError


CORPUS = Path(__file__).resolve().parents[1] / "CALD3"


@pytest.fixture
def renderer():
    corpus = Corpus(CORPUS)
    yield Renderer(corpus)
    corpus.close()


def test_original_entry_semantics_and_includes_are_visible(renderer):
    output = renderer.render_entry("000000000")
    assert "LETTER" in output
    assert 'id="000000007"' in output
    from cald_native.lookup import plain
    assert "the 1st letter of the English alphabet" in plain(output)
    assert "Letters of alphabets" in output
    assert "included-header" in output
    assert not renderer.unknown


def test_source_audio_and_supplements_are_interactive(renderer):
    source = ET.fromstring('<entry id="000000000"><spoken-pron file="uk/test.mp3"/>'
                           '<collpan><def>Collocation content</def></collpan>'
                           '<word-building><sk_img file="wordbuild/WB000001"/></word-building>'
                           '<pronunciation-practice/><picref onclick="openPictureDictionary(239, \'680\')">foot</picref></entry>')
    renderer.entry_id = "000000000"
    output = renderer.node(source)
    assert "UK audio" in output
    assert "cald://action/play" in output
    assert "Collocation content" in output
    assert "<summary>Collocations</summary>" in output
    assert "cald://action/supplement" in output
    assert "cald://action/record" in output
    assert "cald://action/picture" in output
    assert ' onclick=' not in output


def test_cross_reference_and_lookup_actions_are_safe(renderer):
    node = ET.fromstring('<x ref_entry="000000000" focus="000000007">A &amp; B</x>')
    output = renderer.node(node)
    assert 'href="cald://entry/000000000#000000007"' in output
    assert "A &amp; B" in output
    assert parse_action(action_url("lookup", text="A & B")) == ("lookup", {"text": "A & B"})
    assert parse_action(action_url("lookup", text="move", scroll="1400")) == ("lookup", {"text": "move", "scroll": "1400"})
    assert "%2F" in resource_url("fs/include", "00000/0000000/000000000.xml")


@pytest.mark.parametrize("url", ["file:///etc/passwd", "https://example.com", "cald://action/shell?text=id",
    "cald://action/play?path=../secret", "cald://action/lookup?text=x&text=y", "cald://action/lookup?text=x&extra=y",
    "cald://action/supplement?collection=fs&path=x", "cald://action/picture?row=abc&area=1",
    "cald://action/lookup?text=x&scroll=-1", "cald://action/lookup?text=x&scroll=1e9", "cald://action/play?path=a.mp3&scroll=1"])
def test_disallowed_native_actions(url):
    with pytest.raises(ValueError):
        parse_action(url)


def test_entities_and_executable_tags_are_rejected(renderer):
    with pytest.raises(CorpusError):
        parse_xml(b'<!DOCTYPE entry [<!ENTITY secret SYSTEM "file:///etc/passwd">]><entry>&secret;</entry>')
    with pytest.raises(CorpusError):
        renderer.node(ET.fromstring('<script>alert("bad")</script>'))
    assert "connect-src none" in document("safe")


def test_include_cycles_do_not_hang(renderer, monkeypatch):
    monkeypatch.setattr(renderer.corpus, "read", lambda *args: b'<include path="cycle.xml"/>')
    with pytest.raises(CorpusError, match="Cyclic"):
        renderer.node(ET.fromstring('<include path="cycle.xml"/>'))


def test_included_header_ids_do_not_steal_main_sense_anchors(renderer):
    source = ET.fromstring('<include id="000000007"><hw>A</hw></include>')
    assert ' id="000000007"' not in renderer.node(source, included=True)
    assert ' id="000000007"' in renderer.node(ET.fromstring('<sense id="000000007"/>'))


def test_source_tooltips_are_kept_as_title_attributes(renderer):
    # The original showed these through the skFs tooltip; the web view shows
    # title attributes itself.
    html = renderer.render_entry("000000000")
    assert 'class="source-pos" title="A word that refers to a person, place, idea, event or thing."' in html
