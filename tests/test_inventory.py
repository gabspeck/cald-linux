from pathlib import Path

from cald_native.inventory import load_evidence, markdown, scan


CORPUS = Path(__file__).resolve().parents[1] / "CALD3"


def test_original_controls_and_preferences_have_inventory_entries():
    features = scan(CORPUS)
    assert len(features) > 1000
    assert len({f.key for f in features}) == len(features)
    for name in ["QUICKfind", "SUPERwrite", "Check Answers", "skpref.playlang", "recordSound", "deleteAllNotes"]:
        assert any(name.lower() in f.description.lower() for f in features), name
    assert all(f.source and f.line > 0 and f.capability and f.destination for f in features)
    assert any("plugs.jar" in f.source for f in features)
    assert any("components/skAnnotation.js" == f.source for f in features)
    assert any("exercises_menu.xul" in f.source for f in features)
    assert any(f.kind == "menu option" and "British English only" in f.description for f in features)
    assert any(f.kind == "menu option" and "CD_Pronouncing.pdf" in f.description for f in features)
    assert any(f.kind == "picture menu" and "abacus.htm" in f.description for f in features)


def test_checked_in_inventory_is_reproducible():
    expected = markdown(scan(CORPUS), load_evidence(CORPUS.parent / "docs/parity-evidence.json"))
    assert (CORPUS.parent / "docs/feature-parity.md").read_text() == expected


def test_excluded_rows_must_name_their_approval(tmp_path):
    import json
    import pytest
    path = tmp_path / "evidence.json"
    path.write_text(json.dumps({"x": {"status": "excluded", "evidence": "Not needed."}}))
    with pytest.raises(ValueError, match="approval"):
        load_evidence(path)
    path.write_text(json.dumps({"x": {"status": "excluded", "evidence": "Scope exception approved by the user."}}))
    assert load_evidence(path)["x"]["status"] == "excluded"


def test_cited_evidence_exists():
    # Evidence must point at real tests, documents and sources, not placeholders.
    import json
    import re
    root = CORPUS.parent
    records = json.loads((root / "docs/parity-evidence.json").read_text())
    missing = set()
    for record in records.values():
        for path, name in re.findall(r"((?:tests|docs|src)/[\w./-]+\.(?:py|md|js|html|json))(?:::(\w+))?", record["evidence"]):
            target = root / path
            if not target.is_file():
                missing.add(path)
            elif name and not re.search(rf"^def {name}\(", target.read_text(), re.M):
                missing.add(f"{path}::{name}")
    assert not missing, sorted(missing)
