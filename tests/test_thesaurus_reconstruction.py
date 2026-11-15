import hashlib
import json
from pathlib import Path
import xml.etree.ElementTree as ET

import pytest

from cald_native.corpus import Corpus
from cald_native.paths import CorpusError
from cald_native.thesaurus import category_path, export_reconstructed, reconstruct_category


CORPUS = Path(__file__).resolve().parents[1] / "CALD3"
EXPECTED = {
    "IID": ("Physical properties of solids, liquids and gases",
            ["allotropy", "allotropic", "atomic number", "immiscible", "meniscus", "miscible", "undiluted"]),
    "KJAA": ("Artistic styles and genres", ["Regency"]),
    "F+B": ("Steady, regular and unchanged", ["season creep"]),
}


@pytest.fixture
def corpus():
    source = Corpus(CORPUS)
    yield source
    source.close()


@pytest.mark.parametrize("code", EXPECTED)
def test_reconstructs_exact_source_labels_and_indexed_senses(corpus, code):
    assert category_path(code) not in corpus.collection("st").paths
    assert corpus.has_resource("st", category_path(code))
    page = ET.fromstring(corpus.read("st", category_path(code)))
    assert page.get("reconstructed") == "true"
    assert page.findtext("me/id") == code
    title, words = EXPECTED[code]
    assert page.findtext("me/description") == title
    assert page.find("reconstruction").get("hierarchy") == "unavailable"
    assert page.find("ancestor") is None
    assert page.find("child") is None
    assert page.find("sibling") is None
    assert [node.findtext("label") for node in page.findall("results/result")] == words
    for result in page.findall("results/result"):
        source = ET.fromstring(corpus.read(result.get("collection"), result.get("path")))
        assert source.get("id") == result.get("guid")
        assert title in ["".join(node.itertext()) for node in source.iter("cat-xref") if node.get("code") == code]
    # Repeat lookups reuse the same recovery, rather than repeatedly scanning the index.
    cached = corpus.reconstructions[code]
    corpus.read("st", category_path(code))
    assert corpus.reconstructions[code] is cached


def test_existing_pages_remain_exact_original_bytes(corpus, monkeypatch):
    path = "A___/A.xml"
    original = corpus.collection("st").read(path)
    def unexpected(*args):
        raise AssertionError("Existing source pages must not be reconstructed")
    monkeypatch.setattr("cald_native.thesaurus.reconstruct_category", unexpected)
    assert corpus.read("st", path) == original
    assert not corpus.reconstructions


def test_other_missing_categories_are_not_invented(corpus):
    assert not corpus.has_resource("st", "ZZZZ/ZZZZ.xml")
    with pytest.raises(CorpusError, match="Missing resource"):
        corpus.read("st", "ZZZZ/ZZZZ.xml")
    with pytest.raises(CorpusError, match="No reconstruction"):
        reconstruct_category(corpus, "ZZZZ")
    with pytest.raises(CorpusError, match="Unsafe"):
        corpus.read("st", "../IID.xml")


def test_missing_supporting_content_is_not_hidden(corpus, monkeypatch):
    original = corpus.read
    def missing(collection, path):
        if collection == "as":
            raise CorpusError("supporting sense is missing")
        return original(collection, path)
    monkeypatch.setattr(corpus, "read", missing)
    with pytest.raises(CorpusError, match="supporting sense"):
        corpus.has_resource("st", category_path("IID"))
    assert "IID" not in corpus.reconstructions


def test_conflicting_source_labels_are_not_arbitrarily_chosen(corpus, monkeypatch):
    original = corpus.read
    def conflicting(collection, path):
        content = original(collection, path)
        if collection == "as" and path.endswith("000018367.xml"):
            content = content.replace(EXPECTED["IID"][0].encode(), b"A conflicting label")
        return content
    monkeypatch.setattr(corpus, "read", conflicting)
    with pytest.raises(CorpusError, match="unambiguously"):
        corpus.has_resource("st", category_path("IID"))


def test_export_is_reproducible_and_has_provenance(corpus, tmp_path):
    first = export_reconstructed(corpus, tmp_path)
    assert len(first["pages"]) == 3
    assert json.loads((tmp_path / "provenance.json").read_text()) == first
    for page in first["pages"]:
        content = (tmp_path / page["path"]).read_bytes()
        assert hashlib.sha256(content).hexdigest() == page["sha256"]
        assert content == corpus.read("st", page["path"])
        assert len(page["source_rows"]) == page["result_count"]
        assert page["hierarchy"] == "unavailable"
    assert export_reconstructed(corpus, tmp_path) == first


def test_export_refuses_original_tree_and_symlink_escape(corpus, tmp_path):
    with pytest.raises(CorpusError, match="outside"):
        export_reconstructed(corpus, CORPUS / "native/unsafe-export")
    output, outside = tmp_path / "export", tmp_path / "outside"
    output.mkdir()
    outside.mkdir()
    (output / "IID_").symlink_to(outside, target_is_directory=True)
    with pytest.raises(CorpusError, match="escapes"):
        export_reconstructed(corpus, output)
    assert not list(outside.iterdir())
