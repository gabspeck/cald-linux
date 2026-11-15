"""Offline collection validation and streamed per-resource integrity manifests."""

from collections import Counter
import hashlib
import json
from pathlib import Path
import xml.etree.ElementTree as ET

from .corpus import Corpus
from .paths import CorpusError

REQUIRED_COLLECTIONS = {"fs", "popup_fs", "fs/include", "sound", "pict", "thumb", "study_pages", "exercises", "help", "st", "as", "extra/wordbuild", "extra/vending"}

def id_path(identifier):
    if not identifier.isdigit() or len(identifier) != 9:
        raise CorpusError(f"Invalid source identifier {identifier!r}")
    return f"{identifier[:5]}/{identifier[:7]}/{identifier}.xml"


def references(collection, node):
    if node.tag == "include" and "path" in node.attrib:
        yield "fs/include", node.attrib["path"], "include"
    if node.tag == "x" and "ref_entry" in node.attrib:
        yield "fs", id_path(node.attrib["ref_entry"]), "entry reference"
    if node.tag == "spoken-pron" and "file" in node.attrib:
        yield "sound", node.attrib["file"], "pronunciation"
    if node.tag == "cat-xref" and "code" in node.attrib:
        code = node.attrib["code"]
        yield "st", f"{code.ljust(4, '_')[:4]}/{code}.xml", "SMART category"
    if node.tag == "sk_img" and "file" in node.attrib:
        value = node.attrib["file"]
        if value.startswith("wordbuild/"):
            yield "extra/wordbuild", value.split("/", 1)[1] + ".HTM", "word building"
        elif value.startswith("vending/"):
            yield "extra/vending", value.split("/", 1)[1] + ".HTM", "verb endings"


def validate(root, *, resource_stream=None, progress=None):
    corpus = Corpus(root)
    report = {"format": 1, "collections": {}, "errors": [], "reference_counts": {},
              "reference_scope": "XML include, entry, pronunciation, SMART, word-building and verb-ending references; HTML/script adaptation is validated by its own feature checks."}
    discovered = sorted(REQUIRED_COLLECTIONS | {p.parent.relative_to(corpus.root / "cald3.data").as_posix().replace(".skn", "")
                        for p in (corpus.root / "cald3.data").rglob("config.cff")})
    counts = Counter()
    try:
        for name in discovered:
            info = {"resources": 0, "bytes": 0, "compressed_blocks": 0, "errors": 0}
            report["collections"][name] = info
            try:
                files = corpus.collection(name)
                column = files.files.column(files.content_field)
                for index in range(len(column.blocks)):
                    column.block(index)
                info["compressed_blocks"] = len(column.blocks)
                for path, row in files.paths.items():
                    info["resources"] += 1
                    if progress and info["resources"] % 2000 == 0:
                        progress(name, info["resources"])
                    try:
                        content = files.content(row)
                        info["bytes"] += len(content)
                        if resource_stream is not None:
                            resource_stream.write(json.dumps({"collection": name, "path": path, "size": len(content), "sha256": hashlib.sha256(content).hexdigest()}) + "\n")
                        if path.lower().endswith(".xml") and name in {"fs", "popup_fs", "fs/include", "as", "st"}:
                            if b"<!DOCTYPE" in content.upper() or b"<!ENTITY" in content.upper():
                                raise CorpusError("XML external entities and document types are not permitted")
                            element = ET.fromstring(content)
                            for node in element.iter():
                                for target, resource, kind in references(name, node):
                                    counts[kind] += 1
                                    if not corpus.has_resource(target, resource):
                                        raise CorpusError(f"Unresolved {kind}: {target}/{resource}")
                    except (OSError, ValueError, ET.ParseError) as error:
                        info["errors"] += 1
                        report["errors"].append({"collection": name, "resource": path, "message": str(error),
                                                 "recovery": "Check this resource against the original distribution; reselect a complete corpus if files are missing."})
            except (OSError, ValueError, KeyError) as error:
                info["errors"] += 1
                report["errors"].append({"collection": name, "message": str(error),
                                         "recovery": "Restore this collection from the original distribution, then run validation again."})
            if progress:
                progress(name, info["resources"])
        report["reference_counts"] = dict(counts)
        report["reconstructed_resources"] = [page.provenance() for _, page in sorted(corpus.reconstructions.items())]
        report["ok"] = not report["errors"]
        return report
    finally:
        corpus.close()
