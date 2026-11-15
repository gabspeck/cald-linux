"""Reproducible source-control inventory; inclusion never implies parity."""

from dataclasses import dataclass
import hashlib
import re
from pathlib import Path
import zipfile


@dataclass(frozen=True)
class Feature:
    source: str
    line: int
    kind: str
    description: str
    capability: str
    destination: str

    @property
    def key(self):
        return hashlib.sha256(f"{self.source}:{self.line}:{self.kind}:{self.description}".encode()).hexdigest()[:16]


def destination(source):
    name = source.lower()
    for tokens, capability, view in [
        (("exer", "ex_standard"), "learning-content", "Exercises"),
        (("study",), "learning-content", "Study pages"),
        (("pron", "mp3", "sound"), "pronunciation-practice", "Pronunciation practice"),
        (("smart", "adv", "picture"), "lexical-discovery", "Discovery"),
        (("topic", "basket", "annotation", "option", "history", "pref"), "personal-library", "Lists, notes and preferences"),
        (("quick", "clip", "print", "super"), "desktop-integration", "Desktop modes and output"),
        (("help", "popupmanager", "download"), "native-application", "Application and help"),
    ]:
        if any(token in name for token in tokens):
            return capability, view
    return "dictionary-lookup", "Dictionary and entry actions"


def source_texts(corpus):
    corpus = Path(corpus)
    for relative in ("chrome/cald3.jar", "chrome/plugs.jar", "cald3.data/custom.jar"):
        with zipfile.ZipFile(corpus / relative) as archive:
            for member in sorted(archive.namelist()):
                if member.endswith((".xml", ".xul", ".js")):
                    yield f"{relative}!/{member}", archive.read(member).decode("utf-8", errors="replace")
    for folder in ("components", "defaults", "greprefs"):
        for path in sorted((corpus / folder).rglob("*.js")):
            yield path.relative_to(corpus).as_posix(), path.read_text(errors="replace")


def scan(corpus):
    features = []
    for source, original in source_texts(corpus):
        # Keep line offsets while excluding commented-out markup.
        text = re.sub(r"<!--.*?-->", lambda m: "\n" * m[0].count("\n"), original, flags=re.S)
        capability, view = destination(source)
        for match in re.finditer(r"<([\w:-]+)\b([^<>]*?)>", text, flags=re.S):
            tag, attributes = match.groups()
            attrs = dict((m[1], m[3]) for m in re.finditer(r'''([\w:-]+)\s*=\s*(["'])(.*?)\2''', attributes, re.S))
            actions = {k: v for k, v in attrs.items() if k.startswith("on") or k in ("command", "funcCall")}
            is_control = tag.lower().split(":")[-1] in ("button", "menuitem", "checkbox", "radio", "textbox", "tab", "skquickfind", "skhistoryspace")
            if not (actions or is_control):
                continue
            identity = attrs.get("label") or attrs.get("tooltiptext") or attrs.get("id") or attrs.get("class") or tag
            detail = identity + ("; " + "; ".join(f"{k}={v}" for k, v in sorted(actions.items())) if actions else "")
            features.append(Feature(source, text.count("\n", 0, match.start()) + 1, "control", detail, capability, view))
        for pattern, kind in [(r"\bfunction\s+([\w$]+)\s*\(", "handler"),
                              # Entry markup gets its interactive behavior from XBL
                              # bindings attached in CSS, not from on* attributes.
                              (r'<(?:xbl:)?binding\s+id="([^"]+)"', "binding"),
                              (r'''(?:skpref\.[\w.]+)''', "preference"),
                              (r'\b(POPUP_[A-Z_]+|WINDOW_(?:NORMAL|QUICK|SUPER))\s*=', "mode")]:
            seen = set()
            for match in re.finditer(pattern, text):
                value = match[1] if match.lastindex else match[0]
                if value in seen:
                    continue
                seen.add(value)
                features.append(Feature(source, text.count("\n", 0, match.start()) + 1, kind, value, capability, view))
        if "custom.jar" in source:
            for match in re.finditer(r'\[\s*"([^"\n]+)"\s*,\s*"([^"\n]+)"\s*\]', text):
                features.append(Feature(source, text.count("\n", 0, match.start()) + 1, "menu option", f"{match[1]} -> {match[2]}", capability, view))
    for path in sorted((Path(corpus) / "cald3.data").rglob("config.cf*")):
        relative = path.relative_to(corpus).as_posix()
        capability, view = destination(relative)
        features.append(Feature(relative, 1, "resource", relative, capability, view))
    from .corpus import Table
    table = Table(Path(corpus).resolve(), Path(corpus).resolve() / "cald3.data/pict.skn/toc.skn")
    try:
        for row in range(len(table)):
            description = f"row {row}: {table.text(row, 'TITLE')} -> {table.text(row, 'REF')}"
            features.append(Feature("cald3.data/pict.skn/toc.skn/config.cft", 1, "picture menu", description, "lexical-discovery", "Picture dictionary"))
    finally:
        table.close()
    return features


