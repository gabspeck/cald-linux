import json
import os
from pathlib import Path

import pytest

from cald_native.corpus import Table
from cald_native.search import INDEX_VERSION, build_index, connect


CORPUS = Path(__file__).resolve().parents[1] / "CALD3"


@pytest.fixture(scope="module")
def source_index(index_path):
    db = connect(index_path)
    yield db
    db.close()


def test_source_index_has_every_headword_entry_and_search_record(source_index):
    db = source_index
    counts = json.loads(db.execute("SELECT value FROM metadata WHERE key='counts'").fetchone()[0])
    assert db.execute("SELECT value FROM metadata WHERE key='version'").fetchone()[0] == str(INDEX_VERSION)
    assert counts["entries"] == 36840
    assert counts["anchors"] == 767433
    assert counts["headwords"] == 41886
    for collection in ("fs", "as", "st"):
        table = Table(CORPUS, CORPUS / "cald3.data" / f"{collection}.skn/arl.skn")
        try:
            assert db.execute("SELECT count(*) FROM records WHERE collection=?", (collection,)).fetchone()[0] == len(table)
            assert counts[collection + "_records"] == len(table)
            for i in (0, 255, 256, len(table) - 1):
                record = db.execute("SELECT payload FROM records WHERE collection=? AND source_row=?", (collection, i)).fetchone()
                assert json.loads(record[0]) == table.record(i)
        finally:
            table.close()
    assert db.execute("SELECT count(*) FROM display_fts").fetchone()[0] == sum(counts[c + "_records"] for c in ("fs", "as", "st"))


def test_source_postings_and_positional_data_are_preserved(source_index):
    db = source_index
    for collection in ("fs", "as", "st"):
        tokens = Table(CORPUS, CORPUS / "cald3.data" / f"{collection}.skn/arl.skn/idx_index.skn/wordlist/tok.skn")
        occurrences = Table(CORPUS, tokens.folder / "OCC.skn")
        try:
            assert db.execute("SELECT count(*) FROM tokens WHERE collection=?", (collection,)).fetchone()[0] == len(tokens)
            assert db.execute("SELECT count(*) FROM postings WHERE collection=?", (collection,)).fetchone()[0] == len(occurrences)
            for row in (0, 255, 256, len(tokens) - 1):
                assert db.execute("SELECT token FROM tokens WHERE collection=? AND source_row=?", (collection, row)).fetchone()[0] == tokens.text(row, "TOKEN")
            for row in (0, 255, 256, len(occurrences) - 1):
                actual = db.execute("SELECT record_row,structure,positions FROM postings WHERE collection=? AND source_row=?", (collection, row)).fetchone()
                expected = occurrences.record(row)
                assert actual[0] == expected["a_id"]
                assert actual[1] == expected["STRUCT"]
                assert json.loads(actual[2]) == [p["POS"] for p in expected["POSITION"]]
        finally:
            tokens.close()
            occurrences.close()
    assert db.execute("PRAGMA foreign_key_check").fetchone() is None
    assert db.execute("PRAGMA integrity_check").fetchone()[0] == "ok"


def test_source_homographs_phrases_and_inflections_are_not_collapsed(source_index):
    db = source_index
    assert db.execute("SELECT count(*) FROM headwords WHERE search='a'").fetchone()[0] >= 2
    assert db.execute("SELECT count(*) FROM headwords WHERE label LIKE '% %'").fetchone()[0] == 7385
    phrase = db.execute("SELECT label,search FROM headwords WHERE label='abominable snowman'").fetchone()
    assert tuple(phrase) == ("abominable snowman", "abominablesnowman")
    assert db.execute("SELECT count(*) FROM tokens WHERE collection='fs' AND token='running'").fetchone()[0] > 0
    assert db.execute("SELECT count(*) FROM records r LEFT JOIN anchors a ON r.source_id=a.source_id WHERE a.source_id IS NULL").fetchone()[0] == 0


def test_failed_build_retains_previous_database(tmp_path):
    source = tmp_path / "corpus"
    (source / "cald3.data/headwd.skn").mkdir(parents=True)
    (source / "cald3.data/headwd.skn/config.cft").write_text("[DAT]\nPATH=missing.dat")
    (source / "chrome").mkdir()
    (source / "chrome/cald3.jar").write_bytes(b"original")
    output = tmp_path / "index.sqlite"
    output.write_bytes(b"previous cache")
    with pytest.raises(ValueError):
        build_index(source, output)
    assert output.read_bytes() == b"previous cache"
    assert not list(tmp_path.glob("*.building"))
