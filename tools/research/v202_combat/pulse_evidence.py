"""Read-only Ki Pulse evidence from local Nioh 2 references, optional Nioh 3 comparison.

Run with the project's Python, using -B. Without --package only Nioh 2 is read.
With --package, give the Nioh 3 package directory and optionally --tools.
Only metadata is saved under dist/diagnostics. No texture, sound or effect is exported.
"""
import argparse
import collections
import difflib
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
DATA = ROOT / "dist/diagnostics/n2-effects"
SRC = ROOT / "仁王3妖怪技变身复活"
DECK = SRC / "re_sd_v4" / "deck_pull" / "archive"
TARGETS = SRC / "re_sd_v41" / "extracted" / "n2_targets"
sys.path.insert(0, str(SRC / "re_crossgen_m4"))
from extract_n2_v3_pack_on_deck import read_k300_entry, read_k300_toc


def u32(data, off):
    return struct.unpack_from("<I", data, off)[0]


def sha(data):
    return hashlib.sha256(data).hexdigest().upper()


def pack_index(blob):
    table = u32(blob, 40)
    count = u32(blob, table)
    pairs = struct.iter_unpack("<II", blob[table + 8:table + 8 + count * 8])
    index = {k: v for k, v in pairs if k != 0xFFFFFFFF}
    assert len(index) == u32(blob, 20)
    return index


def location(blob, index):
    return tuple(u32(blob, u32(blob, field) + index * 4) for field in (32, 36))


def effect_banks(fp, toc):
    for bank, (base, size, _, compressed) in enumerate(toc):
        fp.seek(base)
        head = fp.read(64)
        if head[:8] != b"EFFRESPK":
            continue
        assert not compressed
        start = base + u32(head, 48)
        fp.seek(start)
        head = fp.read(64)
        assert head[:8] == b"G1E_PACK"
        if not u32(head, 20):
            continue
        fp.seek(start)
        meta = fp.read(u32(head, 48))
        for key, slot in pack_index(meta).items():
            off, length = location(meta, slot)
            assert start + off + length <= base + size
            fp.seek(start + off)
            yield bank, key, slot, fp.read(length)


def color_slots(effect):
    # Empirical material layout. Type 1 can have +4=70000 but +20=01000001.
    # A texture reference at +2C filters out non-material structures.
    words = memoryview(effect).cast("I")
    for i, value in enumerate(words):
        if (i >= 12 and words[i - 11] >> 16 == 7 and 64 <= words[i - 12] < len(effect)
                and words[i - 4] >> 24 in (0, 1, 5) and words[i - 1] >> 24 == 0x40):
            yield i * 4, value


def components(effect):
    assert effect[:8] == b"XF1G5200" and u32(effect, 8) == len(effect)
    start = 0xC0
    for group in range(u32(effect, 0x68)):
        slot = start + 0x50
        for tier, count in enumerate(struct.unpack_from("<4I", effect, start + 8)):
            for idx in range(count):
                offset = slot + u32(effect, slot)
                size, kind = struct.unpack_from("<II", effect, offset)
                assert offset + size <= start + u32(effect, start)
                yield group, tier, idx, kind, offset, size
                slot += 4
        start += u32(effect, start) + 0x54


def describe(effect):
    layout = list(components(effect))
    palette = []
    for off, value in color_slots(effect):
        parent, = [c for c in layout if c[4] <= off < c[4] + c[5]]
        palette.append(dict(offset=hex(off), tier_index=parent[:3], kind=hex(parent[3]),
                            local=hex(off - parent[4]), texture=f"{u32(effect, off-4):08X}",
                            argb=f"{value:08X}"))
    return dict(bytes=len(effect), sha256=sha(effect), components=layout, colors=palette)


