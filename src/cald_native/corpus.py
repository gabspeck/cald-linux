"""Read-only readers for the supplied SKN tables and virtual file systems."""

from bisect import bisect_right
from collections import OrderedDict
from configparser import ConfigParser, Error as ConfigError
from dataclasses import dataclass
from functools import cached_property
import io
import mmap
from pathlib import Path, PurePosixPath
import struct
import threading
import zipfile
import zlib

from .paths import CorpusError, corpus_root


WIDTHS = {"UBYTE": 1, "USHORT": 2, "U24": 3, "ULONG": 4}
MAX_BLOCK = 16 * 1024 * 1024
MAX_RESOURCE = 64 * 1024 * 1024


def inside(root, path):
    resolved = Path(path).resolve()
    if not resolved.is_relative_to(root):
        raise CorpusError(f"Resource escapes corpus: {path}")
    return resolved


def config(path):
    parser = ConfigParser(interpolation=None, strict=True)
    parser.optionxform = str
    try:
        with Path(path).open(encoding="utf-8-sig") as stream:
            parser.read_file(stream)
        return parser
    except (OSError, ValueError, ConfigError) as error:
        raise CorpusError(f"Cannot read table configuration {path}: {error}") from error


class MappedFile:
    def __init__(self, path):
        self.path = path
        try:
            with path.open("rb") as stream:
                self.data = mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) if path.stat().st_size else b""
        except OSError as error:
            raise CorpusError(f"Cannot read {path}: {error}") from error

    def __len__(self):
        return len(self.data)

    def read(self, start, end):
        if not 0 <= start <= end <= len(self):
            raise CorpusError(f"Out-of-bounds read in {self.path}: {start}:{end}")
        return self.data[start:end]

    def close(self):
        if isinstance(self.data, mmap.mmap):
            self.data.close()


class CompressedColumn:
    """Catalog-indexed zlib blocks with a bounded, thread-safe byte cache."""

    def __init__(self, path, catalog, *, cache_bytes=16 * 1024 * 1024):
        self.file = MappedFile(path)
        raw = catalog.read_bytes()
        if len(raw) % 8:
            self.file.close()
            raise CorpusError(f"Invalid compressed catalog: {catalog}")
        self.blocks = []
        self.starts = []
        cpos = upos = 0
        for ulen, clen in struct.iter_unpack("<II", raw):
            if not (0 < ulen <= MAX_BLOCK and clen > 0):
                raise CorpusError(f"Invalid compressed block lengths in {catalog}")
            self.starts.append(upos)
            self.blocks.append((cpos, clen, ulen))
            cpos += clen
            upos += ulen
        if cpos != len(self.file):
            raise CorpusError(f"Truncated or overlong content archive: {path}")
        self.size = upos
        self.cache = OrderedDict()
        self.cache_size = 0
        self.cache_limit = cache_bytes
        self.lock = threading.RLock()

    def __len__(self):
        return self.size

    def block(self, index):
        with self.lock:
            if index in self.cache:
                self.cache.move_to_end(index)
                return self.cache[index]
            pos, clen, ulen = self.blocks[index]
            try:
                inflater = zlib.decompressobj()
                value = inflater.decompress(self.file.read(pos, pos + clen), ulen + 1)
            except zlib.error as error:
                raise CorpusError(f"Invalid zlib block {index} in {self.file.path}: {error}") from error
            if len(value) != ulen or not inflater.eof or inflater.unused_data or inflater.unconsumed_tail:
                raise CorpusError(f"Decompressed length mismatch in {self.file.path}, block {index}")
            if len(value) <= self.cache_limit:
                while self.cache and self.cache_size + len(value) > self.cache_limit:
                    _, evicted = self.cache.popitem(last=False)
                    self.cache_size -= len(evicted)
                self.cache[index] = value
                self.cache_size += len(value)
            return value

    def read(self, start, end):
        if not 0 <= start <= end <= self.size or end - start > MAX_RESOURCE:
            raise CorpusError(f"Invalid content range in {self.file.path}: {start}:{end}")
        if start == end:
            return b""
        first = bisect_right(self.starts, start) - 1
        chunks = []
        for i in range(first, len(self.blocks)):
            offset = self.starts[i]
            if offset >= end:
                break
            block = self.block(i)
            chunks.append(block[max(0, start - offset):min(len(block), end - offset)])
        return b"".join(chunks)

    def close(self):
        self.file.close()
        self.cache.clear()
        self.cache_size = 0


@dataclass(frozen=True)
class Field:
    name: str
    kind: str
    offset: int
    width: int


