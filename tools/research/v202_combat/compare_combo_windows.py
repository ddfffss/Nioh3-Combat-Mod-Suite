"""Offline Nioh 2 / Nioh 3 combo window comparison.

Run with Python -B. Reports are written under dist/diagnostics.
The 3.1.4 release is the reference even if newer builds already exist.
"""
from __future__ import annotations

import argparse
import collections
import hashlib
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
DATA = ROOT / "dist/diagnostics/combo-studies"
SLOTS = ROOT / "仁王3武技槽位魔改"
YOKAI = ROOT / "仁王3妖怪技变身复活"
sys.path.insert(0, str(ROOT / "tools/release/combat"))
from action_options import PROFILES as BASELINES
sys.path.insert(0, str(SLOTS / "build_data"))
sys.path.insert(0, str(YOKAI / "re_crossgen_m4"))
import build_v3_archives as b
import extract_n2_v3_pack_on_deck as k300

SPEC = json.loads((SLOTS / "re_bugs/v3_patch_spec.json").read_text(
    encoding="utf-8-sig"))["weapons"]
N2_PATH = YOKAI / "re_nioh2_ref/archive_00.lnk"
N2_ENTRIES = {0: 290, 2: 291, 4: 292, 5: 294, 7: 296, 10: 299, 12: 301}
PROFILES = ("Universal_All16", "Standalone_FullSkates", "Combined_FullSkates", "FullSuite_YokaiV41")
OUT = DATA / "combo_windows.json"
EMPTY = 65535
SLOTS_BY_CODE = {
    int(wid): {int(t["action_code"], 16): int(c)
               for c, disp in item["dispatchers"].items() for t in disp["targets"]}
    for wid, item in SPEC.items()
}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def u16(r, offset=0):
    return struct.unpack_from("<H", r, offset)[0]


def s16(r, offset=0):
    return struct.unpack_from("<h", r, offset)[0]


def u32(r, offset=0):
    return struct.unpack_from("<I", r, offset)[0]


def win(r, offset=12):
    return struct.unpack_from("<hh", r, offset)


def sha(data):
    return hashlib.sha256(data).hexdigest()


class Actions:
    """Decode only state, hitbox and outgoing transition records."""
    def __init__(self, data, n2=False):
        self.n2 = n2
        if n2:
            check(u32(data) == 7, "unexpected N2 section count")
            a, h, hits, rules, *_ = [data[off:off+length] for off, length in
                                     struct.iter_unpack("<II", data[4:4+7*8])]
            n, size, nh, sh, nr, _, sr = struct.unpack_from("<7H", a, 4)
            check(size == 176 and sr == 64, "unexpected N2 record size")
            self.headers = [h[j*size:(j+1)*size] for j in range(n)]
            self.rules = [rules[j*sr:(j+1)*sr] for j in range(nr)]
            self.links, refs = [], []
            pos = (0x30 + n*2 + 15) & ~15
            for length in struct.unpack_from(f"<{n}H", a, 0x30):
                end = pos + length
                for target in (refs, self.links):
                    count = u16(a, pos) if pos < end else 0
                    target.append(struct.unpack_from(f"<{count}H", a, pos+2) if count else ())
                    pos += 2*(count+1)
                pos = end
        else:
            f = b.a01_a03_codec.WeaponActionFile(data)
            self.headers, self.rules = f.sec1_records, f.sec3_records
            self.links = [st.lists[1] for st in f.states]
            refs = [st.lists[0] for st in f.states]
            hits, sh = f.raw_sections[2], f.sz_sec2
        self.hit = [tuple((u16(hits, sh*t+8), u16(hits, sh*t+12)) for t in rr) for rr in refs]
        self.motion = [struct.unpack_from("<i", h, 32)[0] for h in self.headers]
        self.action = [u16(h, 12) for h in self.headers]
        self.index = {c: i for i, c in enumerate(self.action)}

    def rows(self, i):
        for j in self.links[i]:
            yield j, self.rules[j]

    def base(self, key):
        # N2/N3 standing light and heavy roots. Continue through same-button
        # and automatic edges. Exclude sheath, dash, dodge and skill entry.
        start = self.index[((0xBBF, 0xBC0) if self.n2 else (0x27C, 0x27F))[key]]
        seen, todo = set(), [start]
        while todo:
            i = todo.pop()
            if i in seen:
                continue
            seen.add(i)
            for _, r in self.rows(i):
                if self.n2:
                    code, mode, button, skill = u16(r, 20), r[10], r[11], u16(r, 44)
                else:
                    code, mode, button, skill = u16(r), r[25], u16(r, 16), u16(r, 60)
                j = self.index.get(code)
                if j is None or skill != EMPTY or mode == 255:
                    continue
                m = self.motion[j]
                if (2000 <= m < 5000 and m % 1000 // 100 == (1, 3)[key]
                        and (i == start or button in (key, 255 if self.n2 else EMPTY))):
                    todo.append(j)
        return sorted(seen - {start})

    def gates(self, i):
        return win(self.headers[i], 0x24 if self.n2 else 0xE8)

    def frames(self, i, r):
        if self.n2:
            return win(r, 32)
        h = self.headers[i]
        offsets = (0x100, 0x24, 0x102, 0xE8, 0xEA, 0x26, 0xEE)
        return tuple(s16(h, offsets[-100-f]) if -106 <= f <= -100 else f for f in win(r))

    def bounce(self):
        return [i for i, m in enumerate(self.motion) if m in (1072, 1073)]

    def bounce_exit(self, i):
        follow = set()
        for _, r in self.rows(i):
            if self.n2:
                code, mode, button = u16(r, 20), r[10], r[11]
            else:
                code, mode, button = u16(r), r[25], u16(r, 16)
            j = self.index.get(code)
            if j is not None and 2000 <= self.motion[j] < 5000 and mode == 2 and button in (0, 1):
                follow.add(j)
        return sorted(follow)


