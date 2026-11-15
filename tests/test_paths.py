import json
from pathlib import Path

import pytest

from cald_native.paths import CorpusError, UserPaths, compare_manifest, corpus_root, manifest


def sample(path):
    (path / "cald3.data/headwd.skn").mkdir(parents=True)
    (path / "cald3.data/headwd.skn/config.cft").write_text("test")
    (path / "chrome").mkdir()
    (path / "chrome/cald3.jar").write_bytes(b"test archive")
    return path


def test_selection_and_storage_with_read_only_and_alternate_corpora(tmp_path):
    first = sample(tmp_path / "first")
    second = sample(tmp_path / "second")
    paths = UserPaths(*(tmp_path / n for n in ("data", "cache", "config")))
    for directory in (first, *[p for p in first.rglob("*") if p.is_dir()]):
        directory.chmod(0o555)
    paths.remember(corpus_root(first))
    assert paths.selected_corpus() == first
    assert paths.selected_corpus(second) == second
    assert not (first / "corpus.json").exists()
    assert json.loads(paths.selection.read_text())["path"] == str(first)


def test_missing_and_unsafe_corpus(tmp_path):
    with pytest.raises((CorpusError, FileNotFoundError)):
        corpus_root(tmp_path / "missing")
    with pytest.raises(CorpusError):
        corpus_root(tmp_path)
    corpus = sample(tmp_path / "corpus")
    paths = UserPaths(corpus / "data", tmp_path / "cache", tmp_path / "config")
    with pytest.raises(CorpusError, match="outside"):
        paths.prepare(corpus)


def test_manifest_catches_changes_and_added_files(tmp_path):
    corpus = sample(tmp_path)
    before = manifest(corpus)
    assert len(before["files"]) == 2
    assert not any(compare_manifest(corpus, before).values())
    (corpus / "chrome/cald3.jar").write_bytes(b"modified")
    assert compare_manifest(corpus, before)["changed"] == ["chrome/cald3.jar"]
    # The distribution holds only original files: anything new is reported.
    (corpus / "native").mkdir()
    (corpus / "native/generated").write_text("not an original")
    assert compare_manifest(corpus, before)["added"] == ["native/generated"]


def test_xdg_relative_values_are_ignored(tmp_path, monkeypatch):
    monkeypatch.setenv("XDG_DATA_HOME", "relative")
    monkeypatch.setenv("XDG_CACHE_HOME", str(tmp_path))
    paths = UserPaths.discover()
    assert paths.data == Path.home() / ".local/share/cald-native"
    assert paths.cache == tmp_path / "cald-native"


def test_installed_copies_find_the_corpus_by_variable_or_working_directory(tmp_path, monkeypatch):
    from cald_native import paths as module
    from cald_native.paths import CorpusError, UserPaths
    corpus = Path(__file__).resolve().parents[1] / "CALD3"
    user = UserPaths(tmp_path / "data", tmp_path / "cache", tmp_path / "config")
    # Pretend to be installed outside the corpus.
    monkeypatch.setattr(module, "__file__", str(tmp_path / "site/cald_native/paths.py"))
    monkeypatch.chdir(tmp_path)
    monkeypatch.delenv("CALD3_CORPUS", raising=False)
    with pytest.raises(CorpusError):
        user.selected_corpus()
    monkeypatch.setenv("CALD3_CORPUS", str(corpus))
    assert user.selected_corpus() == corpus
    monkeypatch.delenv("CALD3_CORPUS")
    monkeypatch.chdir(corpus)
    assert user.selected_corpus() == corpus
    monkeypatch.chdir(corpus.parent)
    assert user.selected_corpus() == corpus


def test_desktop_entry_installs_and_uninstalls(tmp_path, monkeypatch):
    from cald_native import desktop
    monkeypatch.setenv("XDG_DATA_HOME", str(tmp_path))
    result = desktop.install(Path(__file__).resolve().parents[1] / "CALD3")
    entry = Path(result["desktop_entry"]).read_text()
    assert "Exec=" in entry and "--corpus" in entry and "Icon=cald-native" in entry
    assert "Exec=" + result["exec"] + " --clipboard --quickfind" in entry
    assert Path(result["icon"]).read_bytes().startswith(b"<svg")
    assert set(desktop.uninstall()["removed"]) == {result["desktop_entry"], result["icon"]}