class Table:
    def __init__(self, root, folder):
        self.root = Path(root).resolve()
        self.folder = inside(self.root, folder)
        self.spec = config(inside(self.root, self.folder / "config.cft"))
        dat = self.spec["DAT"]
        self.fields = {}
        self.width = 0
        for key, kind in dat.items():
            if not key.startswith("$") or "," in key:
                continue
            storage = dat.get(key + ",OFFSET", kind)
            if kind not in (*WIDTHS, "DATA", "LINK") or storage not in WIDTHS:
                raise CorpusError(f"Unsupported field {key}={kind}/{storage} in {self.folder}")
            name = key[1:]
            self.fields[name] = Field(name, kind, self.width, WIDTHS[storage])
            self.width += WIDTHS[storage]
        if not self.width:
            raise CorpusError(f"Empty table layout in {self.folder}")
        self.file = MappedFile(inside(self.root, self.folder / dat["PATH"]))
        if len(self.file) % self.width:
            self.file.close()
            raise CorpusError(f"Partial record in {self.folder}")
        self.count = len(self.file) // self.width
        self.columns = {}
        self.links = {}

    def __len__(self):
        return self.count

    def integer(self, row, field):
        if not 0 <= row < self.count:
            raise CorpusError(f"Invalid row {row} in {self.folder}")
        f = self.fields[field]
        start = row * self.width + f.offset
        return int.from_bytes(self.file.read(start, start + f.width), "little")

    def column(self, field):
        if field not in self.columns:
            section = self.spec["$" + field]
            path = inside(self.root, self.folder / section["PATH"])
            if section.get("COMPRESSION") == "ZIP":
                self.columns[field] = CompressedColumn(path, inside(self.root, self.folder / section["CATALOG"]))
            elif "COMPRESSION" in section:
                raise CorpusError(f"Unsupported compression for {path}")
            else:
                self.columns[field] = MappedFile(path)
        return self.columns[field]

    def text(self, row, field):
        column = self.column(field)
        if not isinstance(column, MappedFile):
            raise CorpusError(f"Text field requires an uncompressed string column: {field}")
        start = self.integer(row, field)
        if not 0 <= start < len(column):
            raise CorpusError(f"String offset out of range in {self.folder}/{field}")
        end = column.data.find(b"\0", start)
        if end < 0 or end - start > MAX_RESOURCE:
            raise CorpusError(f"Unterminated string in {self.folder}/{field}")
        try:
            return column.read(start, end).decode("utf-8")
        except UnicodeDecodeError as error:
            raise CorpusError(f"Invalid UTF-8 in {self.folder}/{field}, row {row}") from error

    def linked(self, row, field):
        if field not in self.links:
            target = self.spec["$" + field]["RSURL"]
            if not target.startswith("native:"):
                raise CorpusError(f"Unsupported link target {target}")
            self.links[field] = Table(self.root, self.folder / (target[7:] + ".skn"))
        target = self.links[field]
        start = self.integer(row, field)
        end = self.integer(row + 1, field) if row + 1 < len(self) else len(target)
        if not 0 <= start <= end <= len(target):
            raise CorpusError(f"Invalid link range in {self.folder}/{field}, row {row}")
        return [target.record(i) for i in range(start, end)]

    def record(self, row):
        return {name: self.text(row, name) if f.kind == "DATA" else self.linked(row, name) if f.kind == "LINK" else self.integer(row, name)
                for name, f in self.fields.items()}

    def close(self):
        self.file.close()
        for item in (*self.columns.values(), *self.links.values()):
            item.close()


class VirtualFiles:
    def __init__(self, root, folder):
        self.root = Path(root).resolve()
        self.folder = inside(self.root, folder)
        self.spec = config(inside(self.root, self.folder / "config.cff"))
        def table(section):
            url = self.spec[section]["RSURL"]
            if not url.startswith("native:"):
                raise CorpusError(f"Unsupported file-system table: {url}")
            return Table(self.root, self.folder / (url[7:] + ".skn"))
        self.files = table("FILETABLE")
        self.dirs = table("DIRTABLE")
        self.content_field = self.spec["FILETABLE"]["CONTENTFIELD"]

    @cached_property
    def directory_paths(self):
        section = self.spec["DIRTABLE"]
        paths = {}
        def resolve(row, visited):
            if row in paths:
                return paths[row]
            if row in visited or len(visited) > 100:
                raise CorpusError(f"Directory cycle in {self.folder}, row {row}")
            name = self.dirs.text(row, section["NAMEFIELD"])
            if "/" in name or name in (".", ".."):
                raise CorpusError(f"Unsafe directory name in {self.folder}: {name}")
            parent = self.dirs.integer(row, section["PARENTFIELD"])
            prefix = "" if row == 0 else resolve(parent, visited | {row})
            paths[row] = "/".join(part for part in (prefix, name) if part)
            return paths[row]
        for row in range(len(self.dirs)):
            resolve(row, set())
        return paths

    @cached_property
    def paths(self):
        section = self.spec["FILETABLE"]
        result = {}
        for row in range(len(self.files)):
            name = self.files.text(row, section["NAMEFIELD"])
            parent = self.files.integer(row, section["PARENTFIELD"])
            path = "/".join(part for part in (self.directory_paths[parent], name) if part)
            clean_path(path)
            if path in result:
                raise CorpusError(f"Duplicate virtual file {path} in {self.folder}")
            result[path] = row
        return result

    def content(self, row):
        column = self.files.column(self.content_field)
        start = self.files.integer(row, self.content_field)
        end = self.files.integer(row + 1, self.content_field) if row + 1 < len(self.files) else len(column)
        value = column.read(start, end)
        if not value.endswith(b"\0"):
            raise CorpusError(f"Missing file separator in {self.folder}, row {row}")
        return value[:-1]

    def read(self, path):
        path = clean_path(path)
        try:
            return self.content(self.paths[path])
        except KeyError as error:
            raise CorpusError(f"Missing resource {path} in {self.folder}") from error

    def close(self):
        self.files.close()
        self.dirs.close()


