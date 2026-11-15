from pathlib import Path
import sqlite3
import threading

import pytest

from cald_native.cache import BuildBusy, build_lock, cache_current, fingerprint
from cald_native.jobs import Cancelled, Jobs
from cald_native.search import build_index


CORPUS = Path(__file__).resolve().parents[1] / "CALD3"


def test_superseded_response_is_never_current():
    jobs = Jobs(workers=2)
    started, release, finished = threading.Event(), threading.Event(), threading.Event()
    received = []
    def slow(cancel):
        started.set()
        assert release.wait(2)
        return "old"
    def completed(channel, request, value, error):
        if jobs.current(channel, request):
            received.append(value)
        if value == "new":
            finished.set()
    old, old_future = jobs.submit("search", slow, completed)
    assert started.wait(2)
    new, new_future = jobs.submit("search", lambda cancel: "new", completed)
    assert finished.wait(2)
    release.set()
    old_future.result(timeout=2)
    new_future.result(timeout=2)
    assert received == ["new"]
    assert not jobs.current("search", old)
    jobs.close()


def test_build_lock_excludes_another_builder(tmp_path):
    output = tmp_path / "cache.sqlite"
    with build_lock(output):
        with pytest.raises(BuildBusy):
            with build_lock(output):
                pass
    with build_lock(output):
        pass


def test_cancelled_build_preserves_previous_cache(tmp_path):
    output = tmp_path / "cache.sqlite"
    output.write_bytes(b"previous cache")
    cancel = threading.Event()
    cancel.set()
    with pytest.raises(Cancelled):
        build_index(CORPUS, output, cancel=cancel)
    assert output.read_bytes() == b"previous cache"
    assert not list(tmp_path.glob("*.building"))


def test_cache_checks_version_identity_and_integrity(index_path, tmp_path):
    assert cache_current(CORPUS, index_path)
    dbpath = tmp_path / "invalid.sqlite"
    dbpath.write_bytes(b"corrupted database")
    assert not cache_current(CORPUS, dbpath)
    assert not cache_current(CORPUS, tmp_path / "absent.sqlite")
    with sqlite3.connect(dbpath := tmp_path / "wrong-version.sqlite") as db:
        db.execute("CREATE TABLE metadata(key,value)")
        db.executemany("INSERT INTO metadata VALUES (?,?)", [("version", "old"), ("corpus", "bad")])
    assert not cache_current(CORPUS, dbpath)


def test_changed_source_invalidates_fingerprint(tmp_path):
    (tmp_path / "chrome").mkdir()
    (tmp_path / "chrome/cald3.jar").write_bytes(b"one")
    head = tmp_path / "cald3.data/headwd.skn"
    head.mkdir(parents=True)
    (head / "config.cft").write_text("[DAT]")
    first = fingerprint(tmp_path)
    (tmp_path / "chrome/cald3.jar").write_bytes(b"two")
    assert fingerprint(tmp_path) != first
