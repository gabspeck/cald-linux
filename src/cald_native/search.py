"""Versioned derived search database preserving original records and postings."""

from contextlib import closing
import hashlib
import json
from pathlib import Path
import re
import sqlite3
import tempfile

from .corpus import Corpus, Table
from .paths import CorpusError
from .cache import build_lock, fingerprint
from .jobs import check_cancelled


INDEX_VERSION = 2


def connect(path):
    db = sqlite3.connect(path)
    db.row_factory = sqlite3.Row
    db.execute("PRAGMA foreign_keys=ON")
    return db


def batch_insert(db, sql, rows, size=4000):
    batch = []
    for row in rows:
        batch.append(row)
        if len(batch) == size:
            db.executemany(sql, batch)
            batch.clear()
    if batch:
        db.executemany(sql, batch)


def build_index(root, output, *, progress=None, cancel=None):
    output = Path(output).resolve()
    # Check destination before creating its lock or any other cache files.
    from .paths import corpus_root
    if output.is_relative_to(corpus_root(root)):
        raise CorpusError("Search caches must be outside the original corpus")
    with build_lock(output):
        return _build_index(root, output, progress=progress, cancel=cancel)


def _build_index(root, output, *, progress=None, cancel=None):
    """Build beside the destination and replace only a validated complete database."""
    corpus = Corpus(root)
    output = Path(output).resolve()
    if output.is_relative_to(corpus.root):
        raise CorpusError("Search caches must be outside the original corpus")
    output.parent.mkdir(parents=True, exist_ok=True)
    handle = tempfile.NamedTemporaryFile(dir=output.parent, prefix=output.name + ".", suffix=".building", delete=False)
    temporary = Path(handle.name)
    handle.close()
    counts = {}
    try:
        identity = fingerprint(corpus.root, cancel)
        with closing(connect(temporary)) as db:
            db.set_progress_handler(lambda: int(cancel is not None and cancel.is_set()), 1000)
            db.executescript("""
                CREATE TABLE metadata(key TEXT PRIMARY KEY, value TEXT NOT NULL);
                CREATE TABLE headwords(source_row INTEGER PRIMARY KEY, label TEXT NOT NULL, search TEXT NOT NULL, tooltip TEXT NOT NULL);
                CREATE TABLE entries(source_id TEXT PRIMARY KEY, path TEXT UNIQUE NOT NULL, title TEXT NOT NULL);
                CREATE TABLE anchors(source_id TEXT PRIMARY KEY, entry_id TEXT NOT NULL REFERENCES entries(source_id), tag TEXT NOT NULL);
                CREATE TABLE source_urls(url TEXT NOT NULL,entry_id TEXT NOT NULL REFERENCES entries(source_id),
                  source_id TEXT NOT NULL REFERENCES anchors(source_id),PRIMARY KEY(url,entry_id,source_id));
                CREATE TABLE records(collection TEXT NOT NULL, source_row INTEGER NOT NULL, source_id TEXT NOT NULL,
                  resource_path TEXT NOT NULL, display TEXT NOT NULL, payload TEXT NOT NULL, PRIMARY KEY(collection,source_row));
                CREATE TABLE tokens(collection TEXT NOT NULL, source_row INTEGER NOT NULL, token TEXT NOT NULL,
                  inflected TEXT NOT NULL, base TEXT NOT NULL, PRIMARY KEY(collection,source_row));
                CREATE TABLE postings(collection TEXT NOT NULL, source_row INTEGER NOT NULL, token_row INTEGER NOT NULL,
                  record_row INTEGER NOT NULL, structure INTEGER NOT NULL, positions TEXT NOT NULL,
                  PRIMARY KEY(collection,source_row),
                  FOREIGN KEY(collection,token_row) REFERENCES tokens(collection,source_row),
                  FOREIGN KEY(collection,record_row) REFERENCES records(collection,source_row));
                CREATE VIRTUAL TABLE display_fts USING fts5(collection UNINDEXED, source_row UNINDEXED, text);
            """)
            table = Table(corpus.root, corpus.root / "cald3.data/headwd.skn")
            try:
                batch_insert(db, "INSERT INTO headwords VALUES (?,?,?,?)",
                             ((i, table.text(i, "LABEL"), table.text(i, "SRCH"), table.text(i, "TOOLTIP")) for i in range(len(table))))
                counts["headwords"] = len(table)
            finally:
                table.close()
            import xml.etree.ElementTree as ET
            files = corpus.collection("fs")
            for path, row in files.paths.items():
                check_cancelled(cancel)
                element = ET.fromstring(files.content(row))
                entry_id = element.attrib["id"]
                title = files.files.text(row, "TEXTTITLE")
                db.execute("INSERT INTO entries VALUES (?,?,?)", (entry_id, path, title))
                db.executemany("INSERT INTO anchors VALUES (?,?,?)", [(e.attrib["id"], entry_id, e.tag) for e in element.iter() if "id" in e.attrib])
                db.executemany("INSERT INTO source_urls VALUES (?,?,?) ON CONFLICT DO NOTHING",
                               [(e.attrib["url"], entry_id, e.attrib["id"]) for e in element.iter() if "url" in e.attrib and "id" in e.attrib])
                if progress and row % 4000 == 0:
                    progress("entries", row, len(files.files))
            counts["entries"] = len(files.files)
            counts["anchors"] = db.execute("SELECT count(*) FROM anchors").fetchone()[0]
            counts["source_urls"] = db.execute("SELECT count(*) FROM source_urls").fetchone()[0]
            for name in ("fs", "as", "st"):
                arl = Table(corpus.root, corpus.root / "cald3.data" / f"{name}.skn/arl.skn")
                try:
                    def records():
                        for i in range(len(arl)):
                            check_cancelled(cancel)
                            record = arl.record(i)
                            yield (name, i, record.get("focus", record.get("guid")), record["id"], record["display"], json.dumps(record, ensure_ascii=False))
                    batch_insert(db, "INSERT INTO records VALUES (?,?,?,?,?,?)", records())
                    counts[name + "_records"] = len(arl)
                finally:
                    arl.close()
                token_table = Table(corpus.root, corpus.root / "cald3.data" / f"{name}.skn/arl.skn/idx_index.skn/wordlist/tok.skn")
                occ = Table(corpus.root, token_table.folder / "OCC.skn")
                try:
                    def tokens():
                        for i in range(len(token_table)):
                            check_cancelled(cancel)
                            yield name, i, token_table.text(i, "TOKEN"), json.dumps(token_table.linked(i, "INFLECTED")), json.dumps(token_table.linked(i, "BASE"))
                    batch_insert(db, "INSERT INTO tokens VALUES (?,?,?,?,?)", tokens())
                    def postings():
                        for token_id in range(len(token_table)):
                            check_cancelled(cancel)
                            start = token_table.integer(token_id, "OCC")
                            end = token_table.integer(token_id + 1, "OCC") if token_id + 1 < len(token_table) else len(occ)
                            if not 0 <= start <= end <= len(occ):
                                raise CorpusError(f"Invalid occurrence range in {name}, token {token_id}")
                            for i in range(start, end):
                                positions = [item["POS"] for item in occ.linked(i, "POSITION")]
                                yield name, i, token_id, occ.integer(i, "a_id"), occ.integer(i, "STRUCT"), json.dumps(positions)
                            if progress and token_id % 4000 == 0:
                                progress(name + " tokens", token_id, len(token_table))
                    batch_insert(db, "INSERT INTO postings VALUES (?,?,?,?,?,?)", postings())
                    counts[name + "_tokens"] = len(token_table)
                    counts[name + "_postings"] = len(occ)
                finally:
                    token_table.close()
                    occ.close()
            batch_insert(db, "INSERT INTO display_fts VALUES (?,?,?)",
                         ((r["collection"], r["source_row"], re.sub(r"<[^>]*>", " ", r["display"]))
                          for r in db.execute("SELECT collection,source_row,display FROM records")))
            db.executescript("""
                CREATE INDEX token_text ON tokens(collection,token);
                CREATE INDEX posting_record ON postings(collection,record_row);
                CREATE INDEX posting_token ON postings(collection,token_row);
                CREATE INDEX headword_search ON headwords(search);
                CREATE INDEX record_guid ON records(collection,source_id);
                CREATE INDEX anchor_entry ON anchors(entry_id);
            """)
            db.executemany("INSERT INTO metadata VALUES (?,?)", [("version", str(INDEX_VERSION)), ("corpus", identity), ("counts", json.dumps(counts))])
            db.commit()
            if db.execute("PRAGMA integrity_check").fetchone()[0] != "ok" or db.execute("PRAGMA foreign_key_check").fetchone():
                raise CorpusError("Built search cache failed integrity checks")
        check_cancelled(cancel)
        temporary.replace(output)
        return counts
    finally:
        corpus.close()
        temporary.unlink(missing_ok=True)