def n2_routes(f, i, key):
    # The skill-specific entry contains a skill id at +2C. A plain next
    # attack uses FFFF there and must not become the timing donor.
    rules = [(j, r) for j, r in f.rows(i) if r[11] == 1-key and r[12] == 1
             and u16(r, 44) != EMPTY and r[10] in (0, 2)]
    skills = {u16(r, 44) for j, r in rules if r[10] == 2}
    return [dict(index=j, phase=r[10], window=win(r, 32), skill=u16(r, 44),
                 target=u16(r, 20), conditions=[x for x in struct.unpack_from("<5H", r) if x != EMPTY])
            for j, r in rules if u16(r, 44) in skills]


def n3_routes(f, i, wid, slot):
    return [dict(index=j, phase=r[25], window=f.frames(i, r), raw_window=win(r),
                 target=u16(r), button=u16(r, 16), mode=r[22], skill=u32(r, 60),
                 conditions=[x for x in b.sec3_get_conds(r) if x[0] != EMPTY],
                 sha256=sha(r))
            for j, r in f.rows(i) if SLOTS_BY_CODE[wid].get(u16(r)) == slot and r[25] in (0, 2)]


def compare(wid, f, old, sample, candidates, skips):
    entry = SPEC[str(wid)]["archive_01_entry"]
    for key in (0, 1):
        ids2, ids3 = old.base(key), f.base(key)
        check(len(ids2) == len(ids3), f"chain count changed for w{wid}, key {key}")
        for i2, i3 in zip(ids2, ids3, strict=True):
            slot = key+5
            motion = f.motion[i3]
            check(motion == old.motion[i2], f"motion order changed for w{wid} s{i3}")
            row = dict(wid=wid, weapon=SPEC[str(wid)]["zh"], state=i3, action=f.action[i3],
                       motion=motion, slot=slot, n3_entry=entry, n2_entry=N2_ENTRIES[wid],
                       n2_state=i2, n2_action=old.action[i2])
            n2 = n2_routes(old, i2, key)
            n3 = n3_routes(f, i3, wid, slot)
            if not f.hit[i3] or f.hit[i3] != old.hit[i2]:
                skips.append(dict(**row, reason="different_hitbox_timing"))
                continue
            if not n2:
                skips.append(dict(**row, reason="no_n2_counterkey_skill_buffer"))
                continue
            relevant = [r for r in n3 if r["skill"] == 0xFFFFFFFF]
            buffers = [r for r in relevant if r["phase"] == 2]
            direct = [r for r in relevant if r["phase"] == 0]
            starts = {r["window"] for r in buffers}
            ends = {r["window"] for r in direct}
            check(len(starts) == len(ends) == 1, f"ambiguous N3 window w{wid} s{i3}")
            (start, end), = starts
            (direct_start, tail), = ends
            check(0 <= start < end == direct_start <= tail, f"invalid N3 window w{wid} s{i3}")
            n2_start = min(r["window"][0] for r in n2 if r["phase"] == 2)
            tails = [r["window"][1] for r in n2 if r["phase"] == 0]
            check(tails, f"missing N2 direct rule w{wid} s{i2}")
            row.update(original_start=start, original_buffer_end=end,
                       original_direct_start=direct_start, original_direct_end=tail,
                       n2_earliest_start=n2_start, n2_rules=n2, n3_rules=buffers,
                       n3_direct=direct, n3_excluded=[r["index"] for r in n3 if r not in relevant],
                       hit_windows=f.hit[i3], n3_dodge_guard=f.gates(i3),
                       n2_dodge_guard=old.gates(i2))
            if 32767 in tails:
                row["tail"] = "conditional_or_unbounded"
            elif min(tails) > tail:
                row["tail"] = "n2_longer"
            elif max(tails) < tail:
                row["tail"] = "n3_longer"
            else:
                row["tail"] = "same_or_mixed"
            row["start"] = "same" if start == n2_start else "n2_earlier" if start > n2_start else "n3_earlier"
            sample.append(row)
            if n2_start < start:
                check(all(r["raw_window"] == (-100, -101) and r["button"] == 1-key
                          for r in buffers), f"custom buffer encountered w{wid} s{i3}")
                check(sorted(r["mode"] for r in buffers) == ([1, 26] if key == 0 else [1]),
                      f"unexpected input modes w{wid} s{i3}")
                check(all((0x5A3, slot, 0, 0) in r["conditions"] for r in buffers),
                      f"missing slot predicate w{wid} s{i3}")
                candidates.append(dict(**row, new_start=n2_start))


