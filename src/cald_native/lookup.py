"""Lookup against preserved source postings, including positional phrases."""

from bisect import bisect_left
from dataclasses import dataclass
import difflib
import fnmatch
import html
import json
from pathlib import Path
import re
import sqlite3
import unicodedata


class QueryError(ValueError):
    pass


def simplify(text):
    return "".join(c for c in unicodedata.normalize("NFKD", text.casefold()) if not unicodedata.combining(c))


def browse_key(text):
    # Matches the punctuation and whitespace stripping in getApproxIdSearch.
    return simplify(re.sub(r"[ .*?;!()+,\[:\]<>^_`\-{}~]", "", html.unescape(text)))


def plain(text):
    return html.unescape(re.sub(r"<[^>]*>", "", text))


@dataclass(frozen=True)
class Result:
    collection: str
    source_row: int
    sense_id: str
    entry_id: str
    entry_path: str
    display: str
    # ARL "context" names the block the original boxes; "highlight" is where it scrolls.
    context: str = ""
    highlight: str = ""

    @property
    def text(self):
        return plain(self.display)


class Lookup:
    def __init__(self, path):
        self.db = sqlite3.connect(Path(path).resolve().as_uri() + "?mode=ro", uri=True)
        self.db.row_factory = sqlite3.Row
        self.tokens = {}
        self.words = None

    def close(self):
        self.db.close()

    def vocabulary(self, collection):
        if collection not in ("fs", "as", "st"):
            raise QueryError("Unknown search collection")
        if collection not in self.tokens:
            mapping = {}
            for row in self.db.execute("SELECT source_row,token FROM tokens WHERE collection=?", (collection,)):
                key = row["token"] if collection == "st" else simplify(row["token"])
                mapping.setdefault(key, []).append(row["source_row"])
            self.tokens[collection] = mapping
        return self.tokens[collection]

    def term(self, text, collection):
        vocabulary = self.vocabulary(collection)
        text = text if collection == "st" else simplify(text)
        if any(c in text for c in "*?"):
            ids = [i for key, rows in vocabulary.items() if fnmatch.fnmatchcase(key, text) for i in rows]
        else:
            ids = vocabulary.get(text, [])
        positions = {}
        for start in range(0, len(ids), 800):
            subset = ids[start:start + 800]
            sql = "SELECT record_row,structure,positions FROM postings WHERE collection=? AND token_row IN (" + ",".join("?" for _ in subset) + ")"
            for row in self.db.execute(sql, (collection, *subset)):
                by_structure = positions.setdefault(row["record_row"], {})
                by_structure.setdefault(row["structure"], set()).update(json.loads(row["positions"]))
        return positions

    def phrase(self, text, collection):
        words = text.split()
        if not words:
            raise QueryError("A quoted phrase cannot be empty.")
        postings = [self.term(word, collection) for word in words]
        common = set(postings[0]).intersection(*(set(p) for p in postings[1:]))
        result = set()
        for row in common:
            for structure, starts in postings[0][row].items():
                if any(all(start + offset in postings[offset][row].get(structure, set())
                           for offset in range(1, len(words))) for start in starts):
                    result.add(row)
                    break
        return result

    def evaluate(self, query, collection):
        if len(query) > 1000:
            raise QueryError("The query is too long.")
        # Preserve source field-code tokens (|1|), wildcard symbols and quotes.
        query = (query if collection == "st" else re.sub(r"[.;!()+,\[:\]<>^_`\-{}~]", "", query)).strip()
        query = query.replace("/", " ")
        lexemes = []
        pattern = re.compile(r'\s*(\|\d+\||"[^"\n]*"|[&|]|[^\s"&|]+)')
        offset = 0
        while offset < len(query):
            match = pattern.match(query, offset)
            if not match:
                raise QueryError("Unclosed quotation mark or malformed expression.")
            lexemes.append(match[1])
            offset = match.end()
        if not lexemes:
            return set()
        # Source result order is preserved after set operations. Whitespace and
        # & intersect; | joins alternatives. Quotes require adjacent positions.
        groups = []
        current = None
        need_operand = True
        for token in lexemes:
            if token in ("&", "|"):
                if need_operand:
                    raise QueryError("A search operator needs a word on each side.")
                if token == "|":
                    groups.append(current)
                    current = None
                need_operand = True
                continue
            found = self.phrase(token[1:-1], collection) if token.startswith('"') else set(self.term(token, collection))
            current = found if current is None else current & found
            need_operand = False
        if need_operand:
            raise QueryError("A search operator needs a word on each side.")
        groups.append(current)
        return set().union(*groups)

    def search(self, query, collection="fs", *, limit=None):
        ids = sorted(self.evaluate(query, collection))
        results = []
        seen = set()
        for start in range(0, len(ids), 800):
            subset = ids[start:start + 800]
            sql = """SELECT r.*,a.entry_id,e.path AS entry_path FROM records r
                     JOIN anchors a ON a.source_id=r.source_id JOIN entries e ON e.source_id=a.entry_id
                     WHERE r.collection=? AND r.source_row IN (""" + ",".join("?" for _ in subset) + ") ORDER BY r.source_row"
            for row in self.db.execute(sql, (collection, *subset)):
                display = re.sub(r"^<span[^>]+>", "", row["display"])
                identity = (row["source_id"], display)
                if identity in seen:
                    continue
                seen.add(identity)
                payload = json.loads(row["payload"])
                results.append(Result(collection, row["source_row"], row["source_id"], row["entry_id"], row["entry_path"], row["display"],
                                      payload.get("context") or "", payload.get("highlight") or ""))
                if limit is not None and len(results) >= limit:
                    return results
        return results

    def headword(self, label, collection="fs"):
        """Results whose headword text is exactly label.

        Fallback for word-list choices: the query rule removes hyphens,
        apostrophes and brackets, so a label such as "aide-mémoire" finds
        nothing as typed (also in the original)."""
        def same_headword(text):
            # The word list writes "$64000", the entry "$64,000".
            return re.sub(r"(?<=\d),(?=\d)", "", text.strip())
        words = re.findall(r"[^\W\d]+", label) or re.findall(r"\w+", label)
        if not words:
            return []
        longest = max(words, key=len)
        results, seen = [], set()
        rows = self.db.execute("""SELECT r.*, a.entry_id, e.path AS entry_path FROM records r
            JOIN anchors a ON a.source_id=r.source_id JOIN entries e ON e.source_id=a.entry_id
            WHERE r.collection=? AND r.display LIKE ? ORDER BY r.source_row""", (collection, f"%{longest}%"))
        for row in rows:
            match = re.search(r"<hw>(.*?)</hw>", row["display"])
            if not match or same_headword(plain(match[1])) != same_headword(label):
                continue
            display = re.sub(r"^<span[^>]+>", "", row["display"])
            if (row["source_id"], display) in seen:
                continue
            seen.add((row["source_id"], display))
            payload = json.loads(row["payload"])
            results.append(Result(collection, row["source_row"], row["source_id"], row["entry_id"], row["entry_path"], row["display"],
                                  payload.get("context") or "", payload.get("highlight") or ""))
        return results

    def headwords(self):
        if self.words is None:
            self.words = [(row["source_row"], plain(row["label"]), row["search"])
                          for row in self.db.execute("SELECT * FROM headwords ORDER BY source_row")]
        return self.words

    def alphabetical(self, query):
        if not hasattr(self, "ordered_words"):
            self.ordered_words = sorted((key, row) for row, _, key in self.headwords())
        keys = self.ordered_words
        pos = min(bisect_left(keys, (browse_key(query), -1)), len(keys) - 1)
        return keys[pos][1]

    def suggestions(self, query, *, limit=8):
        normalized = browse_key(query)
        labels = {}
        for _, label, key in self.headwords():
            labels.setdefault(key, []).append(label)
        candidates = difflib.get_close_matches(normalized, labels, n=limit, cutoff=0.65)
        return [labels[key][0] for key in candidates]
