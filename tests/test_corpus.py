from pathlib import Path
import struct
import zlib

import pytest

from cald_native.corpus import CompressedColumn, Corpus, Table, clean_path
from cald_native.paths import CorpusError


CORPUS = Path(__file__).resolve().parents[1] / "CALD3"
COLLECTIONS = ["fs", "popup_fs", "sound", "pict", "thumb", "study_pages", "exercises", "help", "st", "as", "fs/include", "extra/wordbuild", "extra/vending"]


def test_source_typed_tables_and_page_boundaries():
    table = Table(CORPUS, CORPUS / "cald3.data/headwd.skn")
    assert len(table) == 41886
    for row, label in [(0, "a"), (1, "A"), (255, "ace"), (256, "acerbic"), (41885, "999")]:
        record = table.record(row)
        assert record["LABEL"] == label
        assert record["a_id"] == row
    table.close()
    widths = set()
    for path in (CORPUS / "cald3.data").rglob("config.cft"):
        table = Table(CORPUS, path.parent)
        widths.update(f.width for f in table.fields.values())
        # PAGESIZE is indexing granularity; records remain densely packed.
        for row in {0, 255, 256, len(table) - 1}:
            if 0 <= row < len(table):
                for field in table.fields:
                    table.integer(row, field)
        table.close()
    assert widths == {1, 2, 3, 4}


def test_linked_directory_records():
    table = Table(CORPUS, CORPUS / "cald3.data/fs.skn/dirs.skn")
    root = table.record(0)
    assert root["NAME"] == ""
    assert root["PARENT"] == 0
    assert root["DIRS"][0]["A_DIRS"] == 1
    assert len(root["DIRS"]) == 87
    assert root["FILES"] == []
    assert table.record(88)["FILES"]
    table.close()


@pytest.mark.parametrize("name", COLLECTIONS)
def test_source_virtual_collection_boundaries(name):
    corpus = Corpus(CORPUS)
    files = corpus.collection(name)
    paths = list(files.paths)
    assert len(paths) == len(files.files)
    assert files.read(paths[0])
    assert files.read(paths[-1])
    corpus.close()


@pytest.mark.parametrize("name", COLLECTIONS)
def test_every_original_compression_block(name):
    corpus = Corpus(CORPUS)
    column = corpus.collection(name).files.column("CONTENT")
    for i, (_, _, length) in enumerate(column.blocks):
        assert len(column.block(i)) == length
    assert column.cache_size <= column.cache_limit
    corpus.close()


def compressed(tmp_path, blocks):
    raw = b"".join(zlib.compress(b) for b in blocks)
    catalog = b"".join(struct.pack("<II", len(b), len(zlib.compress(b))) for b in blocks)
    data = tmp_path / "content"
    cat = tmp_path / "catalog"
    data.write_bytes(raw)
    cat.write_bytes(catalog)
    return data, cat


def test_cross_block_reads_and_cache_eviction(tmp_path):
    data, cat = compressed(tmp_path, [b"abcd", b"efgh", b"ijkl"])
    column = CompressedColumn(data, cat, cache_bytes=4)
    assert column.read(2, 10) == b"cdefghij"
    assert column.cache_size == 4
    assert len(column.cache) == 1
    assert column.read(0, 1) == b"a"
    with pytest.raises(CorpusError):
        column.read(-1, 4)
    column.close()


def test_truncated_catalog_and_invalid_lengths(tmp_path):
    data, cat = compressed(tmp_path, [b"abcd"])
    data.write_bytes(data.read_bytes()[:-1])
    with pytest.raises(CorpusError, match="Truncated"):
        CompressedColumn(data, cat)
    data, cat = compressed(tmp_path, [b"abcd"])
    cat.write_bytes(struct.pack("<II", 3, data.stat().st_size))
    column = CompressedColumn(data, cat)
    with pytest.raises(CorpusError, match="mismatch"):
        column.block(0)
    column.close()
    cat.write_bytes(b"broken")
    with pytest.raises(CorpusError, match="catalog"):
        CompressedColumn(data, cat)


@pytest.mark.parametrize("path", ["../secret", "/etc/passwd", "x/../y", "x\\y", "x\0y", "x/./y"])
def test_unsafe_virtual_paths(path):
    with pytest.raises(CorpusError):
        clean_path(path)


def test_missing_resource_and_symlink_escape(tmp_path):
    corpus = Corpus(CORPUS)
    with pytest.raises(CorpusError, match="Missing resource"):
        corpus.read("fs", "not-present.xml")
    corpus.close()
    outside = tmp_path / "outside"
    outside.mkdir()
    root = tmp_path / "root"
    root.mkdir()
    (root / "escaped").symlink_to(outside, target_is_directory=True)
    with pytest.raises(CorpusError, match="escapes"):
        Table(root, root / "escaped")


def test_original_nested_help_zip():
    corpus = Corpus(CORPUS)
    files = corpus.collection("help")
    archive = next(p for p in files.paths if p.endswith(".zip"))
    assert corpus.zip_member("help", archive, "wht_prev.gif").startswith(b"GIF")
    corpus.close()
