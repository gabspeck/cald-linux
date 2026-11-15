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