def timeline():
    manifest = json.loads((TARGETS / "extraction_manifest.json").read_text(encoding="utf-8"))
    source, = [r for r in manifest["extracted"] if r["a01_idx"] == 1794]
    pack = (TARGETS / source["rel"]).read_bytes()
    assert sha(pack) == source["sha256"] and pack[:8] == b"TMG_PACK"
    index = pack_index(pack)
    out = {}
    needles = [*range(3505, 3510), 0xA6AF13C6, 0xCBFE6DF6]
    hits = {f"{k:08X}": [] for k in needles}
    for key, slot in sorted(index.items()):
        off, size = location(pack, slot)
        raw = pack[off:off + size]
        for k in needles:
            if struct.pack("<I", k) in raw:
                hits[f"{k:08X}"].append(key)
        if key not in (99056, *range(99100, 99107)):
            continue
        version, count, events, fx, end = struct.unpack_from("<5I", raw)
        assert version == 1 and fx == events + count * 12 and end == fx + count * 124
        rows = []
        for i in range(count):
            frame, kind, instance = struct.unpack_from("<III", raw, events + i * 12)
            assert frame == kind == 0 and instance == i
            pos = fx + instance * 124
            rows.append(dict(frame=frame, effect=u32(raw, pos), bone=u32(raw, pos + 44),
                             id_offset=hex(pos), bone_offset=hex(pos + 44)))
        out[key] = dict(slot=slot, effects=rows)
    for key, expected in ((99100, [3510, 99003]), (99101, [3511, 99003])):
        assert [(r["effect"], r["bone"]) for r in out[key]["effects"]] == [(v, 9) for v in expected]
    return dict(source=source, records=len(index), timeline=out, raw_u32_le_hits=hits)


def sounds():
    with (DECK / "archive_16.lnk").open("rb") as fp:
        toc = read_k300_toc(fp)
        bank = read_k300_entry(fp, toc[0])
        other = read_k300_entry(fp, toc[8])
    assert bank[:4] == other[:4] == b"KTSR"
    samples = {u32(bank, m.start()-20): m[0][:-1].decode("ascii")
               for m in re.finditer(rb"sys_twl_zanshin_[a-z]+_[abc]\x00", bank)}
    assert len(samples) == 12
    records = []
    for m in re.finditer(rb"SYS_ICHIJI_KIRYOKU(?:_S|_SIGN)?\x00", bank):
        pos = m.start()-48
        assert u32(bank, pos) == 0x368C88BD
        row = bank[pos:pos + u32(bank, pos+4)]
        matched = {f"{i:08X}": name for i, name in samples.items() if struct.pack("<I", i) in row}
        records.append(dict(name=m[0][:-1].decode("ascii"), name_offset=hex(m.start()),
                            record_id=f"{u32(bank, pos+8):08X}", referenced_samples=matched))
    assert [len(r["referenced_samples"]) for r in records] == [3, 3, 6]
    others = [dict(name=m[0][:-1].decode("ascii"), name_offset=hex(m.start()),
                   record_id=f"{u32(other, m.start()-40):08X}")
              for m in re.finditer(rb"ACT_ZANZOU(?:_SPIRIT)?\x00", other)]
    return dict(archive16_0_pulse_records=records, archive16_8_unconfirmed_names=others)


def fists():
    """Local N2 fists action table. Third event field is duration, not end frame."""
    with (SRC / "re_nioh2_ref" / "archive_00.lnk").open("rb") as fp:
        raw = read_k300_entry(fp, read_k300_toc(fp)[301])
    sections = [raw[off:off+size] for off, size in struct.iter_unpack("<II", raw[4:60])]
    count, stride = struct.unpack_from("<HH", sections[0], 4)
    n_events, event_size = struct.unpack_from("<HH", sections[0], 22)
    assert (count, stride, n_events, event_size) == (476, 176, 212, 160)
    states = []
    for i in range(count):
        state = sections[1][i*stride:(i+1)*stride]
        motion = u32(state, 32)
        if not 5240 <= motion <= 5245:
            continue
        cues = []
        for event, start, duration in struct.iter_unpack("<Hhh", state[64:160]):
            if event >= n_events:
                continue
            row = sections[5][event*event_size:(event+1)*event_size]
            effect = u32(row, 0x54)
            if effect != 0xFFFFFFFF:
                cues.append(dict(event=event, frame=start, duration=duration,
                                 char_effect_id=effect, field_58=u32(row, 0x58) & 0xFFFF))
        states.append(dict(state=i, action=hex(u32(state, 12) & 0xFFFF), motion=motion, cues=cues))
    assert [r["state"] for r in states] == list(range(464, 476))
    expected = [(99216, 77, 8), None, (99217, 79, 11), (99214, 71, 10), (99217, 79, 11), None]
    for row, cue in zip(states, expected * 2):
        assert [(r["char_effect_id"], r["frame"], r["duration"]) for r in row["cues"] if r["frame"]] == (
            [cue] if cue else [])
    inspected = {}
    for path in sorted(TARGETS.rglob("*tmg*.bin")):
        keys = pack_index(path.read_bytes())
        inspected[path.name] = sorted(set(range(99214, 99220)).intersection(keys))
    return dict(archive_00_entry=301, sec5_stride=event_size, field="0x54", rows=states,
                tmg_99214_to_99219=inspected,
                limit="No link from these N2 TMG IDs to a specific N2 effect bank ID has been established.")


