"""Read local reference archives and print source indices for the recoil option.

Run this file with the project Python and -B. Without --write the report only
goes to stdout. No archives are modified, and no asset records are exported.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
import json
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
DATA = ROOT / "dist/diagnostics/guard-studies"
SKILLS = ROOT / "仁王3武技槽位魔改"
REF = ROOT / "仁王3妖怪技变身复活" / "re_nioh2_ref"
sys.path[:0] = [str(SKILLS / "verify"), str(SKILLS / "re_archive/scripts")]
from independent_parsers import LfmbArchive, WeaponAction01
from lfmb_tool import decompress_lfmb_payload

V3 = SKILLS / "releases/profiles/v3.0_Universal_All16/archive_01.bin"
sys.path.insert(0, str(ROOT / "tools/release/combat"))
from action_options import PROFILES as BASELINES
SPEC = SKILLS / "re_bugs/v3_patch_spec.json"
NO_ID = 0xFFFFFFFF
RECOIL = {1072, 1073}
MOVEMENT = {
    0x469: "dash_quick", 0x46A: "dash_heavy",
    **{0x46B + j: "step_quick" for j in range(4)},
    **{0x46F + j: "step_heavy" for j in range(4)},
    **{0x706 + j: "roll_quick" for j in range(4)},
    **{0x70A + j: "roll_heavy" for j in range(4)},
}
EXCLUSIONS = {
    "ninja": "忍者条件不取武士三段。保留完整入口。",
    "owned_skill": "sec1+DC 标明专属武技。即使与普攻共享规则编号也不替换此引用。",
    "no_contact": "无本动作 sec2 判定，含空占位和 2063。没有本次攻击撞防的直接证据。",
    "alternate": "非普通攻防入口，如双刀 2502/4502。后者由专属动作引出。",
    "shared_69e": "公共 472 的 10510、10700..10702 通过 069E 进入 10704/10705。单列，排除常规地面与冲闪范围。",
    "nonstandard": "非带武士段位条件的标准撞防入口。",
    "no_incoming": "武器本地及公共 282/472 无转移目标指向此动作，缺少可达证据。",
}


def require(value, detail):
    if not value:
        raise ValueError(detail)


def rows(f, i):
    return [f.rules[k] for k in f.state_lists[i][1]]


def recoil_targets(f):
    return {a.action_code: a.motion_id for a in f.actions if a.motion_id in RECOIL}


def signature(f):
    """Compare only relevant sources and their ordered reaction rules."""
    goals = recoil_targets(f)
    for i, a in enumerate(f.actions):
        routes = [(r.idx, r.raw) for r in rows(f, i) if r.target_code in goals]
        if routes:
            yield (i, a.action_code, a.motion_id, a.raw[11], a.owner_skill_id,
                   tuple(f.state_lists[i][0]), tuple(routes))


def standard_rule(r):
    ops = struct.unpack_from("<5H", r.raw, 0x20)
    return (
        ops[:2] == (0x78, 0x341)
        and (ops[2], r.neg_mask) in ((0x2DA, 4), (0x2DB, 0), (0x2DC, 0))
        and ops[3] in (0x7A, 0xFFFF) and ops[4] == 0xD9
        and r.or_mask == 0 and not any(arg for _, arg, _, _ in r.conds)
        and r.sk3c == -1 and r.alt_target == 0xFFFF
        and (r.fr_start, r.fr_end) == (-32768, 32767)
        and all(x == 0xFFFF for x, _ in r.inps) and r.raw[0x19] == 0
    )


def index_incoming(f):
    incoming = defaultdict(list)
    for i, a in enumerate(f.actions):
        for r in rows(f, i):
            incoming[r.target_code].append((i, r))
    return incoming


def movement_origins(f, incoming, i, seen=frozenset()):
    """Follow direct dodge attacks, nested dispatchers and same-animation copies."""
    if i in seen:
        return set()
    a = f.actions[i]
    out = set()
    for j, r in incoming[a.action_code]:
        p = f.actions[j]
        if any(op in (0x76, 0x82) or op == 0x5A3 and arg in (10, 15)
               for op, arg, _, _ in r.conds):
            continue
        if p.action_code in MOVEMENT:
            out.add(MOVEMENT[p.action_code])
        elif p.motion_id in (*range(1080, 1100), 7080, 7081, 7086, 7087):
            if r.inps[0] in ((0, 1), (1, 1)) and r.sk3c == -1:
                prefix = "roll_" if 1090 <= p.motion_id < 1100 else "step_"
                out.add(prefix + ("quick" if r.inps[0][0] == 0 else "heavy"))
        elif p.motion_id == -1 and p.action_code not in (0x27C, 0x27F):
            # Only follow zero-frame movement dispatchers. A finisher can also
            # accept heavy inside a roll, then fall through to a standing attack.
            if r.sk3c == -1 and len(seen) < 3 and any(
                f.actions[k].action_code in MOVEMENT for k, _ in incoming[p.action_code]
            ):
                out.update(movement_origins(f, incoming, j, seen | {i}))
        elif p.motion_id == a.motion_id and p.owner_skill_id == NO_ID:
            if (0x4CE, 0x3C14, False, False) in r.conds:
                out.update(movement_origins(f, incoming, j, seen | {i}))
    return out


def category(f, incoming, i):
    a = f.actions[i]
    if a.owner_skill_id != NO_ID:
        return "owned_skill"
    if a.motion_id in (10704, 10705):
        return "shared_69e"
    if a.motion_id in (2502, 4502):
        return "alternate"
    if not f.state_lists[i][0]:
        return "no_contact"
    if not incoming[a.action_code]:
        return "no_incoming"
    moving = movement_origins(f, incoming, i)
    if moving:
        return "+".join(sorted(moving))
    # Post-recoil light and heavy can use the same motion number (e.g. odachi).
    specific = {r.inps[0][0] for j, r in incoming[a.action_code]
                if f.actions[j].motion_id in RECOIL and r.inps[0] in ((0, 1), (1, 1))}
    if specific in ({0}, {1}):
        return "ordinary_quick" if 0 in specific else "ordinary_heavy"
    if a.motion_id // 1000 in (2, 3, 4):
        m = a.motion_id % 1000
        if 100 <= m <= 150:
            return "ordinary_quick"
        if 300 <= m <= 320:
            return "ordinary_heavy"
    raise ValueError(f"unclassified source S{i} mot={a.motion_id}")


def assess(f, spec):
    goals = recoil_targets(f)
    incoming = index_incoming(f)
    eligible, excluded = defaultdict(list), defaultdict(list)
    by_stance, details, rules = defaultdict(list), {}, {}
    kept, changed = set(), set()
    for i, a in enumerate(f.actions):
        contacts = [r for r in rows(f, i) if r.target_code in goals]
        if not contacts:
            continue
        if spec["style"] == "Ninja":
            kind = "ninja"
        else:
            kind = category(f, incoming, i)
            if kind not in EXCLUSIONS and not all(map(standard_rule, contacts)):
                kind = "nonstandard"
        skip = kind in EXCLUSIONS
        (excluded if skip else eligible)[kind].append(i)
        if not skip:
            mode = {0: "forced_high", 1: "forced_mid", 2: "forced_low", 4: "inherit"}[a.raw[11]]
            by_stance[mode].append(i)
        details[i] = [f"{a.action_code:04X}", a.motion_id, a.raw[11],
                      None if a.owner_skill_id == NO_ID else f"{a.owner_skill_id:04X}",
                      [r.idx for r in contacts]]
        for r in contacts:
            (kept if skip else changed).add(r.idx)
            rules[r.idx] = [goals[r.target_code], [
                ("!" if neg else "") + f"{op:04X}" for op, _, neg, _ in r.conds]]
    dormant = sorted({r.idx for r in f.rules if r.target_code in goals} - kept - changed)
    ids = sorted(i for group in eligible.values() for i in group)
    require(len(ids) == len(set(ids)) and len(ids) == sum(map(len, by_stance.values())),
            "ambiguous source classification")
    return {
        "name": spec["zh"], "entry": spec["archive_01_entry"],
        "eligible_states": ids, "by_kind": dict(eligible), "by_entry_stance": dict(by_stance),
        "excluded": dict(excluded), "shared_with_excluded": sorted(kept & changed),
        "unreferenced_recoil_rules": dormant, "rules": rules, "states": details,
    }


def nioh2_spear():
    """Verify the Nioh 2 attack and transition observations against local data."""
    with (REF / "archive_00.lnk").open("rb") as fp:
        fp.seek(32 + 292 * 32)
        off, size, stored, flag = struct.unpack("<4Q", fp.read(32))
        fp.seek(off)
        blob = fp.read(stored if flag else size)
    if flag:
        blob = decompress_lfmb_payload(blob, size, flag)
    require(struct.unpack_from("<I", blob)[0] == 7, "unexpected N2 layout")
    sections = [blob[o:o+n] for o, n in (struct.unpack_from("<II", blob, 4+8*k)
                                        for k in range(7))]
    n1, sz1, _, sz2, _, _, sz3 = struct.unpack_from("<7H", sections[0], 4)
    lengths = struct.unpack_from(f"<{n1}H", sections[0], 0x30)
    offset = (0x30 + n1*2 + 15) & ~15
    roots = []
    for length in lengths:
        buf = struct.unpack_from(f"<{length//2}H", sections[0], offset)
        p = 1 + buf[0]
        roots.append((buf[1:p], buf[p+1:p+1+buf[p]]))
        offset += length

    def rule(k):
        return sections[3][k*sz3:(k+1)*sz3]

    def dest(k):
        return struct.unpack_from("<H", rule(k), 0x14)[0]

    def code(i):
        return struct.unpack_from("<H", sections[1], i*sz1+12)[0]

    def motion(i):
        return struct.unpack_from("<i", sections[1], i*sz1+32)[0]

    v = WeaponAction01((SKILLS / "re_archive/unpacked/archive_01_entry_0371_vanilla.bin").read_bytes())
    for k, i, op in [(3386, 37, 0x51), (3387, 99, 0x50), (3388, 161, 0x52)]:
        require(k in roots[197][1] and dest(k) == code(i)
                and struct.unpack_from("<H", rule(k))[0] == op, "N2 stance dispatcher")
    for i in range(161, 167):
        hs2 = [struct.unpack_from("<H", sections[2], h*sz2+8)[0] for h in roots[i][0]]
        hs3 = [struct.unpack_from("<H", v.sections[2], h*v.sz_sec2+8)[0]
               for h in v.state_lists[i+2][0]]
        require(motion(i) == v.actions[i+2].motion_id and hs2 == hs3, "N2/N3 spear mismatch")
        require({5732, 5733} <= set(roots[i][1]), "N2 low recoil refs")
    for k in range(5732, 5736):
        r = rule(k)
        require(struct.unpack_from("<5H", r) ==
                (0xA4, 0xCB, 0x50, 0xA6 if k % 2 == 0 else 0xFFFF, 0x1AC)
                and r[0x31] == 4 and dest(k) == code(231 + k % 2)
                and motion(231 + k % 2) == 1072 + k % 2, "N2 recoil signature")
    for k in (3013, 3014):
        require(k in roots[161][1] and dest(k) == code(281) and motion(281) == 5040
                and tuple(rule(k)[11:15]) == (2, 1, 31, 4), "N2 Flying Monkey")
    require(not any(dest(k) in {code(231), code(232)} for k in roots[281][1]), "N2 vault")
    require(v.actions[296].motion_id == 5040 and v.actions[296].owner_skill_id == 0xA6E1
            and not any(r.target_code in recoil_targets(v) for r in rows(v, 296)), "N3 vault")
    return {
        "entry": 292, "low_spear": "二代 S161..166 与三代 S163..168 动画和逐条起判帧吻合。",
        "stance": "S197 R3386..3388 以 51/50/52 选择中/上/下。R5732..5735 使用 A4 CB 50 [A6] 1AC，+31 为 04。",
        "recoil_refs": {k: sum(k in ids for _, ids in roots) for k in range(5732, 5736)},
        "vault": "二代 S161 R3013/3014 前闪到 S281，三代飞猿 S296，均为 5040，自身没有进入 1072/73 的规则。",
        "limit": "二代数据能确认段位条件和反弹入口。不能据此断定其运行时采样时点。",
    }


def verify_engine():
    """Read the existing offline capture. Never attach to a running process."""
    sys.path.insert(0, str(ROOT / "仁王3冲A滑板鞋优化/re_runtime"))
    import re_helper as offline

    def op(address):
        instruction = next(offline.MD.disasm(offline.read_bytes(address, 15), address))
        return instruction.mnemonic, instruction.op_str

    table = 0x1016B4
    for base, field in ((0x2DA, 0x85C), (0x554, 0x860)):
        for offset, register in enumerate(("ebx", "r15d", "2")):
            address = offline.read_u32(table + 4*(base + offset))
            require(op(address) == ("cmp", f"dword ptr [rsi + {field:#x}], {register}"),
                    f"stance comparison {base+offset:#x}")
    for src, dst, field in ((0x4F61FC, 0x4F6202, 0x860), (0x4F62B0, 0x4F62B6, 0x864)):
        require(op(src) == ("mov", "eax, dword ptr [rdi + 0x85c]"), "snapshot read")
        require(op(dst) == ("mov", f"dword ptr [rdi + {field:#x}], eax"), "snapshot write")
    require(op(0x4F620F) == ("movsx", "ebx, byte ptr [rax + 0xb]"), "action stance")
    require(op(0x4F6273) == ("mov", "dword ptr [rdi + 0x85c], edx"), "action stance write")
    for check, key, write in ((0x2F912F, 0x9C, 0x197F0C1), (0x2F915E, 0x9D, 0x197F0D4),
                              (0x2F918D, 0x9E, 0x2F9390)):
        require(op(check) == ("mov", f"edx, {key:#x}"), "stance input")
        require(op(write)[1].startswith("dword ptr [rdi + 0x85c],"), "manual stance write")
    for start, end in ((0x2F8FF8, 0x2F93B0), (0x197F064, 0x197F160)):
        instructions = offline.MD.disasm(offline.read_bytes(start, end-start), start)
        seen = [i for i in instructions]
        require(seen[-1].address >= end-16, "incomplete stance path")
        require(not any("[rdi + 0x860]" in i.op_str or "[rdi + 0x864]" in i.op_str
                        for i in seen), "manual input path unexpectedly uses snapshot")
    return "已复核离线捕获中的段位条件、动作赋值顺序与手动切段路径。未运行游戏。"


def run(check_engine=False):
    spec = json.loads(SPEC.read_text(encoding="utf-8"))["weapons"]
    profiles = {"v3": LfmbArchive(V3)}
    for name, path in sorted(BASELINES.items()):
        profiles[name] = LfmbArchive(path / "archive_01.bin")
    require(all(not a.errors for a in profiles.values()), "invalid LFMB profile")
    common = [WeaponAction01(profiles["v3"].decompress_entry(k)) for k in (282, 472)]
    common_targets = {r.target_code for f in common for r in f.rules}
    require(0x69E in common_targets, "special attack dispatcher")
    results = {}
    for w in sorted(spec, key=int):
        idx = spec[w]["archive_01_entry"]
        refs = {tag: WeaponAction01(arc.decompress_entry(idx)) for tag, arc in profiles.items()}
        native = SKILLS / f"re_archive/unpacked/archive_01_entry_{idx:04d}_vanilla.bin"
        if native.exists():
            refs["vanilla"] = WeaponAction01(native.read_bytes())
        canonical = list(signature(refs["v3"]))
        for tag, f in refs.items():
            require(not f.errors, (tag, w, f.errors))
            require(list(signature(f)) == canonical, f"{tag} w{w} changed recoil signature")
        results[w] = assess(refs["v3"], spec[w])
        for i in results[w]["excluded"].get("no_incoming", []):
            code = refs["v3"].actions[i].action_code
            require(code not in common_targets, f"w{w} S{i} has a shared caller")
        results[w]["vanilla_copy_checked"] = native.exists()
    require(results["4"]["shared_with_excluded"] == [9023, 9024, 9025, 9026],
            "Spear excluded sources still need the same rules")
    require(104 in results["4"]["by_kind"]["ordinary_heavy"], "Spear upper heavy")
    require(results["4"]["by_entry_stance"]["forced_high"] == [100, 104, 111, 581],
            "Spear high stance")
    require(not results["5"]["eligible_states"], "Axe has no normal recoil")
    require(495 in results["10"]["by_kind"]["step_heavy"], "nested glaive dispatcher")
    require(376 in results["14"]["by_kind"]["step_heavy"], "shield spear variation")
    require(set(results["4"]["excluded"]["owned_skill"]) == set(range(664, 670)),
            "Spear Flourish variant")
    return {
        "scope": "离线诊断。只列各武器已引用的自身撞防反弹来源。未列动作全部不改。",
        "profiles_compared": list(profiles),
        "state_fields": ["action_hex", "motion", "sec1_0B", "owner_hex", "recoil_rule_ids"],
        "rule_fields": ["target_motion", "conditions_hex"],
        "why_excluded": EXCLUSIONS,
        "engine": {
            "verification": verify_engine() if check_engine else "未重读运行时代码。可传 --verify-engine 对照本地离线捕获。",
            "current": "0xFC72F..0xFC74D 的 2DA/B/C 比较 FSM+85C。0x2F912F/915E/918D 检查手动切上中下，0x197F0C1/0x197F0D4/0x2F9390 更新 +85C、+86C。",
            "snapshot": "0x4F61FC..6202 把 +85C 存到 +860。0xFC762..779 的 554/555/556 读 +860。仅能直接代表继承段位的动作。",
            "effective": "0x4F620F..6273 根据 sec1+0B 决定段位。0x4F62B0..62B6 把此后的 +85C 存到 +864。该手动切段路径未写 +860 或 +864。",
            "guard": "0xF7A3A 的 78 读碰撞反馈或 FSM 第 0x59 位。0xF7B7E 的 7A 筛选反弹分支。原样保留 78、341、7A、D9。",
            "strategy": "仅改选中来源的局部引用。继承段位时第三条件 2DA/B/C 改 554/555/556，保留否定。强制段位 0/1/2 时按起手段位计算第三条件，假则不挂此反弹入口，真则只移除该条件。不要就地改共享规则。",
        },
        "nioh2": nioh2_spear(), "weapons": results,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="write guard_sources.json under dist/diagnostics")
    parser.add_argument("--verify-engine", action="store_true", help="check the local offline code capture")
    args = parser.parse_args()
    report = run(args.verify_engine)
    data = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.write:
        DATA.mkdir(exist_ok=True, parents=True)
        (DATA / "guard_sources.json").write_text(data, encoding="utf-8")
        print({w: len(r["eligible_states"]) for w, r in report["weapons"].items()})
    else:
        print(data, end="")
