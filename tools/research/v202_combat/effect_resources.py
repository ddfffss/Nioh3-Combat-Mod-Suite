"""Read local Ki Pulse VFX identifiers. Only --write stores a metadata report.

The in-memory proposals are diagnostics. They never write G1E, G1T,
FDATA, archives or mod overrides. Verify with the project Python, -B and
--check. G1E offsets in the report refer to the uncompressed resource.
"""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
DATA = ROOT / "dist/diagnostics/effects-map"
GAME = Path(r"<NIOH3_GAME_DIR>")
PKG = GAME / "package"
TOOLS = Path(r"<MODDING_TOOLS_DIR>")
REPORT = DATA / "catalog.json"
sys.path[:0] = [str(ROOT / "仁王3武技槽位魔改/verify"), str(ROOT / "仁王3武技槽位魔改/re_archive/scripts"),
                str(TOOLS / "animation"),
                str(TOOLS / "tools/mapping-database")]
from independent_parsers import LfmbArchive, WeaponAction01
from lfmb_tool import parse_lfmo
import bounded_archives as ba
import g1t_tool_v2 as gt
from PIL import Image, ImageStat

# raw ID -> resource ID, raw byte count, number of identified tint records,
# SHA-256 of the entire uncompressed G1E. Reject different game builds.
PINS = {
    10490: (0xD2DB5430, 29620, 10, "f858c5f2cb57341ad29daa7d3900070f9b9614f505ef55e196a7b6903865f55e"),
    10500: (0x7F66A235, 27096, 8, "618d5d0a9b6fe6e29035f6c597c1c5b28cb4d8bee1ed22bb9640e5ef1483145a"),
    10510: (0x025090AF, 60056, 20, "d8d4e6262bfaa5731d75d862df37ccd878d7c2d873435424aef815020cc2a12e"),
    10520: (0x8ED3D558, 5104, 1, "ead53333422a5184fd0355befaeb4d9bfc9e41bf9c5086b6b2a5458782ec7a46"),
    10530: (0x887D9AB9, 29552, 10, "d520dd5860921dae8dd7a80d20688270b0e87bedbedc57007d27a68b15d12e16"),
    10535: (0x2CD24F3D, 3120, 1, "0fa8f60a6cf8f9ac7583c16215465b03d0782c05e9433fcafdc19cbccc3a6f5d"),
    10540: (0x5BAD2B75, 57164, 19, "ff91bbc28ee1e212b69abd84c4c751101adfe4a92faa17a1546a75bb0c8ecd2b"),
    10542: (0x80EE85BB, 60008, 20, "ea5692e26b7119c1d2cefd2408142560940bb60f9c20dfd4af3718aaeb66d98c"),
    65300: (0x38BB8F8D, 4336, 1, "b509f6e8c1585e898610e7beb3ebbdbf95c1e7de380134597bfe01a02f3f3bc9"),
}

# Independent Nioh 2 observations from the local EFFRESPK survey. The first
# two IDs share rare RGB and matching texture pairs. 10530 has two type-7
# components using the near-identical texture of the last pair of N2 3510.
# The remaining 10530 pairs follow emitter order. The last three changed
# texture in N3 and are not pixel matches.
# tuple: (offset, old color, candidate color, texture, N2 key, N2 texture ID)
REFERENCE = {
    10500: [(0x5AC8, 0x20B4E6FA, 0x0CB4E6FA, 0xC187B793, 3506, 0x7B),
            (0x60B8, 0x20AAC8FF, 0x0CAAC8FF, 0x3BD934AE, 3506, 0x1D8)],
    10510: [(0x6540, 0x20B4E6FA, 0x30B4E6FA, 0xC187B793, 3507, 0x7B),
            (0x6B30, 0x20AAC8FF, 0x18AAC8FF, 0x3BD934AE, 3507, 0x1D8)],
    10530: [(0x3800, 0x80FFFFFF, 0xFFFFFFFF, 0xF3DF9C7B, 3510, 0x1BA),
            (0x3DF0, 0x804080FF, 0xFF4080FF, 0xF3DF9C7B, 3510, 0x1BA),
            (0x4990, 0xFF86A8EE, 0xFF4080FF, 0x7E65763A, 3510, 0x1A),
            (0x6040, 0xC886ADEE, 0xFF4080FF, 0xA6B6095D, 3510, 0x1A),
            (0x6640, 0xC88FB4EF, 0xFF4080FF, 0xA6B6095D, 3510, 0x1A),
            (0x6C40, 0xC886ADEE, 0xFF4080FF, 0xA6B6095D, 3510, 0x1A)],
}

