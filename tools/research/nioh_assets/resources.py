"""Fetch only requested, uncompressed resources via the existing DragonBlade reader."""
from __future__ import annotations

import os
from pathlib import Path
import struct
import zlib

from .files import emit, hx, load_tool, number, sha, write_new
from .kids import u32


class Package:
    """The candidate RDB is authoritative, even with separate unmodified streams."""

    def __init__(self, path, *, codec=None, base=None, streams=()):
        location = codec or os.environ.get("NIOH3_ANIMATION_DIR")
        if not location:
            raise ValueError("请用 --codec 或 NIOH3_ANIMATION_DIR 指定可信的 animation 目录")
        self.reader = load_tool(Path(location) / "bounded_archives.py")
        self.root = Path(path).resolve()
        self.base = Path(base).resolve() if base else None
        self.streams = set(streams)
        rdx = (self.root / "root.rdx").read_bytes()
        self.archives = {i: h for i, _, h in struct.iter_unpack("<hhI", rdx)}
        if not self.streams.issubset(self.archives):
            raise ValueError("借读的原版分卷编号在候选 root.rdx 里不存在")
        if self.streams and (not self.base or rdx != (self.base / "root.rdx").read_bytes()):
            raise ValueError("借读原版分卷需要相同的 root.rdx")
        self.entries = {}
        for record in self.reader.rdb_entries(self.root / "root.rdb"):
            if record.resource_id in self.entries:
                raise ValueError(f"RDB 资源号重复 {hx(record.resource_id)}")
            self.entries[record.resource_id] = record
        self.sources = {}

    def read(self, rid, kind=None):
        record = self.entries.get(rid)
        if record is None:
            raise ValueError(f"候选 root.rdb 缺少资源 {hx(rid)}")
        if kind is not None and record.type_id != kind:
            raise ValueError(f"{hx(rid)} 资源类型应为 {hx(kind)}，实际 {hx(record.type_id)}")
        location = record.location
        source = self.root
        stream = None
        if len(location) in (13, 17) and location[:2] == b"\x01\x04":
            stream, = struct.unpack_from("<H", location, len(location) - 3)
            if stream in self.streams:
                filename = f"0x{self.archives[stream]:08x}.fdata"
                if not (self.root / filename).exists():
                    source = self.base
        raw, meta = self.reader.read_host_asset(source, record, limit=128 * 1024 * 1024)
        self.sources[hx(rid)] = dict(meta, type=hx(record.type_id), stream=stream,
                                     external=source != self.root, sha256=sha(raw))
        return raw


def texture_slots(data: bytes) -> list[int]:
    """Decode a sequential (slot, KIDS texture object) table, including equal-size zlib."""
    if len(data) < 8 or len(data) % 8:
        raise ValueError("材质贴图槽表长度错误")
    size = u32(data)
    if size:
        # Same-size zlib is returned verbatim by the archive reader.
        if size > len(data)-4 or any(data[4+size:]):
            raise ValueError("材质贴图槽表压缩块长度错误")
        decoder = zlib.decompressobj()
        block = decoder.decompress(data[4:4+size], len(data)+1)
        if (len(block) != len(data) or not decoder.eof or decoder.unused_data
                or decoder.unconsumed_tail):
            raise ValueError("材质贴图槽表解压错误")
        data = block
    objects = []
    for slot, oid in struct.iter_unpack("<II", data):
        if slot != len(objects):
            raise ValueError("材质贴图槽号不连续")
        objects.append(oid)
    return objects


def _extract(args):
    package = Package(args.package, codec=args.codec)
    raw = package.read(args.id)
    result = package.sources[hx(args.id)]
    if args.out:
        write_new(args.out, raw)
    return emit(dict(result, ok=True, output=str(args.out) if args.out else None))


def register(commands):
    parser = commands.add_parser("extract", help="按资源号只读单件，默认只报来源和哈希")
    parser.add_argument("package", type=Path, help="含 root.rdb、root.rdx 和该分卷的 package")
    parser.add_argument("--id", type=number, required=True, help="资源号，例如 0x5D1A12A7")
    parser.add_argument("--out", type=Path, help="可选，解压到一个新的离线文件")
    parser.add_argument("--codec", type=Path, help="可信 animation 目录，默认读 NIOH3_ANIMATION_DIR")
    parser.set_defaults(func=_extract)
