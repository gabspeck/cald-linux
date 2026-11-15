from pathlib import Path
import sqlite3

import pytest

from cald_native.storage import Store


def test_lists_notes_and_settings_survive_reopen_and_cache_deletion(tmp_path):
    path = tmp_path / "data/user.sqlite"
    store = Store(path, "corpus-a")
    identifier = store.create_list("Travel")
    store.add_entry(identifier, "000000000")
    store.add_entry(identifier, "000000058")
    store.rename_list(identifier, "Travel words")
    store.remove_entry(identifier, "000000058")
    store.save_note("000000000", "A personal note")
    store.set("autoplay", "UK")
    store.close()
    cache = tmp_path / "cache.sqlite"
    cache.write_bytes(b"disposable")
    cache.unlink()
    store = Store(path, "corpus-a")
    assert store.lists() == [{"id": identifier, "name": "Travel words"}]
    assert store.entries(identifier) == ["000000000"]
    assert store.note("000000000") == "A personal note"
    assert store.get("autoplay") == "UK"
    store.close()


def test_invalid_names_duplicates_and_cross_corpus_access(tmp_path):
    path = tmp_path / "user.sqlite"
    first = Store(path, "first")
    identifier = first.create_list("Study")
    for name in ("", "  ", "x" * 101, "study"):
        with pytest.raises(ValueError):
            first.create_list(name)
    other = Store(path, "second")
    assert other.lists() == []
    with pytest.raises(ValueError):
        other.add_entry(identifier, "000000000")
    first.add_entry(identifier, "000000000")
    first.add_entry(identifier, "000000000")
    assert first.entries(identifier) == ["000000000"]
    first.delete_list(identifier)
    assert first.db.execute("SELECT count(*) FROM members").fetchone()[0] == 0
    other.close()
    first.close()


def test_failed_transaction_preserves_committed_notes(tmp_path):
    path = tmp_path / "user.sqlite"
    store = Store(path, "source")
    store.save_note("000000000", "Committed")
    with pytest.raises(RuntimeError):
        with store.db:
            store.db.execute("UPDATE notes SET content='Interrupted'")
            raise RuntimeError("power loss before commit")
    assert store.note("000000000") == "Committed"
    store.close()


def test_unknown_old_schema_is_backed_up_without_changing_original(tmp_path):
    path = tmp_path / "user.sqlite"
    with sqlite3.connect(path) as db:
        db.execute("CREATE TABLE old_notes(content)")
        db.execute("INSERT INTO old_notes VALUES ('keep me')")
    before = path.read_bytes()
    with pytest.raises(ValueError, match="backup"):
        Store(path, "source")
    assert path.read_bytes() == before
    backups = list(tmp_path.glob("*.backup"))
    assert len(backups) == 1
    with sqlite3.connect(backups[0]) as db:
        assert db.execute("SELECT content FROM old_notes").fetchone()[0] == "keep me"


def test_newer_format_is_never_downgraded(tmp_path):
    path = tmp_path / "user.sqlite"
    with sqlite3.connect(path) as db:
        db.execute("PRAGMA user_version=99")
    before = path.read_bytes()
    with pytest.raises(ValueError, match="newer"):
        Store(path, "source")
    assert path.read_bytes() == before


def test_distinct_senses_and_note_titles_are_preserved(tmp_path):
    store = Store(tmp_path / "user.sqlite", "source")
    identifier = store.create_list("Meanings")
    store.add_entry(identifier, "000000000", "000000004")
    store.add_entry(identifier, "000000000", "000000013")
    assert len(store.members(identifier)) == 2
    store.save_note("000000000", "Letter sense", "000000004", "Alphabet")
    store.save_note("000000000", "Music sense", "000000013", "Music")
    assert store.note("000000000", "000000004") == "Letter sense"
    assert store.note_title("000000000", "000000013") == "Music"
    store.close()


def test_v1_upgrade_preserves_data_and_creates_backup(tmp_path):
    path = tmp_path / "user.sqlite"
    with sqlite3.connect(path) as db:
        db.executescript("""
            CREATE TABLE lists(id INTEGER PRIMARY KEY,corpus TEXT,name TEXT);
            CREATE TABLE members(list_id INTEGER REFERENCES lists(id),entry_id TEXT);
            CREATE TABLE notes(corpus TEXT,entry_id TEXT,content TEXT);
            INSERT INTO lists VALUES(1,'source','Saved');
            INSERT INTO members VALUES(1,'000000000');
            INSERT INTO notes VALUES('source','000000000','Keep me');
            PRAGMA user_version=1;
        """)
    store = Store(path, "source")
    assert store.members(1) == [{"entry_id": "000000000", "sense_id": "000000000"}]
    assert store.note("000000000") == "Keep me"
    assert store.note_title("000000000") == ""
    assert list(tmp_path.glob("*.backup"))
    store.close()