def n2():
    chosen = {3505, 3506, 3507, 3508, 3509, 3510, 3511, 3530, 99003, 100102}
    effects, details, banks, raw_keys = {}, {}, set(), set()
    rgb_hits = {key: [] for key in ("B4E6FA", "AAC8FF", "DCECFF", "EEF5FF", "E4F5FF",
                                    "4489FB", "5E92C1", "54A4FF", "69A3B8", "8FD5EF", "8FB4EF", "B8E4FF")}
    count = 0
    with (DECK / "archive_04.lnk").open("rb") as fp:
        for bank, key, slot, effect in effect_banks(fp, read_k300_toc(fp)):
            count += 1
            raw_keys.add(key)
            banks.add(bank)
            colors = {value & 0xFFFFFF for _, value in color_slots(effect)}
            for rgb, hits in rgb_hits.items():
                if int(rgb, 16) in colors:
                    hits.append((bank, key))
            if bank == 0 and key in chosen:
                details[key] = dict(slot=slot, **describe(effect))
                effects[key] = effect
    assert set(effects) == chosen
    assert rgb_hits["B4E6FA"] == [(0, 3506), (0, 3507)]
    assert set(rgb_hits["AAC8FF"]) == {(0, 3506), (0, 3507), (0, 454572)}
    assert [len(details[k]["colors"]) for k in (3506, 3507, 3509, 3510, 3511, 99003)] == [8, 15, 15, 12, 12, 1]
    assert details[3510]["colors"] == details[3511]["colors"]
    return dict(source="archive_04.lnk / EFFRESPK / G1E_PACK", banks=len(banks),
                records=count, unique_ids=len(raw_keys), rgb_hits=rgb_hits,
                components_schema=["group", "tier", "index", "type", "offset", "size"],
                common_bank=details, player=timeline(), fists=fists(), sounds=sounds(),
                limits=["3506/3507 assignment uses texture/color evidence, not a traced N2 call.",
                        "A sound label does not prove which skill triggers the sound.",
                        "Texture and material metadata cannot establish character silhouette rendering."]), effects


# Texture RIDs from the N3 effect side tables. Ordered by increasing color offset.
N3_TEXTURES = {
    10530: [0xF3DF9C7B] * 2 + [0x7E65763A] * 5 + [0xA6B6095D] * 3,
    10500: [0xA6B6095D, 0x7E65763A, 0x010D4D10, 0x711A15B3, 0xC187B793,
            0xC187B793, 0x3BD934AE, 0x484D8931],
    10510: [0xB0FB6043, 0xB0FB6043, 0x711A15B3, 0xC187B793, 0x484D8931,
            0xC187B793, 0x3BD934AE, 0x484D8931, 0x4E09040A, 0x79DFE20A,
            0x911AA97D, 0x2CF36F7B, 0xDD8F85AE, 0x484D8931, 0xFF410B29,
            0x51A7AE6E, 0xFF410B29, 0xA6B6095D, 0x7E65763A, 0x010D4D10],
    65300: [0x6F12135C],
}


