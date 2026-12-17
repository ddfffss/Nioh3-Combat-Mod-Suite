"""Read-only cross-check of N3 pulse eligibility and the katana Flux timelines."""
import argparse
import collections
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/release/combat/audio"))
from build_audio import BIG, SMALL, SIGN, STANCE, require, u32

sys.path.insert(0, str(ROOT / "仁王3冲A滑板鞋优化" / "verify"))
from dash_independent_parser import DashWeaponAction01, LfmbArchive

FLUX = {2006, 2007, 3006, 3007, 4006, 4007}
PULSE = {2009, 3009, 4009}


def tmg_sounds(buf):
    require(buf[:8] == b"TMG_PACK", "not a TMG")
    count = u32(buf, 20)
    t1, _, t3 = struct.unpack_from("<3I", buf, 32)
    offsets = [*struct.unpack_from(f"<{count}I", buf, t1), len(buf)]
    first = t3 + 16
    for i in range(min(u32(buf, t3), (offsets[0]-first)//8)):
        motion, index = struct.unpack_from("<ii", buf, first+i*8)
        if motion < 0 or not 0 <= index < count:
            continue
        data = buf[offsets[index]:offsets[index+1]]
        total, events, _, sound = struct.unpack_from("<4I", data, 4)
        for j in range(total):
            frame, op, slot = struct.unpack_from("<3I", data, events+j*12)
            if op == 10:
                yield motion, frame, u32(data, sound+80*slot+28)


def audit_timings(raw):
    inside, outside = collections.Counter(), collections.Counter()
    for motion, _, cue in tmg_sounds(raw):
        if motion in FLUX:
            inside[cue] += 1
        elif motion not in PULSE:
            outside[cue] += 1
    require(inside and all(outside[z] > 0 for z in inside), "check for unique Flux sounds")
    require(not set(inside) & {BIG, SMALL, SIGN, STANCE}, "pulse audio in motion")
    return {f"{z:08X}": [n, outside[z]] for z, n in inside.items()}


def flag(rule):
    return bool(u32(rule.raw, 0x4C) & 1)


def audit_states(table):
    actions = [a for a in table.actions if a.owner_skill_id == 0xCEC4]
    data = {}
    for skill in (0xCEC4, 0x2C67):
        rules = [r for r in table.rules if r.sk3c == skill]
        data[f"0x{skill:04X}"] = {"flag_set": sum(map(flag, rules)), "rules": len(rules)}
    data["states"] = len(actions)
    return data


def audit_katana(t):
    require(all(flag(t.rules[j]) for j in range(9315, 9322)), "changed katana rule")
    require(not any(flag(t.rules[j]) for j in (5573, 5576)), "check Flux II")
    for j in [*range(371, 377), *range(409, 415)]:
        a = t.actions[j]
        require(a.motion_id in FLUX and a.owner_skill_id == 0xCEC4, "unexpected owner or motion")
        pairs = [struct.unpack_from("<3H", a.raw, i) for i in range(64, 160, 6)]
        require((0x47, 0, 1) in pairs and (0x39, 0, 14) in pairs, "changed local events")
    step = t.sz_sec5
    require(struct.unpack_from("<HB", t.sections[5], 71*step+4) == (2100, 6), "event 71")
    require(u32(t.sections[5], 71*step+0x6C) == 0xCEC4, "changed skill ID")
    require(struct.unpack_from("<BB", t.sections[5], 57*step+0x59) == (25, 3), "event 57")


def audit_runtime(path):
    code = path.read_bytes()
    def immediate(rva):
        return u32(code, rva-0x1000)
    require(immediate(0x84437A) == SMALL and
            (immediate(0x84437A) + immediate(0x8442AB)) & 0xFFFFFFFF == BIG, "cue pair")
    require(immediate(0x8456E6) == SIGN, "sign")
    require(immediate(0x2F9317) == immediate(0x4F6313) == STANCE, "stance")
    for call, target in [(0x844831, 0x84422C), (0x84437E, 0x3ECFB4),
                         (0x6704E3, 0x2F8848), (0x67F7EC, 0x2A0508)]:
        dest = call+5+struct.unpack_from("<i", code, call+1-0x1000)[0]
        require(code[call-0x1000] == 0xE8 and dest == target, f"changed call {call:X}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=Path(r"<NIOH3_GAME_DIR>"))
    parser.add_argument("--text", type=Path, help="existing v2.02 .text dump, RVA 0x1000")
    args = parser.parse_args()
    states = LfmbArchive(args.game / "archive_backup_v2.02_vanilla" / "archive_01.bin")
    out = {}
    for i in [404, 91, 371, 308, 178, 261, 505, 246]:
        one = DashWeaponAction01(states.decompress_entry(i), str(i))
        if i == 404:
            audit_katana(one)
        out[i] = audit_states(one)
    timing = LfmbArchive(args.game / "archive" / "archive_02.bin")
    motion = {i: audit_timings(timing.decompress_entry(i)) for i in [764, 1131]}
    if args.text:
        audit_runtime(args.text)
    print(json.dumps({"rules": out, "motion_flux_vs_other": motion,
                      "checked_local_text": bool(args.text)}, indent=2))


if __name__ == "__main__":
    main()
