"""Corpus cache identity and interprocess build coordination."""

from contextlib import contextmanager
import fcntl
import hashlib
import json
from pathlib import Path
import sqlite3

from .jobs import check_cancelled
from .paths import original_files


class BuildBusy(RuntimeError):
    pass


def fingerprint(root, cancel=None):
    files = {}
    for path, relative in original_files(root):
        check_cancelled(cancel)
        digest = hashlib.sha256()
        with path.open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                check_cancelled(cancel)
                digest.update(chunk)
        files[relative] = {"size": path.stat().st_size, "sha256": digest.hexdigest()}
    return hashlib.sha256(json.dumps({"format": 1, "files": files}, sort_keys=True).encode()).hexdigest()


@contextmanager
def build_lock(output):
    path = Path(output).with_suffix(Path(output).suffix + ".lock")
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a") as stream:
        try:
            fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise BuildBusy("Another CALD3 process is building this cache. Retry after it finishes.") from error
        try:
            yield
        finally:
            fcntl.flock(stream, fcntl.LOCK_UN)


def cache_current(root, output, *, cancel=None):
    from .search import INDEX_VERSION
    try:
        with sqlite3.connect(Path(output).resolve().as_uri() + "?mode=ro", uri=True) as db:
            values = dict(db.execute("SELECT key,value FROM metadata"))
            if values.get("version") != str(INDEX_VERSION):
                return False
            if db.execute("PRAGMA quick_check").fetchone()[0] != "ok":
                return False
            return values.get("corpus") == fingerprint(root, cancel)
    except (OSError, sqlite3.DatabaseError):
        return False


def ensure_index(root, output, *, cancel=None, progress=None):
    from .search import build_index
    check_cancelled(cancel)
    if cache_current(root, output, cancel=cancel):
        return Path(output)
    build_index(root, output, cancel=cancel, progress=progress)
    return Path(output)
