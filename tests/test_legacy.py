import base64
import hashlib
from pathlib import Path
import sqlite3
from urllib.parse import quote

import pytest

from cald_native.legacy import import_preview, preview
from cald_native.storage import Store


def encoded(text):
    # btoa(encodeURIComponent(text)), as the original components write fields.
    return base64.b64encode(quote(text, safe="~()*!.'-_").encode()).decode()


def basket(pairs):
    # skBasket.save(): "key TAB btoa(encodeURIComponent(value)) LF" per item, no title.
    return "".join(f"{key}\t{encoded(value)}\n" for key, value in pairs)


def profile(root):
    (root / "MyTopic").mkdir(parents=True)
    (root / "panier").mkdir()
    (root / "annotation").mkdir()
    # topic.js: skBasketCollection("MyTopic") indexes list names to file ids.
    (root / "MyTopic/_basket_index_.txt").write_text(basket([("Study", "1194000000001"), ("Gone", "1194000000002")]))
    (root / "MyTopic/1194000000001.txt").write_text(basket([("000000004", "gwblock"), ("000000013", "gwblock"), ("999999999", "sense")]))
    (root / "MyTopic/1194000000003.txt").write_text(basket([("000000004", "gwblock")]))
    # skHistory basket (skBasketManager): title line, then "idx|sense TAB label".
    (root / "panier/panier1.txt").write_text("skHistory\n0|000000004\t" + encoded("A letter") + "\n")
    (root / "panier/panier2.txt").write_text("Other basket\n0|000000004\t" + encoded("x") + "\n")
    (root / "annotation/annotation1.txt").write_text("CALD3 notes\n'0|000000004'\t" + encoded("Alphabet café") + "\t" + encoded("Personal\ntext & <literal>") + "\t" + encoded("") + "\t\n")
    (root / "prefs.js").write_text('user_pref("skpref.playlang", 2);\nuser_pref("skpref.fontsize", 2);\nuser_pref("skpref.phonetic", false);\nuser_pref("skpref.lastSearch", "dictionary");\nuser_pref("skpref.unknown", 9);\n')
    return root


def checksums(root):
    return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in root.rglob("*") if p.is_file()}


def test_preview_and_import_preserve_source_associations_and_files(index_path, tmp_path):
    original = profile(tmp_path / "original")
    before = checksums(original)
    report = preview(original, index_path)
    assert [record["name"] for record in report["lists"]] == ["Study"]
    assert [(m["entry_id"], m["sense_id"]) for m in report["lists"][0]["members"]] == [("000000000", "000000004"), ("000000000", "000000013")]
    assert len(report["notes"]) == 1
    assert report["notes"][0]["title"] == "Alphabet café"
    assert report["notes"][0]["content"] == "Personal\ntext & <literal>"
    assert len(report["history"]) == 1
    assert report["preferences"]["autoplay"] == "US"
    assert report["preferences"]["display_phonetics"] is False
    messages = sorted(issue["message"] for issue in report["issues"])
    assert len(messages) == 5, messages
    assert any("999999999" in message for message in messages)  # unresolved member
    assert any("'Gone' has no file" in message for message in messages)  # index names a missing file
    assert any("not named in _basket_index_" in message for message in messages)  # orphan list file
    assert any("Unsupported basket 'Other basket'" in message for message in messages)
    assert any("skpref.unknown" in message or "unknown" in message for message in messages)
    store = Store(tmp_path / "native/user.sqlite", "source")
    imported = import_preview(store, report)
    assert imported["members"] == 2 and imported["notes"] == 1
    assert len(store.members(store.lists()[0]["id"])) == 2
    assert store.note("000000000", "000000004") == "Personal\ntext & <literal>"
    assert store.note_title("000000000", "000000004") == "Alphabet café"
    assert store.history()[0]["sense_id"] == "000000004"
    assert checksums(original) == before
    store.save_note("000000000", "Edited natively", "000000004")
    assert not any(import_preview(store, report).values())
    assert store.note("000000000", "000000004") == "Edited natively"
    store.close()


def test_failed_import_rolls_back_every_record(index_path, tmp_path):
    report = preview(profile(tmp_path / "original"), index_path)
    report["notes"][0]["content"] = None
    store = Store(tmp_path / "native/user.sqlite", "source")
    with pytest.raises(sqlite3.IntegrityError):
        import_preview(store, report)
    assert store.lists() == []
    assert store.db.execute("SELECT count(*) FROM imports").fetchone()[0] == 0
    store.close()


def test_profile_symlink_escape_is_reported(index_path, tmp_path):
    original = profile(tmp_path / "original")
    external = tmp_path / "outside.txt"
    external.write_text("outside")
    (original / "annotation/escape.txt").symlink_to(external)
    report = preview(original, index_path)
    assert any("escapes" in issue["message"] for issue in report["issues"])


def test_import_dialog_previews_commits_and_skips_repeats(index_path, tmp_path, qt_app, monkeypatch):
    from PySide6.QtWidgets import QMainWindow, QMessageBox, QPlainTextEdit
    from cald_native.import_dialog import ImportDialog
    original = profile(tmp_path / "original")
    before = checksums(original)
    window = QMainWindow()
    window.index_path = index_path
    window.store = Store(tmp_path / "native/user.sqlite", "source")
    reloaded = []
    window.reload_personal_state = lambda: reloaded.append(True)
    messages = []
    monkeypatch.setattr(QMessageBox, "information", lambda parent, title, text: messages.append(text))
    dialog = ImportDialog(window, original)
    preview_text = dialog.findChild(QPlainTextEdit).toPlainText()
    assert "Found 1 lists with 2 saved meanings, 1 notes, 1 history entries" in dialog.summary.text()
    assert "List: Study (2 meanings)" in preview_text
    assert "MyTopic/1194000000001.txt, line 3" in preview_text
    assert "Unsupported basket 'Other basket'" in preview_text
    dialog.commit()
    assert messages[-1].startswith("Imported 1 lists, 2 saved meanings, 1 notes, 1 history entries")
    assert reloaded and window.store.lists()[0]["name"] == "Study"
    ImportDialog(window, original).commit()
    assert messages[-1].startswith("Nothing new to import")
    assert len(window.store.members(window.store.lists()[0]["id"])) == 2
    assert checksums(original) == before
    window.store.close()
