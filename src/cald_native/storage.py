"""Transactional, corpus-scoped personal data separate from search caches."""

from datetime import datetime, timezone
import json
from pathlib import Path
import sqlite3

from .validation import id_path


VERSION = 3
SCHEMA = """
CREATE TABLE IF NOT EXISTS lists(id INTEGER PRIMARY KEY, corpus TEXT NOT NULL, name TEXT NOT NULL COLLATE NOCASE, UNIQUE(corpus,name));
CREATE TABLE IF NOT EXISTS members(list_id INTEGER NOT NULL REFERENCES lists(id) ON DELETE CASCADE, entry_id TEXT NOT NULL, sense_id TEXT NOT NULL, PRIMARY KEY(list_id,entry_id,sense_id));
CREATE TABLE IF NOT EXISTS notes(corpus TEXT NOT NULL, entry_id TEXT NOT NULL, sense_id TEXT NOT NULL, content TEXT NOT NULL, title TEXT NOT NULL DEFAULT '', PRIMARY KEY(corpus,entry_id,sense_id));
CREATE TABLE IF NOT EXISTS settings(corpus TEXT NOT NULL, key TEXT NOT NULL, value TEXT NOT NULL, PRIMARY KEY(corpus,key));
CREATE TABLE IF NOT EXISTS history(id INTEGER PRIMARY KEY, corpus TEXT NOT NULL, entry_id TEXT NOT NULL, sense_id TEXT NOT NULL, query TEXT NOT NULL, scroll REAL NOT NULL);
CREATE TABLE IF NOT EXISTS imports(corpus TEXT NOT NULL, origin TEXT NOT NULL, report TEXT NOT NULL, PRIMARY KEY(corpus,origin));
"""


