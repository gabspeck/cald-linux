import io
import json
import struct
import zlib

from cald_native.validation import validate


def tiny_corpus(root, xml=b"<entry/>"):
    (root / "chrome").mkdir()
    (root / "chrome/cald3.jar").write_bytes(b"archive")
    head = root / "cald3.data/headwd.skn"
    head.mkdir(parents=True)
    (head / "config.cft").write_text("[DAT]\n")
    fs = root / "cald3.data/fs.skn"
    files, dirs = fs / "files.skn", fs / "dirs.skn"
    files.mkdir(parents=True)
    dirs.mkdir()
    (fs / "config.cff").write_text("[DIRTABLE]\nRSURL=native:dirs\nNAMEFIELD=NAME\nPARENTFIELD=PARENT\n[FILETABLE]\nRSURL=native:files\nNAMEFIELD=NAME\nPARENTFIELD=PARENT\nCONTENTFIELD=CONTENT\n")
    (dirs / "config.cft").write_text("[DAT]\nPATH=dirs.dat\n$NAME=DATA\n$NAME,OFFSET=UBYTE\n$PARENT=UBYTE\n[$NAME]\nPATH=NAME.tda\n")
    (dirs / "dirs.dat").write_bytes(b"\0\0")
    (dirs / "NAME.tda").write_bytes(b"\0")
    (files / "config.cft").write_text("[DAT]\nPATH=files.dat\n$CONTENT=DATA\n$CONTENT,OFFSET=UBYTE\n$NAME=DATA\n$NAME,OFFSET=UBYTE\n$PARENT=UBYTE\n[$CONTENT]\nPATH=CONTENT.tda\nCOMPRESSION=ZIP\nCATALOG=CONTENT.tda.tdz\n[$NAME]\nPATH=NAME.tda\n")
    (files / "files.dat").write_bytes(b"\0\0\0")
    (files / "NAME.tda").write_bytes(b"entry.xml\0")
    payload = xml + b"\0"
    compressed = zlib.compress(payload)
    (files / "CONTENT.tda").write_bytes(compressed)
    (files / "CONTENT.tda.tdz").write_bytes(struct.pack("<II", len(payload), len(compressed)))
    return files


def test_validation_reports_missing_collections_and_streams_resource_manifest(tmp_path):
    tiny_corpus(tmp_path)
    stream = io.StringIO()
    report = validate(tmp_path, resource_stream=stream)
    assert not report["ok"]
    assert report["collections"]["fs"]["errors"] == 0
    assert report["collections"]["sound"]["errors"] == 1
    assert report["collections"]["fs"]["resources"] == 1
    row = json.loads(stream.getvalue())
    assert row["path"] == "entry.xml"
    assert row["size"] == len(b"<entry/>")
    assert len(row["sha256"]) == 64
    assert all(error["recovery"] for error in report["errors"])


def test_truncated_collection_does_not_hide_others(tmp_path):
    files = tiny_corpus(tmp_path)
    (files / "CONTENT.tda").write_bytes(b"truncated")
    report = validate(tmp_path)
    assert report["collections"]["fs"]["errors"] == 1
    assert "Truncated" in next(e["message"] for e in report["errors"] if e["collection"] == "fs")
    assert "sound" in report["collections"]


def test_unresolved_references_are_actionable(tmp_path):
    tiny_corpus(tmp_path, b'<entry><x ref_entry="000000099"/></entry>')
    report = validate(tmp_path)
    error = next(e for e in report["errors"] if e["collection"] == "fs")
    assert error["resource"] == "entry.xml"
    assert "Unresolved entry reference" in error["message"]
    assert report["reference_counts"]["entry reference"] == 1