def clean_path(path):
    if not isinstance(path, str) or not path or "\\" in path or "\0" in path:
        raise CorpusError(f"Invalid virtual resource path: {path!r}")
    parsed = PurePosixPath(path)
    if parsed.is_absolute() or any(part in ("..", ".") for part in path.split("/")):
        raise CorpusError(f"Unsafe virtual resource path: {path}")
    return parsed.as_posix()


class Corpus:
    def __init__(self, root):
        self.root = corpus_root(root)
        self.collections = {}
        self.reconstructions = {}

    def collection(self, name):
        name = clean_path(name)
        if name not in self.collections:
            folder = self.root / "cald3.data"
            for part in name.split("/"):
                folder /= part + ".skn"
            self.collections[name] = VirtualFiles(self.root, folder)
        return self.collections[name]

    def read(self, collection, path):
        path = clean_path(path)
        if collection == "st" and path not in self.collection("st").paths:
            from .thesaurus import recoverable_code, reconstruct_category
            code = recoverable_code(path)
            if code:
                if code not in self.reconstructions:
                    self.reconstructions[code] = reconstruct_category(self, code)
                return self.reconstructions[code].xml()
        return self.collection(collection).read(path)

    def has_resource(self, collection, path):
        path = clean_path(path)
        if path in self.collection(collection).paths:
            return True
        if collection == "st":
            from .thesaurus import recoverable_code
            if recoverable_code(path):
                self.read(collection, path)
                return True
        return False

    def chrome_member(self, package, member):
        """Read a file of an original chrome package (chrome://<package>/<member>)."""
        jars = {"cald3": "chrome/cald3.jar", "plugs": "chrome/plugs.jar"}
        if package not in jars:
            raise CorpusError(f"Unknown chrome package: {package}")
        name = package + "/" + clean_path(member)
        if not name.lower().endswith((".css", ".js", ".gif", ".png", ".jpg", ".xul", ".xml", ".html", ".htm")):
            raise CorpusError(f"Unsupported chrome resource: {member}")
        archive_path = inside(self.root, self.root / jars[package])
        try:
            with zipfile.ZipFile(archive_path) as archive:
                info = archive.getinfo(name)
                if info.file_size > MAX_RESOURCE:
                    raise CorpusError(f"chrome resource is too large: {member}")
                return archive.read(info)
        except (KeyError, OSError, zipfile.BadZipFile) as error:
            raise CorpusError(f"Cannot read chrome://{package}/{member}: {error}") from error

    def custom_member(self, member):
        """Read a file of the original chrome://custom package (cald3.data/custom.jar)."""
        name = "custom/content/" + clean_path(member)
        archive_path = inside(self.root, self.root / "cald3.data/custom.jar")
        try:
            with zipfile.ZipFile(archive_path) as archive:
                info = archive.getinfo(name)
                if info.file_size > MAX_RESOURCE:
                    raise CorpusError(f"custom.jar member is too large: {member}")
                return archive.read(info)
        except (KeyError, OSError, zipfile.BadZipFile) as error:
            raise CorpusError(f"Cannot read {member} from cald3.data/custom.jar: {error}") from error

    def zip_member(self, collection, path, member):
        clean_path(member)
        with zipfile.ZipFile(io.BytesIO(self.read(collection, path))) as archive:
            info = archive.getinfo(member)
            if info.file_size > MAX_RESOURCE:
                raise CorpusError(f"ZIP member is too large: {member}")
            return archive.read(info)

    def close(self):
        for collection in self.collections.values():
            collection.close()
        self.reconstructions.clear()
