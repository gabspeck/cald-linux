"""Preview and non-destructively import the original profile's text formats."""

import base64
import hashlib
import json
from pathlib import Path
import re
from urllib.parse import unquote

from .lookup import Lookup
from .paths import CorpusError


BOOL_PREFS = {"phonetic": "phonetics", "usspeak": "us_speakers", "ukspeak": "uk_speakers", "micro": "microphones",
              "grammar": "grammar", "irregular": "irregular", "SMART": "smart", "other": "other"}


def decode_field(value):
    return unquote(base64.b64decode(value, validate=True).decode("ascii"), encoding="utf-8", errors="strict")


def preview(profile, index_path):
    root = Path(profile).expanduser().resolve(strict=True)
    report = {"profile": str(root), "lists": [], "notes": [], "history": [], "preferences": {}, "issues": [], "sources": []}
    lookup = Lookup(index_path)
    def resolve(key):
        key = key.strip("'\" ")
        parts = key.split("|")
        sense = parts[-1]
        if not re.fullmatch(r"\d{9}", sense):
            raise ValueError("Unrecognized legacy entry reference")
        row = lookup.db.execute("SELECT entry_id FROM anchors WHERE source_id=?", (sense,)).fetchone()
        if row is None:
            raise ValueError(f"The selected dictionary has no entry for source sense {sense}")
        return row[0], sense
    def load(path):
        """Read one profile file; record it for import deduplication."""
        relative = path.relative_to(root).as_posix()
        if not path.resolve().is_relative_to(root):
            report["issues"].append({"source": relative, "message": "Symbolic link escapes the selected profile"})
            return None, relative
        raw = path.read_bytes()
        if len(raw) > 16 * 1024 * 1024:
            report["issues"].append({"source": relative, "message": "Profile file is too large"})
            return None, relative
        report["sources"].append(str(path.resolve()) + ":" + hashlib.sha256(raw).hexdigest())
        try:
            return raw.decode("utf-8-sig"), relative
        except UnicodeDecodeError:
            return raw.decode("latin-1"), relative

    def records(text, relative, first_line):
        """Yield (line number, fields) for the tab-separated record lines."""
        for line_number, line in enumerate(text.split("\n")[first_line:], first_line + 1):
            line = line.rstrip("\r")
            if line.strip():
                yield line_number, line.split("\t")

    def issue(relative, line_number, message):
        report["issues"].append({"source": relative, "line": line_number, "message": message})

    try:
        # Vocabulary lists: skBasketCollection("MyTopic") in topic.js. The index
        # maps each list name to a file id; list files hold "sense id TAB
        # base64(encodeURIComponent(node name))" lines without a title line.
        topics = root / "MyTopic"
        index_path = topics / "_basket_index_.txt"
        listed = set()
        if index_path.exists():
            text, relative = load(index_path)
            for line_number, fields in records(text or "", relative, 0):
                try:
                    if len(fields) < 2:
                        raise ValueError("Incomplete list index record")
                    name, identifier = fields[0].strip(), decode_field(fields[1])
                    if not name or len(name) > 100:
                        raise ValueError("Unsupported or empty list name")
                    if not re.fullmatch(r"\d{1,20}", identifier):
                        raise ValueError("Unrecognized list file id")
                except (ValueError, UnicodeError) as error:
                    issue(relative, line_number, str(error))
                    continue
                listed.add(identifier)
                list_path = topics / (identifier + ".txt")
                if not list_path.exists():
                    issue(relative, line_number, f"List {name!r} has no file {identifier}.txt")
                    continue
                list_text, list_relative = load(list_path)
                if list_text is None:
                    continue
                target = {"name": name, "members": [], "origin": report["sources"][-1]}
                report["lists"].append(target)
                for member_line, member in records(list_text, list_relative, 0):
                    try:
                        entry, sense = resolve(member[0])
                        target["members"].append({"entry_id": entry, "sense_id": sense})
                    except (ValueError, UnicodeError) as error:
                        issue(list_relative, member_line, str(error))
        for path in sorted(topics.glob("*.txt")) if topics.is_dir() else []:
            if path.name != "_basket_index_.txt" and path.stem not in listed:
                report["issues"].append({"source": path.relative_to(root).as_posix(),
                                         "message": "List file is not named in _basket_index_.txt; the original ignores it"})

        # Reading history: the skHistory basket written by skBasketManager in
        # panier/, a title line then "idx|sense id TAB base64(label)" lines.
        for path in sorted((root / "panier").glob("*.txt")):
            text, relative = load(path)
            if text is None:
                continue
            title = text.split("\n", 1)[0].strip()
            if title != "skHistory":
                report["issues"].append({"source": relative, "message": f"Unsupported basket {title!r}; the original keeps vocabulary lists in MyTopic"})
                continue
            for line_number, fields in records(text, relative, 1):
                try:
                    entry, sense = resolve(fields[0])
                    if len(fields) < 2:
                        raise ValueError("Incomplete history record")
                    report["history"].append({"entry_id": entry, "sense_id": sense, "query": decode_field(fields[1]),
                                              "scroll": 0.0, "origin": report["sources"][-1]})
                except (ValueError, UnicodeError) as error:
                    issue(relative, line_number, str(error))

        # Notes: skAnnotation files, a title line then "'idx|sense id' TAB
        # title TAB html TAB tree path TAB" lines, each field base64 encoded.
        for path in sorted((root / "annotation").glob("*.txt")):
            text, relative = load(path)
            if text is None:
                continue
            for line_number, fields in records(text, relative, 1):
                try:
                    entry, sense = resolve(fields[0])
                    if len(fields) < 4:
                        raise ValueError("Incomplete note record")
                    report["notes"].append({"entry_id": entry, "sense_id": sense, "title": decode_field(fields[1]),
                                            "content": decode_field(fields[2]), "origin": report["sources"][-1]})
                except (ValueError, UnicodeError) as error:
                    issue(relative, line_number, str(error))

        if (root / "prefs.js").exists():
            text, relative = load(root / "prefs.js")
            for line_number, line in enumerate((text or "").splitlines(), 1):
                match = re.fullmatch(r'\s*user_pref\("skpref\.([^"\n]+)",\s*(.*?)\);\s*', line)
                if not match:
                    continue
                try:
                    key, value = match[1], json.loads(match[2])
                    if key in BOOL_PREFS and type(value) is bool:
                        report["preferences"]["display_" + BOOL_PREFS[key]] = value
                    elif key == "lastSearch" and isinstance(value, str):
                        report["preferences"]["last_query"] = value
                    elif key == "playlang" and type(value) is int and value in (0, 1, 2):
                        report["preferences"]["autoplay"] = ["off", "UK", "US"][value]
                    elif key == "fontsize" and type(value) is int and value in (0, 1, 2):
                        report["preferences"]["text_size"] = ["Small", "Medium", "Large"][value]
                    else:
                        raise ValueError(f"Unsupported preference or value: {key}")
                except (ValueError, TypeError) as error:
                    issue(relative, line_number, str(error))
        return report
    finally:
        lookup.close()