def recoil3(wid, f, old):
    result = []
    for i in f.bounce():
        h = f.headers[i]
        rows = [dict(index=j, target=u16(r), button=u16(r, 16), mode=r[22], phase=r[25],
                     window=win(r), priority=r[0x5A],
                     conditions=[t for t in b.sec3_get_conds(r) if t[0] != EMPTY])
                for j, r in f.rows(i) if u16(r, 16) in (0, 1, 2, 5) and r[25] != 255]
        expected = 0 if SPEC[str(wid)]["style"] == "Ninja" else 6
        check([(r["phase"], r["window"]) for r in rows if r["target"] == 0x6515]
              == [(2, (expected, 17)), (0, (18, 32767))], f"slot 21 drift w{wid} s{i}")
        check(f.gates(i) == (20, 20), f"dodge or guard gate changed w{wid} s{i}")
        first = next(n for n, r in enumerate(rows) if r["target"] == 0x6515)
        check(all(n < first for n, r in enumerate(rows)
                  if any(op == 0x5A3 and arg in (10, 15) and not neg
                         for op, arg, neg, _ in r["conditions"])), f"execution priority w{wid} s{i}")
        item = dict(wid=wid, state=i, motion=f.motion[i], action=f.action[i],
                    gates=f.gates(i), replay_block=bool(u32(h, 0x18) & (1 << 17)), rules=rows)
        if old is not None:
            i2, = [idx for idx in old.bounce() if old.motion[idx] == f.motion[i]]
            item.update(n2_entry=N2_ENTRIES[wid], n2_state=i2, n2_gates=old.gates(i2))
            check(old.gates(i2) == f.gates(i), f"bounce gate mismatch w{wid} s{i}")
            item["follow"] = []
            for t2, t3 in zip(old.bounce_exit(i2), f.bounce_exit(i), strict=True):
                check(old.gates(t2) == f.gates(t3), f"recovery gate mismatch w{wid} s{t3}")
                check(not any(SLOTS_BY_CODE[wid].get(u16(r)) in (5, 6) for _, r in f.rows(t3)),
                      f"recovery gained direct combo w{wid} s{t3}")
                item["follow"].append(dict(n2_state=t2, n3_state=t3, n2_gates=old.gates(t2),
                                           n3_gates=f.gates(t3)))
        result.append(item)
    return result