# excluded: an approved scope exception; its evidence names the approval.
# internal: the old runtime's plumbing (handlers, widget bindings, table
# layouts) with no user-facing behaviour of its own; not counted for parity.
STATUSES = ("pending", "partial", "verified", "blocked", "excluded", "internal")


def load_evidence(path):
    """Hand-maintained status overlay keyed by feature ID; see the inventory header."""
    import json
    path = Path(path)
    if not path.exists():
        return {}
    records = json.loads(path.read_text())
    for key, record in records.items():
        if set(record) != {"status", "evidence"} or record["status"] not in STATUSES:
            raise ValueError(f"Invalid parity evidence record {key}")
        if record["status"] != "pending" and not record["evidence"].strip():
            raise ValueError(f"Parity evidence record {key} needs evidence")
        if record["status"] == "excluded" and "approved" not in record["evidence"]:
            raise ValueError(f"Excluded parity record {key} must name the scope approval")
    return records


def markdown(features, evidence=None):
    evidence = evidence or {}
    unknown = set(evidence) - {f.key for f in features}
    if unknown:
        raise ValueError(f"Parity evidence names unknown features: {sorted(unknown)}")
    def cell(value):
        return value.replace("|", "&#124;").replace("\n", " ").replace("\r", " ")
    lines = ["# Source feature parity inventory", "",
             "Generated by `python -m cald_native.inventory --corpus CALD3 --output docs/feature-parity.md`.", "",
             "This conservative inventory includes shared handlers and resources as well as visible controls.",
             "Destinations are implementation targets, not evidence of completion. Every row begins pending;",
             "`docs/parity-evidence.json` sets a row's status (pending, partial, verified, blocked, excluded, internal) and evidence;",
             "excluded marks an approved scope exception, and its evidence names the approval; internal marks the",
             "original runtime's plumbing (handlers, widget bindings, table layouts), which is not counted for parity.",
             "Includes custom advanced filters, study topics, and the corpus picture table of contents. "
             + ("No row is pending, partial or blocked; see the README for the parity statement and its approved exceptions."
                if all(evidence.get(f.key, {}).get("status", "pending") in ("verified", "excluded", "internal") for f in features)
                else "No full parity claim is made."), "",
             "Status totals: " + ", ".join(f"{status} {sum(1 for f in features if evidence.get(f.key, {}).get('status', 'pending') == status)}" for status in STATUSES) + ".", "",
             "| ID | Source and line | Kind | Source feature / action | Capability | Native destination | Status | Evidence |",
             "| --- | --- | --- | --- | --- | --- | --- | --- |"]
    for f in features:
        record = evidence.get(f.key, {"status": "pending", "evidence": ""})
        lines.append("| " + " | ".join(map(cell, [f.key, f"{f.source}:{f.line}", f.kind, f.description, f.capability, f.destination,
                                                  record["status"], record["evidence"] or "—"])) + " |")
    return "\n".join(lines) + "\n"


def main():
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--corpus", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    features = scan(args.corpus)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(markdown(features, load_evidence(args.output.parent / "parity-evidence.json")))
    print(f"Wrote {len(features)} source inventory records to {args.output}")


if __name__ == "__main__":
    main()