# Independent, optional art-direction study. Preserve A and leave the
# already white/grey/dark anchors alone. No claim of identical N2 geometry.
NEUTRAL = {
    10500: {0x0F80: 0xFFC8E0FF},
    10510: {0x3A40: 0xC8DCECFF, 0x4010: 0xC8EEF5FF, 0x96E0: 0x80C4DDFF,
            0xB5D0: 0x40D2F0FF, 0xBA50: 0x40C4DDFF, 0xBE80: 0x40D2F0FF,
            0xC330: 0xC8C4DDFF, 0xD3C4: 0xFFC8E0FF, 0xE628: 0xFFDCECFF},
    10530: {0x4990: 0xFFFFFFFF, 0x6040: 0xC8C8E0FF, 0x6640: 0xC8C8E0FF,
            0x6C40: 0xC8C8E0FF},
}


def require(ok, text):
    if not ok:
        raise ValueError(text)


def u32(b, pos):
    return struct.unpack_from("<I", b, pos)[0]


def hx(x):
    return f"0x{x:08X}"


def sha(b):
    return hashlib.sha256(b).hexdigest()


def asset(index, rid):
    return ba.read_host_asset(PKG, index[rid], limit=128 * 1024 * 1024)[0]


def material_table(index, rid):
    raw = asset(index, rid)
    if u32(raw, 0) != 0:
        # Some zlib streams are exactly as large as their output, so the
        # general reader returns the packed span. Validate that one block.
        n = u32(raw, 0)
        require(n + 4 <= len(raw) and not any(raw[n+4:]), "side table block")
        z = zlib.decompressobj()
        decoded = z.decompress(raw[4:n+4], len(raw) + 1)
        require(z.eof and len(decoded) == len(raw) and not z.unconsumed_tail, "side table zlib")
        raw = decoded
    result = dict(struct.iter_unpack("<II", raw))
    require(list(result) == list(range(len(raw)//8)), "side table keys")
    return result


def kids_objects(db):
    result = {}
    count = 0
    for hit in re.finditer(rb"IDOK0000", db):
        p = hit.start()
        size, key, kind, n = struct.unpack_from("<4I", db, p + 8)
        count += 1
        if kind not in (0xEC5647E9, 0x3059B9C3, 0xFF7DBFD4):
            continue
        v = p + 24 + 12 * n
        require(v < p + size <= len(db), "KIDS bounds")
        if kind == 0xEC5647E9:
            require(u32(db, p + 32) == 0x96D20025 and u32(db, p + 68) == 0xF92C5190
                    and u32(db, v - 4) == 0x98BB014B, "KIDS effect properties")
        else:
            require(u32(db, p + 32) == (0x7A1E1EF8 if kind == 0x3059B9C3 else 0x6C7321D2),
                    "KIDS texture properties")
        require((kind, key) not in result, "duplicate KIDS key")
        result[kind, key] = (p, v)
    require(count == u32(db, 16), "KIDS count")
    return result


def structure(raw):
    """Four tier arrays in each group use self-relative component offsets."""
    result = []
    for bank in struct.unpack_from(f"<{u32(raw, 16)}I", raw, 20):
        result.extend(bank_groups(raw, bank))
    return result


def bank_groups(raw, bank):
    p = bank + 0x54
    for _ in range(u32(raw, bank + 0x50)):
        start = p + 0x54
        p = start + u32(raw, start)
        require(start < p <= len(raw), "bad G1E group")
        cursor = start + 0x50
        group = []
        for count in struct.unpack_from("<4I", raw, start + 8):
            tier = []
            for _ in range(count):
                off = cursor + u32(raw, cursor)
                size, kind = struct.unpack_from("<2I", raw, off)
                require(start <= off < off + size <= p, "bad G1E component")
                tier.append((off, size, kind))
                cursor += 4
            group.append(tier)
        yield group


def signature(groups):
    return sorted(tuple(tuple(k for _, _, k in tier) for tier in group) for group in groups)


def colors(raw):
    for pos in range(0x30, len(raw) - 12, 4):
        q = pos - 0x30
        if u32(raw, q + 4) not in (0x70000, 0x70006):
            continue
        if not (0x40 <= u32(raw, q) <= len(raw) - q and u32(raw, q + 44) >> 28 == 4):
            continue
        if u32(raw, q + 36) not in (0x50, 0x90):
            continue
        yield pos


def texture_stats(index, tex):
    raw = asset(index, tex)
    require(raw[:8] == b"GT1G6600" and u32(raw, 16) == 1, "GT1G format")
    table = u32(raw, 12)
    entry = gt.parse_texture_entry(raw, 0, table + u32(raw, table), len(raw), "6600", u32(raw, 20))
    dds = gt.build_dds(entry)
    if u32(dds, 128) == 87:
        im = Image.frombytes("RGBA", (entry.width, entry.height), dds[148:], "raw", "BGRA")
    else:
        im = Image.open(io.BytesIO(dds)).convert("RGBA")
    visible = [max(r, g, b) for r, g, b, a in im.get_flattened_data() if a >= 128]
    return {"size": list(im.size), "mean_rgba": [round(x, 2) for x in ImageStat.Stat(im).mean],
            "pixels_a_ge_128": len(visible), "of_these_max_rgb_le_50": sum(x <= 50 for x in visible),
            "range_rgba": [list(x) for x in im.getextrema()]}


def inspect_effect(i, entry, raw, meta, table, at, db, objs, index, textures):
    rid, length, ncolors, digest = PINS[i]
    require(entry.resource_id == rid and len(raw) == length and sha(raw) == digest, f"pin {i}")
    require(raw[:8] == b"XF1G5200" and u32(raw, 8) == length, "G1E header")
    obj = u32(table, at + 8)
    base, v = objs[0xEC5647E9, obj]
    side_key = u32(db, v + 12)
    side_rid = u32(db, objs[0x3059B9C3, side_key][1])
    require(index[side_rid].type_id == 0x8E39AA37, "side table type")
    side = material_table(index, side_rid)
    groups = structure(raw)
    slots = {}
    for p in colors(raw):
        owners = [(gi, ci, kind) for gi, group in enumerate(groups)
                  for ci, (off, size, kind) in enumerate(group[2]) if off <= p < off + size]
        require(len(owners) == 1, "slot owner")
        gi, ci, kind = owners[0]
        descriptor = u32(raw, p - 4)
        texture_obj = side[descriptor & 0xFFFF]
        tex = u32(db, objs[0xFF7DBFD4, texture_obj][1])
        require(index[tex].type_id == 0xAD57EBBA, "texture type")
        if hx(tex) not in textures:
            textures[hx(tex)] = texture_stats(index, tex)
        slots[hex(p)] = {"argb": hx(u32(raw, p)), "group": gi, "tier3_component": ci,
                         "tier3_kind": hex(kind), "tag": hx(u32(raw, p - 44)),
                         "flags": hx(u32(raw, p - 16)), "descriptor": hx(descriptor),
                         "texture_object": hx(texture_obj), "g1t": hx(tex)}
    require(len(slots) == ncolors, f"tint count {i}")
    offset = meta["entry_offset"]
    src = Path(meta["source"])
    with src.open("rb") as f:
        f.seek(offset)
        header = f.read(48)
        size, compressed, expanded = struct.unpack_from("<3Q", header, 8)
        require(expanded == length and compressed == meta["compressed_size"], "FDATA header")
        packed = header + f.read(size - 48)
    result = {
        "raw": i, "archive03_690_offset": hex(at), "name_hash": hx(u32(table, at + 4)),
        "kids_id": hx(obj), "kids_db_offset": hex(base), "g1e": hx(rid),
        "g1em": hx(u32(db, v + 4)), "g1es": hx(u32(db, base + u32(db, base + 8) - 4)),
        "side_table": hx(side_rid), "rdb_offset": hex(entry.rdb_offset),
        "fdata": src.name, "entry_offset": hex(offset), "entry_size": size,
        "entry_sha256": sha(packed), "payload_offset": hex(offset + size - compressed),
        "compressed_size": compressed, "size": length, "sha256": digest,
        "components": [[[hex(kind) for _, _, kind in tier] for tier in group] for group in groups],
        "tints": slots,
    }
    if i == 10530:
        emit, middle, leaf, _ = groups[0]
        links = []
        for j, (source, _, _) in enumerate(emit):
            cursor = source + 0x1A0
            second = cursor + u32(raw, cursor)
            third = second + 0x20 + u32(raw, second + 0x20)
            require(second == middle[j][0] and third == leaf[j][0], "10530 emitter order")
            tints = [p for p, slot in slots.items() if slot["tier3_component"] == j]
            require(len(tints) == 1, "10530 emitter color")
            links.append({"emitter": hex(source), "tier2": hex(second),
                          "tier3": hex(third), "tint": tints[0]})
        result["emitter_links"] = links
    if i in (10500, 10510):
        target, src, dest = (0x22B0, 0x18, 4) if i == 10500 else (0xE624, 0x38, 8)
        require(u32(raw, target) == 0x40100000 + src, "texture source")
        require(slots[hex(target + 4)]["tier3_kind"] == "0x0", "type0")
        old, new = [[u32(db, objs[0xFF7DBFD4, side[k + j]][1]) for j in range(4)]
                    for k in (src, dest)]
        require(old[1:] == new[1:] and old[0] == 0x010D4D10 and new[0] == 0x711A15B3,
                "material auxiliary textures changed")
        sample = bytearray(raw)
        sample[target] = dest
        require(structure(sample) == groups, "material proposal changed structure")
        result["type0_material_trial"] = {
            "proposal_only": True, "byte_offset": hex(target), "from": hex(src), "to": hex(dest),
            "old_g1t": list(map(hx, old)), "new_g1t": list(map(hx, new)), "sha256": sha(sample)}
    return result


def npc_owners():
    arc = GAME / "archive"
    tmgs, actions = [{nm.lstrip("/"): i for i, nm in parse_lfmo(arc / f"lfm_order_{n:02}.bin").items()}
                     for n in (2, 1)]
    raw = LfmbArchive(arc / "archive_08.bin").decompress_entry(0)
    paths = {}
    for p in range(8, 8 + u32(raw, 4) * 8, 8):
        uid, rel = struct.unpack_from("<Ii", raw, p)
        paths[uid] = raw[p + rel:raw.index(b"\0", p + rel)].decode("ascii").lstrip("/")
    chars = LfmbArchive(GAME / "archive_backup_v2.02_vanilla/archive_03.bin").decompress_entry(970)
    loc = json.loads((ROOT / "仁王3武技槽位魔改/re_catalog/localization_zh_en.json").read_text("utf-8-sig"))
    owners = {i: [] for i in [252, 378, 764, 1131]}
    for n in range(u32(chars, 4)):
        base = 8 + n * 0x398
        tmg = tmgs.get(paths.get(u32(chars, base + 0x218)))
        if tmg in owners:
            action = actions.get(paths.get(u32(chars, base + 0x21C)))
            name = loc.get(str(u32(chars, base + 0xA0)), {}).get("zh", "")
            owners[tmg].append({"row_970": n, "name": name, "a01": action})
    return owners


def fists_timing(archive):
    """Trace the timed parts of Beyond Infinity separately from Ki Pulse."""
    data = LfmbArchive(GAME / "archive_backup_v2.02_vanilla/archive_01.bin")
    actions = WeaponAction01(data.decompress_entry(505))
    require(not actions.errors and actions.sz_sec5 == 208, "fists event format")
    timing = archive.decompress_entry(971)
    index = u32(timing, 40)
    starts = u32(timing, 32)
    keys = dict(struct.iter_unpack("<II", timing[index + 16:index + 16 + u32(timing, index) * 8]))
    rows = []
    for action in actions.actions:
        if not 5240 <= action.motion_id <= 5245:
            continue
        require(action.owner_skill_id == 0xC1A3, "fists owner")
        cues = []
        for event, start, duration in struct.iter_unpack("<Hhh", action.raw[64:160]):
            if event >= actions.n_sec5 or start <= 0:
                continue
            k = u32(actions.sections[5], event * actions.sz_sec5 + 0x50)
            if k == 0xFFFFFFFF:
                continue
            pos = u32(timing, starts + 4 * keys[k])
            count, events, fx = struct.unpack_from("<3I", timing, pos + 4)
            require(count == 1 and struct.unpack_from("<3I", timing, pos+events) == (0, 0, 0),
                    "fists cue timing")
            raw, bone = u32(timing, pos+fx), u32(timing, pos+fx+44)
            require(raw == 100102 and {99214: 19, 99216: 7, 99217: 8}.get(k) == bone,
                    "fists cue binding")
            cues.append(dict(frame=start, duration=duration, char_effect_id=k, raw=raw, bone=bone))
        rows.append(dict(state=action.idx, motion=action.motion_id, cues=cues))
    require(len(rows) == 12 and sum(len(r["cues"]) for r in rows) == 8, "fists sequence")
    return rows


def scan_tmg():
    """Only effect records are counted. Equal-numbered TMG keys are separate."""
    archive = LfmbArchive(GAME / "archive/archive_02.bin")
    require(not archive.errors, "archive_02 LFMB")
    packs = 0
    refs = {i: [] for i in PINS}
    for e in archive.entries:
        if e.uncomp_size < 0x40:
            continue
        b = archive.decompress_entry(e.index)
        if b[:8] != b"TMG_PACK":
            continue
        packs += 1
        start = u32(b, 32)
        first = u32(b, start)
        if not first:
            continue
        keys = {u32(b, p + 4): u32(b, p) for p in range(u32(b, 40), first, 8) if u32(b, p) != 0xFFFFFFFF}
        for effect in refs:
            for hit in re.finditer(re.escape(struct.pack("<I", effect)), b[first:]):
                pos = first + hit.start()
                slot = max(k for k in keys if u32(b, start + 4 * k) <= pos)
                n = u32(b, start + 4 * slot)
                lo, hi = struct.unpack_from("<II", b, n + 12)
                require(n + lo <= pos < n + hi and (pos - n - lo) % 140 == 0,
                        "unexpected raw-ID occurrence")
                track = n + u32(b, n + 8)
                frames = {idx: frame for frame, tag, idx in struct.iter_unpack("<III", b[track:n+lo])
                          if tag == 0}
                ordinal = (pos - n - lo) // 140
                if effect == 10500:
                    require(ordinal > 0 and u32(b, pos - 140) == 10490 and u32(b, pos - 96) == 20
                            and frames[ordinal] == frames[ordinal - 1], "unpaired NPC effect")
                refs[effect].append({"entry": e.index, "slot": slot, "key": keys[slot],
                                     "offset": hex(pos), "bone": u32(b, pos + 44),
                                     "frame": frames[ordinal]})
    require(packs == 361 and {k: len(v) for k, v in refs.items()} ==
            {10490: 32, 10500: 30, 10510: 0, 10520: 4, 10530: 2, 10535: 0,
             10540: 1, 10542: 1, 65300: 8}, "TMG coverage")
    return {"packs": packs, "raw_effect_rows": refs, "npc_owners_10500": npc_owners(),
            "fists_timing": fists_timing(archive),
            "paired_10500": "Every listed 10500 has 10490 at bone 20 on the same frame."}


def proposed_digest(i, raw, info, neutral):
    """No patched data is returned or written. Check only listed tint words move."""
    temp = bytearray(raw)
    changes = {}
    for pos, old, target, tex, key, idx in REFERENCE[i]:
        require(u32(raw, pos) == old and info["tints"][hex(pos)]["g1t"] == hx(tex),
                "reference mismatch")
        if not neutral:
            changes[pos] = {"from": hx(old), "to": hx(target), "n2_key": key, "n2_texture": hex(idx)}
    if neutral:
        for pos, target in NEUTRAL[i].items():
            old = u32(raw, pos)
            require(old >> 24 == target >> 24 and old != target, "neutral alpha")
            changes[pos] = {"from": hx(old), "to": hx(target)}
    for pos, change in changes.items():
        require(hex(pos) in info["tints"], "not a tint")
        struct.pack_into("<I", temp, pos, int(change["to"], 16))
    diff = [p for p in range(0, len(raw), 4) if raw[p:p+4] != temp[p:p+4]]
    require(diff == sorted(changes) and structure(raw) == structure(temp), "unexpected proposal changes")
    return {"proposal_only": True, "changes": {hex(k): v for k, v in changes.items()}, "sha256": sha(temp)}


def matching_materials(raw, groups, i, index, table, at, db, objs):
    """Count only type-0 components sharing this material record format."""
    for group in groups:
        for off, size, kind in group[2]:
            if kind or size < 0x294:
                continue
            p = off + 0x290
            if (u32(raw, p - 44), u32(raw, p - 8), u32(raw, p - 4) >> 16) != (0x70000, 0x70001, 0x4010):
                continue
            desc = u32(raw, p - 4) & 0xFFFF
            base = objs[0xEC5647E9, u32(table, at + 8)][1]
            side = u32(db, objs[0x3059B9C3, u32(db, base + 12)][1])
            require(index[side].uncompressed_size > 0, f"missing side table for {i}")
            lookup = material_table(index, side)
            yield hx(u32(db, objs[0xFF7DBFD4, lookup[desc]][1]))


def compare_type0(mapped, index, table, rows, db, objs, raws):
    def body(raw):
        hits = [(off, size) for group in structure(raw) for off, size, kind in group[2] if kind == 0]
        require(len(hits) == 1 and hits[0][1] == 0x340, "type 0 component")
        n, size = hits[0]
        return raw[n:n + size]

    i = 65885
    raw = asset(index, mapped[i])
    ref = body(raw)
    textures = list(matching_materials(raw, structure(raw), i, index, table, rows[i], db, objs))
    require(textures == ["0x711A15B3"] and u32(ref, 0x290) == 0xE0DCECFF, "65885 reference")
    diffs = {}
    for other in (10500, 10510):
        test = body(raws[other])
        diffs[other] = [hex(k) for k in range(0, len(ref), 4) if u32(ref, k) != u32(test, k)]
    require(diffs == {10500: ["0x28c", "0x290"], 10510: ["0x280", "0x28c", "0x290"]},
            "type 0 comparison")
    return {"reference": i, "g1e": hx(mapped[i]), "sha256": sha(raw), "size": len(ref),
            "texture": textures[0], "argb": hx(u32(ref, 0x290)), "different_dwords": diffs}


def analyze():
    original = LfmbArchive(GAME / "archive_backup_v2.02_vanilla/archive_03.bin")
    table = original.decompress_entry(690)
    require(table == LfmbArchive(GAME / "archive/archive_03.bin").decompress_entry(690),
            "archive_03 live effect table differs from reference")
    rows = {u32(table, p): p for p in range(8, len(table), 104)}
    require(len(rows) == u32(table, 4) and len(rows) * 104 + 8 == len(table), "effect table")
    index = {e.resource_id: e for e in ba.rdb_entries(PKG / "root.rdb")}
    db = asset(index, 0xD14D76EF)
    objs = kids_objects(db)
    effects = {k: u32(db, v) for (t, k), (_, v) in objs.items() if t == 0xEC5647E9}
    all_g1e = {k for k, e in index.items() if e.type_id == 0xB097D41F}
    mapped = {i: effects[u32(table, p+8)] for i, p in rows.items()
              if effects.get(u32(table, p+8)) in all_g1e}
    require(len(mapped) == len(set(mapped.values())) == 3909, "unique mappings")
    require(mapped[100102] == 0x8F0819BE, "fists cue resource")
    reverse = {rid: i for i, rid in mapped.items()}
    info, raws, textures = {}, {}, {}
    for i in PINS:
        entry = index[mapped[i]]
        raw, meta = ba.read_host_asset(PKG, entry)
        info[i] = inspect_effect(i, entry, raw, meta, table, rows[i], db, objs, index, textures)
        raws[i] = raw
    for i in REFERENCE:
        info[i]["reference_tint"] = proposed_digest(i, raws[i], info[i], False)
        info[i]["lighter_rgb"] = proposed_digest(i, raws[i], info[i], True)
    a, b = raws[10510], raws[10542]
    require(info[10510]["side_table"] == info[10542]["side_table"], "different red material table")
    require(list(colors(a)) == list(colors(b)), "red comparison layout")
    diffs = [p for p in range(0, 0xE6D8, 4) if u32(a, p) != u32(b, p)]
    same, rare = [], {"B4E6FA": [], "AAC8FF": []}
    target = signature(structure(raws[10500]))
    materials = Counter()
    for rid in sorted(all_g1e):
        raw = asset(index, rid)
        groups = structure(raw)
        if rid in reverse:
            i = reverse[rid]
            materials.update(matching_materials(raw, groups, i, index, table, rows[i], db, objs))
        if signature(groups) == target:
            same.append(reverse.get(rid, hx(rid)))
        for rgb in rare:
            if bytes.fromhex(rgb)[::-1] in raw:
                rare[rgb].append(reverse.get(rid, hx(rid)))
    require(all(sorted(v) == [10500, 10510] for v in rare.values()), "rare RGB membership")
    shared = [(0x5284, 0xB5D0), (0x5704, 0xBA50), (0x5B34, 0xBE80), (0x5FE4, 0xC330)]
    for left, right in shared:
        for field in ("argb", "g1t"):
            require(info[10490]["tints"][hex(left)][field] == info[10510]["tints"][hex(right)][field],
                    "10510 auxiliary tints do not match 10490")
    return {
        "scope": "Offline metadata only. No rendered result or character afterimage verified.",
        "archive03_690_sha256": sha(table), "rows": len(rows), "effect_objects": len(effects),
        "known_g1e_mappings": len(mapped), "g1e_scanned": len(all_g1e),
        "same_component_kinds_ignoring_group_order": same, "raw_rgb_matches": rare,
        "type0_290_descriptor_4010_00070001_g1t_counts": materials,
        "type0_native_soft_texture_example": compare_type0(mapped, index, table, rows, db, objs, raws),
        "shared_10490_10510_tint_texture_pairs": {hex(l): hex(r) for l, r in shared},
        "red_10542_vs_10510_before_final_component": {
            "changed_tint_offsets": [hex(p) for p in diffs if p in set(colors(a))],
            "other_dword_offsets": [hex(p) for p in diffs if p not in set(colors(a))]},
        "tmg_archive02": scan_tmg(), "fists_g1e": hx(mapped[100102]),
        "effects": info, "textures": textures,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true")
    mode.add_argument("--check", action="store_true")
    args = parser.parse_args()
    report = analyze()
    text = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
    if args.check:
        require(REPORT.read_text(encoding="utf-8") == text, "report drift")
        print("OK", report["g1e_scanned"], "G1E,", report["tmg_archive02"]["packs"], "TMG packs")
    elif args.write:
        REPORT.parent.mkdir(exist_ok=True, parents=True)
        REPORT.write_text(text, encoding="utf-8")
    else:
        print(text, end="")