def import_preview(store, report):
    """Commit a reviewed snapshot once; preserve native edits on conflicts."""
    imported = {"lists": 0, "members": 0, "notes": 0, "history": 0, "preferences": 0}
    with store.db:
        previous = {row[0] for row in store.db.execute("SELECT origin FROM imports WHERE corpus=?", (store.corpus,))}
        pending = set(report["sources"]) - previous
        for record in report["lists"]:
            if record["origin"] not in pending:
                continue
            row = store.db.execute("SELECT id FROM lists WHERE corpus=? AND name=? COLLATE NOCASE", (store.corpus, record["name"])).fetchone()
            if row:
                identifier = row[0]
            else:
                identifier = store.db.execute("INSERT INTO lists(corpus,name) VALUES (?,?)", (store.corpus, record["name"])).lastrowid
                imported["lists"] += 1
            for member in record["members"]:
                cursor = store.db.execute("INSERT INTO members VALUES (?,?,?) ON CONFLICT(list_id,entry_id,sense_id) DO NOTHING", (identifier, member["entry_id"], member["sense_id"]))
                imported["members"] += cursor.rowcount
        for record in report["notes"]:
            if record["origin"] in pending:
                cursor = store.db.execute("INSERT INTO notes VALUES (?,?,?,?,?) ON CONFLICT(corpus,entry_id,sense_id) DO NOTHING", (store.corpus, record["entry_id"], record["sense_id"], record["content"], record["title"]))
                imported["notes"] += cursor.rowcount
        for record in report["history"]:
            if record["origin"] in pending:
                existing = store.db.execute("SELECT 1 FROM history WHERE corpus=? AND entry_id=? AND sense_id=? AND query=?", (store.corpus, record["entry_id"], record["sense_id"], record["query"])).fetchone()
                if not existing:
                    store.db.execute("INSERT INTO history(corpus,entry_id,sense_id,query,scroll) VALUES (?,?,?,?,?)", (store.corpus, record["entry_id"], record["sense_id"], record["query"], record["scroll"]))
                    imported["history"] += 1
        if pending:
            for key, value in report["preferences"].items():
                cursor = store.db.execute("INSERT INTO settings VALUES (?,?,?) ON CONFLICT(corpus,key) DO NOTHING", (store.corpus, key, json.dumps(value)))
                imported["preferences"] += cursor.rowcount
            for origin in pending:
                store.db.execute("INSERT INTO imports VALUES (?,?,?)", (store.corpus, origin, json.dumps(imported)))
    return imported