class Store:
    def __init__(self, path, corpus):
        self.path = Path(path)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.corpus = corpus
        self.db = sqlite3.connect(self.path)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA foreign_keys=ON")
        try:
            version = self.db.execute("PRAGMA user_version").fetchone()[0]
            if version > VERSION:
                raise ValueError("Personal data was created by a newer application; use that version to open it.")
            if version < VERSION:
                tables = self.db.execute("SELECT name FROM sqlite_master WHERE type='table'").fetchall()
                if tables:
                    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%f")
                    with sqlite3.connect(str(self.path) + f".v{version}-{stamp}.backup") as backup:
                        self.db.backup(backup)
                    if version not in {1, 2}:
                        raise ValueError("Unrecognized personal-data schema. A backup was preserved; migration is required.")
                try:
                    migration = ""
                    if version == 1:
                        migration = """
                        ALTER TABLE members RENAME TO members_v1;
                        ALTER TABLE notes RENAME TO notes_v1;
                        """
                    elif version == 2:
                        migration = "ALTER TABLE notes ADD COLUMN title TEXT NOT NULL DEFAULT '';"
                    copy = """
                        INSERT INTO members SELECT list_id,entry_id,entry_id FROM members_v1;
                        INSERT INTO notes(corpus,entry_id,sense_id,content) SELECT corpus,entry_id,entry_id,content FROM notes_v1;
                        DROP TABLE members_v1;
                        DROP TABLE notes_v1;
                    """ if version == 1 else ""
                    self.db.executescript("BEGIN IMMEDIATE;\n" + migration + SCHEMA + copy + f"\nPRAGMA user_version={VERSION};\nCOMMIT;")
                except Exception:
                    self.db.rollback()
                    raise
        except Exception:
            self.db.close()
            raise

    def close(self):
        self.db.close()

    def get(self, key, default=None):
        row = self.db.execute("SELECT value FROM settings WHERE corpus=? AND key=?", (self.corpus, key)).fetchone()
        return json.loads(row[0]) if row else default

    def set(self, key, value):
        with self.db:
            self.db.execute("INSERT INTO settings VALUES (?,?,?) ON CONFLICT(corpus,key) DO UPDATE SET value=excluded.value", (self.corpus, key, json.dumps(value)))

    def lists(self):
        return [dict(row) for row in self.db.execute("SELECT id,name FROM lists WHERE corpus=? ORDER BY name", (self.corpus,))]

    @staticmethod
    def list_name(name):
        name = name.strip()
        if not name or len(name) > 100:
            raise ValueError("List names must contain between 1 and 100 characters.")
        return name

    def create_list(self, name):
        with self.db:
            try:
                return self.db.execute("INSERT INTO lists(corpus,name) VALUES (?,?)", (self.corpus, self.list_name(name))).lastrowid
            except sqlite3.IntegrityError as error:
                raise ValueError("A list with that name already exists.") from error

    def own_list(self, identifier):
        if not self.db.execute("SELECT 1 FROM lists WHERE id=? AND corpus=?", (identifier, self.corpus)).fetchone():
            raise ValueError("This list does not belong to the selected dictionary.")

    def rename_list(self, identifier, name):
        self.own_list(identifier)
        with self.db:
            try:
                self.db.execute("UPDATE lists SET name=? WHERE id=?", (self.list_name(name), identifier))
            except sqlite3.IntegrityError as error:
                raise ValueError("A list with that name already exists.") from error

    def delete_list(self, identifier):
        self.own_list(identifier)
        with self.db:
            self.db.execute("DELETE FROM lists WHERE id=?", (identifier,))

    def add_entry(self, identifier, entry_id, sense_id=None):
        self.own_list(identifier)
        id_path(entry_id)
        sense_id = sense_id or entry_id
        id_path(sense_id)
        with self.db:
            self.db.execute("INSERT OR IGNORE INTO members VALUES (?,?,?)", (identifier, entry_id, sense_id))

    def remove_entry(self, identifier, entry_id, sense_id=None):
        self.own_list(identifier)
        with self.db:
            self.db.execute("DELETE FROM members WHERE list_id=? AND entry_id=? AND sense_id=?", (identifier, entry_id, sense_id or entry_id))

    def entries(self, identifier):
        self.own_list(identifier)
        return [row[0] for row in self.db.execute("SELECT entry_id FROM members WHERE list_id=? ORDER BY entry_id", (identifier,))]

    def members(self, identifier):
        self.own_list(identifier)
        return [dict(row) for row in self.db.execute("SELECT entry_id,sense_id FROM members WHERE list_id=? ORDER BY entry_id,sense_id", (identifier,))]

    def note(self, entry_id, sense_id=None):
        id_path(entry_id)
        row = self.db.execute("SELECT content FROM notes WHERE corpus=? AND entry_id=? AND sense_id=?", (self.corpus, entry_id, sense_id or entry_id)).fetchone()
        return row[0] if row else ""

    def note_title(self, entry_id, sense_id=None):
        row = self.db.execute("SELECT title FROM notes WHERE corpus=? AND entry_id=? AND sense_id=?", (self.corpus, entry_id, sense_id or entry_id)).fetchone()
        return row[0] if row else ""

    def save_note(self, entry_id, content, sense_id=None, title=None):
        id_path(entry_id)
        sense_id = sense_id or entry_id
        id_path(sense_id)
        title = self.note_title(entry_id, sense_id) if title is None else title
        with self.db:
            if not content and not title:
                self.db.execute("DELETE FROM notes WHERE corpus=? AND entry_id=? AND sense_id=?", (self.corpus, entry_id, sense_id))
            else:
                self.db.execute("INSERT INTO notes VALUES (?,?,?,?,?) ON CONFLICT(corpus,entry_id,sense_id) DO UPDATE SET content=excluded.content,title=excluded.title", (self.corpus, entry_id, sense_id, content, title))

    def notes(self):
        """Every note of this dictionary, oldest entry first."""
        return [dict(row) for row in self.db.execute(
            "SELECT entry_id, sense_id, title, content FROM notes WHERE corpus=? ORDER BY entry_id, sense_id", (self.corpus,))]

    def delete_notes(self):
        with self.db:
            self.db.execute("DELETE FROM notes WHERE corpus=?", (self.corpus,))

    def save_history(self, locations, position):
        with self.db:
            self.db.execute("DELETE FROM history WHERE corpus=?", (self.corpus,))
            self.db.executemany("INSERT INTO history(corpus,entry_id,sense_id,query,scroll) VALUES (?,?,?,?,?)",
                                [(self.corpus, loc.entry_id, loc.sense_id, loc.query, loc.scroll) for loc in locations])
            self.db.execute("INSERT INTO settings VALUES (?,?,?) ON CONFLICT(corpus,key) DO UPDATE SET value=excluded.value", (self.corpus, "history_position", json.dumps(position)))

    def history(self):
        return [dict(row) for row in self.db.execute("SELECT entry_id,sense_id,query,scroll FROM history WHERE corpus=? ORDER BY id", (self.corpus,))]
