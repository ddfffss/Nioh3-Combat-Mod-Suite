"""Read the LFMB 02 TMG_PACK and compare its events with the effective KIDS objects."""
from __future__ import annotations

import math
import struct

from .files import hx
from .kids import Kids, u32

FX, SOUND, MOUNT = 0xA99DFA37, 0xD8004A77, 0x0FE035D1
EVENT_TYPES = {0: 0xCC6674FE, 1: 0x002F1A65, 10: 0x06D6D314, 20: 0x6B9E47D3}
TIMES, TYPES, EFFECT = 0xBD84E645, 0xE54EC981, 0x0B6E1578
NONE = 0xFFFFFFFF


def _buckets(keys):
    slots = [(-1, -1)] * (2 * len(keys) + 1)
    for index, value in enumerate(keys):
        u = 9 * value & 0x7FFFFFFF
        pos = (((u ^ (u >> 11)) * 0x8001 + (value >> 16)) & 0x7FFFFFFF) % len(slots)
        while slots[pos][1] != -1:
            pos = (pos + 1) % len(slots)
        slots[pos] = (value, index)
    return slots


def pack(data: bytes) -> dict[int, bytes]:
    """Validate the game lookup table, not just the sorted, visible records."""
    version, header, size, count, used, _, offsets, lengths, index, _ = struct.unpack_from("<10I", data, 8)
    if (data[:8] != b"TMG_PACK" or (version, header, size, used) != (0x01010000, 48, len(data), count)
            or not header <= offsets <= offsets+4*count <= lengths <= lengths+4*count <= index
            or index + 8 + 8 * (2*count+1) > size or u32(data, index) != 2*count+1):
        raise ValueError("02 TMG_PACK 头或索引长度异常")
    end = index + 8 + 8 * (2*count+1)
    slots = list(struct.iter_unpack("<ii", data[index+8:end]))
    keys = [k for n, k in sorted((i, m) for m, i in slots if i >= 0)]
    if len(keys) != count or keys != sorted(set(keys)) or slots != _buckets(keys):
        raise ValueError("02 TMG_PACK 动作查找表与游戏的哈希位置不一致")
    result = {}
    for i, key in enumerate(keys):
        start, length = u32(data, offsets+4*i), u32(data, lengths+4*i)
        if start < end or start + length > size:
            raise ValueError(f"02 动作 {key} 的记录越界或重叠")
        end = start + length
        result[key] = data[start:end]
    return result


def effect_table(data: bytes) -> dict[int, tuple[int, int, int]]:
    if len(data) != 8 + u32(data, 4) * 104:
        raise ValueError("03 特效表记录数与长度不一致")
    result = {}
    for p in range(8, len(data), 104):
        raw, scene, obj, flags = struct.unpack_from("<4I", data, p)
        if raw in result:
            raise ValueError(f"03 特效号重复 {raw}")
        result[raw] = scene, obj, flags
    return result


def _event(data, kind):
    item = dict(times=[], kinds=[])
    if kind == FX:
        values = struct.unpack_from("<10f", data, 4)
        if not all(map(math.isfinite, values)):
            raise ValueError("02 特效变换包含非有限值")
        item.update(raw=u32(data), bone=u32(data, 44), position=list(values[:3]),
                    rotation=list(values[3:7]), scale=list(values[7:]), carry=u32(data, 120),
                    serial=struct.unpack_from("<H", data, 124)[0])
    elif kind == SOUND:
        item["cue"] = u32(data, 28)
    return item


def decode(data: bytes) -> dict:
    version, n, start, fx, sound, mount, end, *tail = struct.unpack_from("<10I", data)
    if (version != 1 or start != 40 or fx != 40 + n * 12
            or not fx <= sound <= mount <= end <= len(data) or tail != [len(data)] * 3
            or end != len(data)):
        raise ValueError("仅支持 02 v1 的特效、声音和挂接记录")
    def group(begin, limit, width, kind):
        if (limit - begin) % width:
            raise ValueError("02 事件区块长度不整除")
        return [_event(data[p:p+width], kind) for p in range(begin, limit, width)]

    effects = group(fx, sound, 140, FX)
    sounds = group(sound, mount, 80, SOUND)
    mounts = group(mount, end, 60, MOUNT)
    groups = {0: effects, 1: effects, 10: sounds, 20: mounts}
    active = {}
    collisions = []
    previous = -1
    for frame, kind, i in struct.iter_unpack("<III", data[start:fx]):
        if frame < previous or kind not in groups or i >= len(groups[kind]):
            raise ValueError(f"02 时间戳顺序、事件类型或引用错误 f{frame} kind={kind} index={i}")
        previous = frame
        item = groups[kind][i]
        item["times"].append(frame)
        item["kinds"].append(kind)
        if kind in (0, 1):
            # One motion is dispatched in one channel. Do not reorder equal frames.
            key = item["raw"], item["serial"]
            if kind == 0:
                active[key] = frame, i
            else:
                hit = active.pop(key, None)
                if hit and hit[0] == frame and hit[1] != i:
                    collisions.append(dict(frame=frame, raw=key[0], serial=key[1], stop=i, new=hit[1]))
    return dict(effects=effects, sounds=sounds, mounts=mounts, collisions=collisions)


def compare(timing: dict, db: Kids, key: int, table: dict) -> list[dict]:
    """Associate each block in its original order, checking properties by name."""
    ids = db.values(key, 0xE1773A02)
    issues = []
    for group, kind in (("effects", FX), ("sounds", SOUND), ("mounts", MOUNT)):
        rows = timing[group]
        events = [oid for oid in ids if db.kind(oid) == kind]
        if len(events) != len(rows) or len(set(events)) != len(events):
            issues.append(dict(code="event_count", group=group, tracks=len(rows), events=len(events)))
            continue
        for i, (row, oid) in enumerate(zip(rows, events, strict=True)):
            row["oid"] = oid
            bad = []
            if not row["times"] or db.values(oid, TIMES) != row["times"]:
                bad.append("times")
            if db.values(oid, TYPES) != [EVENT_TYPES[k] for k in row["kinds"]]:
                bad.append("kinds")
            if kind == FX:
                if db.one(oid, 0x71DD9B9A) != oid:
                    bad.append("self")
                if row["raw"] not in table or db.one(oid, EFFECT) != table[row["raw"]][1]:
                    bad.append("effect")
                if db.one(oid, 0x3807D594) & NONE != row["bone"]:
                    bad.append("bone")
                for name, prop in (("position", 0xB68C798F), ("rotation", 0x9A6003BE),
                                   ("scale", 0xB278F6D6)):
                    if db.values(oid, prop) != row[name]:
                        bad.append(name)
                links = db.values(oid, 0x7867BF0E)
                row["links"] = links
                if row["carry"] == NONE:
                    if links or row["kinds"] == [1]:
                        bad.append("carry")
                elif (not links or len(set(links)) != len(links)
                      or row["carry"] not in table or any(
                          src == oid or db.kind(src) != FX or
                          db.one(src, EFFECT) != table[row["carry"]][1] for src in links)):
                    bad.append("carry")
            elif kind == SOUND and db.one(oid, 0x8DEC46F9) != row["cue"]:
                bad.append("cue")
            elif kind == MOUNT:
                row["target"] = db.one(oid, EFFECT)
            if bad:
                issues.append(dict(code="event_mismatch", group=group, index=i, oid=hx(oid), fields=bad))
    return issues
