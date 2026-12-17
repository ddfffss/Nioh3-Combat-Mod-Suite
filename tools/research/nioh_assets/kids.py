"""Indexed IDOK reader for motion, playback and texture bindings.

Uses the validated trace26/kids_payload record layout. The live master is larger
than the old small-bank reader can open. Decode selected records only.
"""
from __future__ import annotations

import struct


def u32(data: bytes, pos: int = 0) -> int:
    return struct.unpack_from("<I", data, pos)[0]


_TYPES = {0: "b", 1: "B", 2: "h", 3: "H", 4: "i", 5: "I", 8: "f",
          10: "4f", 12: "2f", 13: "3f"}


class Kids:
    def __init__(self, raw: bytes):
        self.raw = raw
        self.ids: dict[int, int] = {}
        if (len(raw) < 28 or raw[:8] != b"_DOK0000" or u32(raw, 8) != 28
                or u32(raw, 24) != len(raw)):
            raise ValueError("KIDS 表头或文件长度不符")
        at = 28
        for _ in range(u32(raw, 16)):
            if at + 24 > len(raw) or raw[at:at+8] != b"IDOK0000":
                raise ValueError(f"KIDS 对象头损坏，偏移 {at:#x}")
            size, oid, _, fields = struct.unpack_from("<4I", raw, at+8)
            if size < 24 + fields * 12 or at + size > len(raw) or oid in self.ids:
                raise ValueError(f"KIDS 对象 {oid:08X} 长度不符或编号重复")
            self.ids[oid] = at
            at += (size + 3) & ~3
        if at != len(raw):
            raise ValueError("KIDS 记录总数和长度不一致")

    def _at(self, oid: int) -> int:
        try:
            return self.ids[oid]
        except KeyError:
            raise ValueError(f"KIDS 缺少对象 {oid:08X}") from None

    def kind(self, oid: int) -> int:
        return u32(self.raw, self._at(oid) + 16)

    def record(self, oid: int) -> bytes:
        at = self._at(oid)
        return self.raw[at:at+u32(self.raw, at+8)]

    def prop(self, oid: int, prop_hash: int) -> dict:
        record = self.record(oid)
        end = 24 + 12 * u32(record, 20)
        start = end
        for kind, count, name in struct.iter_unpack("<III", record[24:end]):
            if kind not in _TYPES:
                raise ValueError(f"KIDS {oid:08X} 属性 {name:08X} 的类型 {kind} 未支持")
            field = struct.Struct("<" + _TYPES[kind])
            stop = start + count * field.size
            if stop > len(record):
                raise ValueError(f"KIDS {oid:08X} 属性 {name:08X} 越界")
            if name == prop_hash:
                values = [v[0] if len(v) == 1 else list(v)
                          for v in field.iter_unpack(record[start:stop])]
                return dict(type=kind, count=count, offset=start, stride=field.size,
                            nameHash=name, values=values)
            start = stop
        raise ValueError(f"KIDS {oid:08X} 缺少属性 {prop_hash:08X}")

    def values(self, oid: int, prop_hash: int) -> list:
        return self.prop(oid, prop_hash)["values"]

    def one(self, oid: int, prop_hash: int) -> int:
        values = self.values(oid, prop_hash)
        if len(values) != 1 or type(values[0]) is not int:
            raise ValueError(f"KIDS {oid:08X} 属性 {prop_hash:08X} 应为单一整数")
        return values[0]
