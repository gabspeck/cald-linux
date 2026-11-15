"""Recover known missing SMART pages from the surviving source index.

Recovery supplies category labels and exact indexed sense associations. It does
not infer hierarchy from the spelling of a category code or change source data.
"""

from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import tempfile
import xml.etree.ElementTree as ET

from .corpus import Table, clean_path, inside
from .paths import CorpusError


RECOVERY_VERSION = 1
RECOVERABLE_CODES = frozenset({"IID", "KJAA", "F+B"})


def category_path(code):
    if not code or len(code) > 30 or any(character not in "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789#$%+-_~" for character in code):
        raise CorpusError(f"Invalid SMART category code: {code!r}")
    return f"{code.ljust(4, '_')[:4]}/{code}.xml"


def recoverable_code(path):
    path = clean_path(path)
    return next((code for code in RECOVERABLE_CODES if path == category_path(code)), None)


@dataclass(frozen=True)
class RecoveredResult:
    source_row: int
    sense_id: str
    sense_path: str
    display: str
    label: str


@dataclass(frozen=True)
class RecoveredCategory:
    code: str
    title: str
    results: tuple[RecoveredResult, ...]

    def xml(self):
        root = ET.Element("thes", {"id": self.code, "reconstructed": "true", "recovery-version": str(RECOVERY_VERSION)})
        parent = ET.SubElement(root, "parent")
        ET.SubElement(parent, "id").text = ""
        ET.SubElement(parent, "description").text = "SMART thesaurus"
        me = ET.SubElement(root, "me")
        ET.SubElement(me, "id").text = self.code
        ET.SubElement(me, "description").text = self.title
        note = ET.SubElement(root, "reconstruction", {"hierarchy": "unavailable"})
        note.text = ("Reconstructed from the original category labels and indexed word associations. "
                     "The original category page and its hierarchy details are unavailable.")
        results = ET.SubElement(root, "results", {"count": str(len(self.results))})
        for result in self.results:
            element = ET.SubElement(results, "result", {"guid": result.sense_id, "source-row": str(result.source_row),
                                                       "collection": "as", "path": result.sense_path})
            ET.SubElement(element, "label").text = result.label
            display = ET.SubElement(element, "display")
            display.append(ET.fromstring(result.display))
        return ET.tostring(root, encoding="utf-8", xml_declaration=True)

    def provenance(self):
        return {"code": self.code, "title": self.title, "path": category_path(self.code),
                "reconstructed": True, "hierarchy": "unavailable", "recovery_version": RECOVERY_VERSION,
                "source_index": "cald3.data/st.skn/arl.skn/idx_index.skn/wordlist/tok.skn",
                "source_records": "cald3.data/st.skn/arl.skn",
                "label_sources": [f"cald3.data/as.skn/{r.sense_path}" for r in self.results],
                "source_rows": [r.source_row for r in self.results],
                "sense_ids": [r.sense_id for r in self.results],
                "result_count": len(self.results), "sha256": hashlib.sha256(self.xml()).hexdigest()}


def reconstruct_category(corpus, code):
    if code not in RECOVERABLE_CODES:
        raise CorpusError(f"No reconstruction is defined for SMART category {code!r}")
    if category_path(code) in corpus.collection("st").paths:
        raise CorpusError(f"SMART category {code} already exists; its original page must be used")
    base = corpus.root / "cald3.data/st.skn/arl.skn"
    tokens = Table(corpus.root, base / "idx_index.skn/wordlist/tok.skn")
    records = None
    try:
        token_rows = [i for i in range(len(tokens)) if tokens.text(i, "TOKEN") == code]
        if len(token_rows) != 1:
            raise CorpusError(f"Expected one surviving SMART token for {code}, found {len(token_rows)}")
        records = Table(corpus.root, base)
        titles = set()
        results = []
        seen = set()
        for occurrence in tokens.linked(token_rows[0], "OCC"):
            row = occurrence["a_id"]
            record = records.record(row)
            # Advanced-search sense documents preserve both category labels and IDs.
            source = corpus.read("as", record["id"])
            if b"<!DOCTYPE" in source.upper() or b"<!ENTITY" in source.upper():
                raise CorpusError(f"Unsafe source XML for reconstruction of {code}")
            sense = ET.fromstring(source)
            if sense.get("id") != record["guid"]:
                raise CorpusError(f"Mismatched indexed sense while reconstructing {code}")
            labels = {"".join(node.itertext()).strip() for node in sense.iter("cat-xref") if node.get("code") == code}
            if not labels or "" in labels:
                raise CorpusError(f"Missing category label on indexed sense {record['guid']} for {code}")
            titles.update(labels)
            identity = (record["guid"], record["display"])
            if identity in seen:
                continue
            seen.add(identity)
            display = ET.fromstring(record["display"])
            head = next((node for node in display.iter() if node.tag in ("hw", "w")), None)
            label = "".join((head if head is not None else display).itertext()).strip()
            results.append(RecoveredResult(row, record["guid"], record["id"], record["display"], label))
        if len(titles) != 1 or not results:
            raise CorpusError(f"Cannot unambiguously reconstruct {code}: labels={sorted(titles)}, results={len(results)}")
        return RecoveredCategory(code, titles.pop(), tuple(results))
    finally:
        tokens.close()
        if records is not None:
            records.close()


def export_reconstructed(corpus, output):
    output = Path(output).expanduser().resolve()
    if output.is_relative_to(corpus.root):
        raise CorpusError("Export reconstructed pages outside the original CALD3 distribution")
    # Generate everything before writing any artifacts so invalid source data
    # cannot leave a plausible-looking incomplete recovery set.
    pages = [reconstruct_category(corpus, code) for code in sorted(RECOVERABLE_CODES)
             if category_path(code) not in corpus.collection("st").paths]
    output.mkdir(parents=True, exist_ok=True)
    targets = [category_path(page.code) for page in pages] + ["provenance.json"]
    for relative in targets:
        inside(output, output / relative)
    def write(relative, content):
        path = inside(output, output / relative)
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=".reconstructed-", delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(content)
        try:
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)
    for page in pages:
        write(category_path(page.code), page.xml())
    report = {"format": 1, "pages": [page.provenance() for page in pages]}
    write("provenance.json", (json.dumps(report, indent=2) + "\n").encode())
    return report