def recoil2(entry, f):
    return [dict(entry=entry, state=i, action=f.action[i], motion=f.motion[i], gates=f.gates(i),
                 rules=[dict(index=j, target=u16(r, 20), button=r[11], mode=r[12],
                             phase=r[10], window=win(r, 32), first_condition=u16(r), skill=u16(r, 44))
                        for j, r in f.rows(i) if r[11] in (0, 1, 2, 5) and r[10] != 255])
            for i in f.bounce()]


def read_profile(path):
    archive = path.read_bytes()
    toc = b.lfmb_tool.parse_lfmb_header_and_toc(archive)[3]
    files = {}
    for wid in range(16):
        rec = toc[SPEC[str(wid)]["archive_01_entry"]]
        data = b.lfmb_tool.decompress_lfmb_payload(
            archive[rec.offset:rec.offset+rec.comp_size], rec.uncomp_size, rec.is_compressed)
        files[wid] = Actions(data)
    return files, sha(archive)


def snapshot(files):
    return {(wid, i): [(j, sha(r), f.frames(i, r)) for j, r in f.rows(i)
                       if SLOTS_BY_CODE[wid].get(u16(r)) in (5, 6) and r[25] != 255]
            for wid, f in files.items() for i, mot in enumerate(f.motion) if mot >= 0
            and any(SLOTS_BY_CODE[wid].get(u16(r)) in (5, 6) and r[25] != 255 for _, r in f.rows(i))}


def check_candidates(files, candidates, name):
    """Check start and release frames. Production additionally makes the copy low priority."""
    count = 0
    for row in candidates:
        wid, i, slot = row["wid"], row["state"], row["slot"]
        f = files[wid]
        check(f.motion[i] == row["motion"] and f.action[i] == row["action"], f"{name} moved {wid}/{i}")
        current = [r for r in n3_routes(f, i, wid, slot) if r["skill"] == 0xFFFFFFFF]
        check([r for r in current if r["phase"] == 2] == row["n3_rules"]
              and [r for r in current if r["phase"] == 0] == row["n3_direct"],
              f"{name} route drift {wid}/{i}")
        for rr in row["n3_rules"]:
            src = f.rules[rr["index"]]
            test = bytearray(src)
            struct.pack_into("<h", test, 12, row["new_start"])
            check(f.frames(i, test) == (row["new_start"], row["original_buffer_end"]),
                  f"{name} wrong dry-run window {wid}/{i}")
            check(src[:12] == test[:12] and src[14:] == test[14:], "changed non-start bytes")
            count += 1
    return count


def guard_priority(n2, n3):
    """Compare katana step/roll input order with standing guard as a control."""
    hold = b"\x05\x00"
    attacks = (b"\x00\x01", b"\x01\x01")
    check(any(r[11:13] == hold and r[13:15] in attacks for _, r in n2.rows(28)),
          "N2 standing guard art missing")
    pairs = []
    for left, right, old_codes, new_codes in (
            (51, 52, (0xBC4, 0xBC8), (0x46B, 0x46F)),
            (178, 181, (0xBC4, 0xBC8), (0x46B, 0x46F)),
            (118, 120, (0xD5A, 0xFC0), (0x706, 0x70A))):
        before, after = list(n2.rows(left)), list(n3.rows(right))
        check(n2.motion[left] == n3.motion[right], "evasion motion")
        check(not any(r[11:13] == hold and r[13:15] in attacks for _, r in before),
              "unexpected N2 guard combination")
        arts = [idx for idx, (_, r) in enumerate(after) if (u16(r), u16(r, 16))
                in ((0x5CF, 0xD1), (0x6B0, 0xD2))]
        check(len(arts) == 4, "guard command pair")
        for key in range(2):
            old = [(r[10], win(r, 32)) for _, r in before if u16(r, 20) == old_codes[key]
                   and r[11:13] == attacks[key]]
            new = [(r[25], win(r)) for _, r in after if u16(r) == new_codes[key]
                   and u16(r, 16) == key and r[22] == 1]
            check(old and old == new, f"evade timing {left}/{right}/{key}")
            check(max(arts) < min(idx for idx, (_, r) in enumerate(after)
                                  if u16(r) == new_codes[key]), "N3 guard order")
            pairs.append(dict(n2_state=left, n3_state=right, key=key, windows=new,
                              earlier_guard_arts=arts))
    return pairs