def delta(a, b):
    left = list(memoryview(a).cast("I"))
    right = list(memoryview(b).cast("I"))
    changed = []
    for op, i, j, k, end in difflib.SequenceMatcher(None, left, right, autojunk=False).get_opcodes():
        if op != "equal":
            changed.append(dict(op=op, n2_offset=hex(i*4), n3_offset=hex(k*4),
                                old=[hex(x) for x in left[i:j]], new=[hex(x) for x in right[k:end]]))
    assert a[0x120:0x500] == b[0x120:0x500]
    assert u32(a, 0xFBC) == 0x40100016 and u32(b, 0xFDC) == 0x40100000
    assert list(color_slots(a)) == [(0xFC0, 0xFFFFFFFF)]
    assert list(color_slots(b)) == [(0xFE0, 0xFFFFFFFF)]
    return changed


def textures(read):
    import numpy as np
    from PIL import Image
    sys.path.insert(0, str(SRC / "re_sd_v41"))
    import g1t_to_g1ts_converter as g1ts

    def pixels(data, width, height):
        img = Image.frombytes("RGBA", (width, height), data, "bcn", (7, "BC7"))
        return np.asarray(img, dtype=np.float32)

    def average(arr, height, width):
        h, w, _ = arr.shape
        return arr.reshape(height, h // height, width, w // width, 4).mean(axis=(1, 3))

    with (DECK / "archive_04.lnk").open("rb") as fp:
        raw = read_k300_entry(fp, read_k300_toc(fp)[1])
    assert raw[:8] == b"GT1G0600"
    table, count = struct.unpack_from("<II", raw, 12)

    def n2pix(slot):
        base = table + u32(raw, table + 4 * slot)
        shape = raw[base + 2]
        w, h = 1 << (shape & 15), 1 << (shape >> 4)
        if raw[base + 1] != 0x5F or min(w, h) < 32:
            return None
        assert u32(raw, base + 8) == 12
        return pixels(raw[base + 20:base + 20 + w * h], w, h)

    candidates = {}
    for i in range(count):
        img = n2pix(i)
        if img is not None:
            candidates[i] = average(img, 32, 32)
    matches = {}
    for rid in sorted({v for ids in N3_TEXTURES.values() for v in ids} - {0x010D4D10}):
        tex = g1ts.decode_g1ts(read(rid))
        assert tex["fmt"] == 0x5F
        a = pixels(tex["linear_mips"][0], tex["width"], tex["height"])
        small = average(a, 32, 32)
        best, runner_up = sorted((float(abs(small - v).mean()), i) for i, v in candidates.items())[:2]
        b = n2pix(best[1])
        h, w = [min(x, y) for x, y in zip(a.shape[:2], b.shape[:2])]
        mae = np.abs(average(a, h, w) - average(b, h, w)).mean(axis=(0, 1))
        matches[f"{rid:08X}"] = dict(best_n2=hex(best[1]), mae32=round(best[0], 4),
                                    second_mae32=round(runner_up[0], 4),
                                    mae_rgba=[round(float(x), 4) for x in mae],
                                    compared_wh=[w, h], identical_pixels=np.array_equal(a, b),
                                    different_channels=int(np.count_nonzero(a-b)) if a.shape == b.shape else None)
    assert matches["F3DF9C7B"]["best_n2"] == "0x1ba" and matches["F3DF9C7B"]["different_channels"] == 34
    assert matches["7E65763A"]["best_n2"] == "0x1a"
    return dict(archive04_1_textures=count, eligible_bc7_min32=len(candidates),
                method="Rank by 32x32 pooled RGBA MAE. Compare best at common dimensions. A nearest neighbor alone is not proof.",
                omitted_1px="010D4D10", matches=matches)


def prompt_chains(effect):
    """Follow relative links instead of assuming that emitter and material ordinals agree."""
    tiers = collections.defaultdict(dict)
    for row in components(effect):
        assert row[0] == 0
        tiers[row[1]][row[4]] = row
    colors = list(color_slots(effect))
    for _, _, index, _, start, size in tiers[0].values():
        second = start + 0x1A0 + u32(effect, start + 0x1A0)
        third = second + 0x20 + u32(effect, second + 0x20)
        material = tiers[2][third]
        (off, argb), = [(p, v) for p, v in colors if third <= p < third + material[5]]
        yield dict(chain=(index, tiers[1][second][2], material[2]), emitter_offset=hex(start),
                   color_offset=hex(off), argb=f"{argb:08X}"), effect[start:start + size]


def prompt_pairs(old, new):
    src, dst = list(prompt_chains(old)), list(prompt_chains(new))
    assert [row["chain"][2] for row, _ in src] == [10, 11, *range(10)]
    assert [row["chain"][2] for row, _ in dst] == list(range(10))
    pairs = []
    for (a, ea), (b, eb) in zip(src, dst):
        assert len(ea) == len(eb)
        changed = []
        for off in range(0, len(ea), 4):
            if off in (0x94, 0x1A0) or u32(ea, off) == u32(eb, off):
                continue
            assert off in (0x1C0, 0x1C8, 0x1E0, 0x1E8)
            fa, fb = (struct.unpack_from("<f", data, off)[0] for data in (ea, eb))
            assert abs(fa - fb) < 0.001
            changed.append(dict(offset=hex(off), abs_difference=abs(fa - fb)))
        pairs.append(dict(n2=a, n3=b, color_changed=a["argb"] != b["argb"],
                          emitter_changes_except_pointers=changed))
    assert sum(row["color_changed"] for row in pairs) == 6
    return dict(pairs=pairs, unmatched_n2=[row for row, _ in src[len(dst):]])


def type_zero(old, new):
    def locate(effect):
        row, = [c for c in components(effect) if c[1] == 2 and c[3] == 0]
        off, size = row[-2:]
        assert size == 0x340
        assert off + 0x290 in dict(color_slots(effect))
        return off, effect[off:off + size]

    i, a = locate(old)
    j, b = locate(new)
    changes = {hex(k): [f"{u32(a, k):08X}", f"{u32(b, k):08X}"]
               for k in range(0, len(a), 4) if u32(a, k) != u32(b, k)}
    assert set(changes) <= {"0x18", "0x280", "0x284", "0x28c", "0x290"}
    return dict(n2_color_offset=hex(i + 0x290), n3_color_offset=hex(j + 0x290),
                n2_argb=f"{u32(a, 0x290):08X}", n3_argb=f"{u32(b, 0x290):08X}", changes=changes)


def compare(package, tools, effects):
    sys.path.insert(0, str(tools))
    import bounded_archives as ba
    resources = {r.resource_id: r for r in ba.rdb_entries(package / "root.rdb")}

    def read(rid):
        return ba.read_host_asset(package, resources[rid], limit=150 * 1024 * 1024)[0]

    data = read(0x38BB8F8D)
    prompt = read(0x887D9AB9)
    return dict(n3_65300=describe(data), changes_99003_to_65300=delta(effects[99003], data),
                n3_10530=describe(prompt), prompt_3510_to_10530=prompt_pairs(effects[3510], prompt),
                type0_3506_to_10500=type_zero(effects[3506], read(0x7F66A235)),
                type0_3507_to_10510=type_zero(effects[3507], read(0x025090AF)),
                n3_100102=describe(read(0x8F0819BE)),
                n3_texture_ids={k: [f"{v:08X}" for v in ids] for k, ids in N3_TEXTURES.items()},
                comparison=textures(read))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path)
    parser.add_argument("--tools", type=Path, default=Path(r"<MODDING_TOOLS_DIR>\animation"))
    args = parser.parse_args()
    results, effects = n2()
    reports = {"nioh2.json": results}
    if args.package:
        reports["comparison.json"] = compare(args.package, args.tools, effects)
    for name, report in reports.items():
        DATA.mkdir(exist_ok=True, parents=True)
        (DATA / name).write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        print(f"{name} written")
    print(f"{results['records']} effects, {results['player']['records']} timeline records")


if __name__ == "__main__":
    main()
