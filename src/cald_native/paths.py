"""Corpus selection, XDG locations, and original-file integrity manifests."""

from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path


class CorpusError(ValueError):
    """The selected corpus cannot be used."""


def corpus_root(path):
    root = Path(path).expanduser().resolve(strict=True)
    for relative in ("cald3.data/headwd.skn/config.cft", "chrome/cald3.jar"):
        file = root / relative
        if not file.resolve().is_relative_to(root) or not file.is_file():
            raise CorpusError(f"Missing or unsafe {relative} in {root}. Select the original CALD3 directory.")
    return root


@dataclass(frozen=True)
class UserPaths:
    data: Path
    cache: Path
    config: Path

    @classmethod
    def discover(cls):
        def location(variable, default):
            value = Path(os.environ.get(variable, ""))
            # XDG requires absolute values; ignore empty and relative ones.
            base = value if value.is_absolute() else Path.home() / default
            return base / "cald-native"
        return cls(location("XDG_DATA_HOME", ".local/share"),
                   location("XDG_CACHE_HOME", ".cache"),
                   location("XDG_CONFIG_HOME", ".config"))

    def prepare(self, corpus):
        for folder in (self.data, self.cache, self.config):
            if folder.resolve().is_relative_to(corpus):
                raise CorpusError(f"User storage {folder} must be outside the CALD3 corpus.")
            folder.mkdir(parents=True, exist_ok=True)

    @property
    def selection(self):
        return self.config / "corpus.json"

    def selected_corpus(self, explicit=None):
        if explicit:
            return corpus_root(explicit)
        if os.environ.get("CALD3_CORPUS"):
            return corpus_root(os.environ["CALD3_CORPUS"])
        if self.selection.is_file():
            return corpus_root(json.loads(self.selection.read_text())["path"])
        # Adjacent copies: CALD3 beside a source checkout (src/cald_native), or
        # a CALD3 folder in, or as, the working directory.
        for candidate in (Path(__file__).resolve().parents[2] / "CALD3", Path.cwd(), Path.cwd() / "CALD3"):
            try:
                return corpus_root(candidate)
            except (OSError, ValueError):
                continue
        raise CorpusError("No CALD3 dictionary folder was found. Select the folder containing cald3.data and chrome.")

    def remember(self, corpus):
        self.prepare(corpus)
        temporary = self.selection.with_suffix(".tmp")
        temporary.write_text(json.dumps({"path": str(corpus)}) + "\n")
        temporary.replace(self.selection)


def original_files(root):
    root = corpus_root(root)
    for path in sorted(root.rglob("*")):
        relative = path.relative_to(root)
        if path.is_symlink():
            raise CorpusError(f"Original manifest refuses symbolic links: {relative}")
        if path.is_file():
            yield path, relative.as_posix()


def manifest(root):
    files = {}
    for path, relative in original_files(root):
        with path.open("rb") as stream:
            checksum = hashlib.file_digest(stream, "sha256").hexdigest()
        files[relative] = {"size": path.stat().st_size, "sha256": checksum}
    return {"format": 1, "files": files}


def compare_manifest(root, expected):
    actual = manifest(root)
    if expected.get("format") != 1:
        raise CorpusError("Unrecognized source manifest format")
    before, after = expected["files"], actual["files"]
    return {"added": sorted(after.keys() - before.keys()),
            "missing": sorted(before.keys() - after.keys()),
            "changed": sorted(k for k in before.keys() & after.keys() if before[k] != after[k])}