def run():
    old = {}
    with N2_PATH.open("rb") as fp:
        toc = k300.read_k300_toc(fp)
        for entry in range(289, 302):
            old[entry] = Actions(k300.read_k300_entry(fp, toc[entry]), n2=True)
    sample, candidates, skips, recoil, profiles = [], [], [], [], {}
    n2_recoil = [row for entry, f in old.items() for row in recoil2(entry, f)]
    vanilla, digest = read_profile(b.VANILLA_DIR / "archive_01.bin")
    base = snapshot(vanilla)
    for wid, entry in N2_ENTRIES.items():
        compare(wid, vanilla[wid], old[entry], sample, candidates, skips)
    for wid in set(vanilla) - set(N2_ENTRIES):
        f = vanilla[wid]
        for key in (0, 1):
            evidence = {(h.motion[i], h.hit[i]) for h in old.values() for i, m in enumerate(h.motion)
                        if 2000 <= m < 5000 and m % 1000 // 100 == (1, 3)[key]
                        and h.hit[i] and n2_routes(h, i, key)}
            for i in f.base(key):
                check((f.motion[i], f.hit[i]) not in evidence, f"review new cross-weapon match w{wid} s{i}")
    starts = collections.Counter(r["start"] for r in sample)
    tails = collections.Counter(r["tail"] for r in sample)
    check(len(sample) == 95 and len(candidates) == 23 and sum(len(r["n3_rules"]) for r in candidates) == 42,
          "unexpected sample or candidate count")
    profiles["vanilla"] = dict(sha256=digest, states=len(base), dry_run_refs=check_candidates(
        vanilla, candidates, "vanilla"))
    for name in PROFILES:
        files, digest = read_profile(BASELINES[name] / "archive_01.bin")
        current = snapshot(files)
        changed = [(wid, i) for wid, i in sorted(base.keys() | current.keys())
                   if base.get((wid, i)) != current.get((wid, i))]
        profiles[name] = dict(sha256=digest, states=len(current), differences_from_vanilla=changed,
                              dry_run_refs=check_candidates(files, candidates, name))
        if name == "FullSuite_YokaiV41":
            for wid, f in files.items():
                recoil.extend(recoil3(wid, f, old.get(N2_ENTRIES.get(wid))))
    follow = sum(len(r.get("follow", ())) for r in recoil)
    check(len(recoil) == 31 and follow == 44, "unexpected recoil comparison count")
    return dict(
        scope="3.1.4 standing X-Y/Y-X. All frame numbers are action frames, not wall time.",
        n2_sha256=sha(N2_PATH.read_bytes()),
        summary=dict(comparable=len(sample), starts=starts, direct_tail=tails, changed=len(candidates),
                     xy=sum(r["slot"] == 5 for r in candidates), yx=sum(r["slot"] == 6 for r in candidates),
                     recoil_states=len(recoil), paired_recovered_states=follow),
        profiles=profiles, patch_candidates=candidates, comparable=sample, exclusions=skips,
        guard_priority=guard_priority(old[290], vanilla[0]),
        n3_recoil=recoil, n2_recoil=n2_recoil)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare against existing JSON without writing")
    args = parser.parse_args()
    report = run()
    output = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.check:
        check(OUT.read_text(encoding="utf-8") == output, "comparison output differs")
    else:
        OUT.parent.mkdir(exist_ok=True, parents=True)
        OUT.write_text(output, encoding="utf-8", newline="\n")
    print(json.dumps(report["summary"], ensure_ascii=False))
    for name, result in report["profiles"].items():
        print(name, result["states"], result["dry_run_refs"], result.get("differences_from_vanilla", []))

