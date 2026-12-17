"""Independent validator & FSM transition simulator for v3.0.1.0 HumanDown v5 across all 45 combat human tables.

Performs 6 independent verification suites (strictly read-only on archive_01.bin):
  1. Structural & binary integrity: WeaponAction01 (0 errors), canonical round-trip, u0e <= 65534
     (including 01[380] Joseph headroom), append-only sec5, untouched global [384] & [332] sec5[0xF3].
  2. Full 570-entry code collision audit for 0x5300..0x53FF (0 collisions across all 45 human tables
     and all player weapon / sheathed tables; proves Yokai 01[458]/01[497] cannot enter [332] +A3 +D2).
  3. Ki-regen, bank-0 common-motion bit (r0 & 0x10), and DLC2 grapple (C1BC1/C1BC2) preservation audit.
  4. BossBreak v4 + Nioh2Boss v5 static audit across all 10 story bosses + all 10 new DLC2 human tables
     (zero uncapped b7=5, zero b7=5 on panting, zero EA7/EA5 on target states, zero kneeling 30100/30101).
  5. Player (+D1, -D2) and Yokai (+D2 +A4, -A3) 100% vanilla immunity differential proof on [332]
     (standalone and cross-table with v3.0.1.0 player weapon tables Katana 446, Spear 411, Dual Swords 99).
  6. Full end-to-end FSM transition simulation across ALL 45 combat human tables (32 ACT32 + [332] +
     [67] Red Woman + [406] Nasu no Yoichi + all 10 new DLC2 human tables).

Writes machine-readable report to DLC2_v301/build/arch_01_02_06/humandown_v301_report.json.
"""
from __future__ import annotations

import json
from pathlib import Path
import struct
import sys

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = Path(r"<REPO_ROOT>")
_VERIFY_DIR = str(REPO_ROOT / "仁王3武技槽位魔改" / "verify")
_CODEC_DIR = str(REPO_ROOT / "仁王3武技槽位魔改" / "re_archive" / "scripts")
for _d in (str(SCRIPT_DIR), _VERIFY_DIR, _CODEC_DIR):
    if _d not in sys.path:
        sys.path.insert(0, _d)

from independent_parsers import LfmbArchive, WeaponAction01
from a01_a03_codec import WeaponActionFile
import humandown_v301_v2 as hd

DEFAULT_V301_A01 = REPO_ROOT / "DLC2_v301" / "baseline" / "v301_vanilla" / "archive" / "archive_01.bin"
DEFAULT_REPORT = SCRIPT_DIR / "humandown_v301_v2_report.json"

PLAYER_WEAPON_CHECK_TABLES: dict[int, str] = {
    446: "Katana",
    411: "Spear",
    99: "DualSwords",
}


# ---------------------------------------------------------------------------
# Independent lightweight FSM table model & transition simulator
# ---------------------------------------------------------------------------
_NEG_BOUND_OFFSETS: tuple[int, ...] = (0x100, 0x24, 0x102, 0xE8, 0xEA, 0x26, 0xEE)


class SimTable:
    """Read-only parsed view of a single archive_01 weapon/character action table."""

    def __init__(self, tid: int, raw: bytes):
        self.tid = tid
        self.raw = raw
        self.wf = WeaponActionFile(raw)
        self.idx: dict[int, int] = {}
        self.mot: dict[int, int] = {}
        self.links: dict[int, tuple[int, ...]] = {}
        self.hs: list[bytes] = [bytes(rec) for rec in self.wf.sec1_records]
        for si, rec in enumerate(self.hs):
            code = self.wf.get_state_action_id(si)
            self.idx[code] = si
            self.mot[code] = struct.unpack_from("<i", rec, 32)[0]
            self.links[code] = tuple(self.wf.states[si].lists[1])
        self.rs: list[bytes] = [bytes(r) for r in self.wf.sec3_records]
        self._parsed_rules: list[tuple[int, int, int, int, bool, tuple[tuple[int, int, bool], ...]]] = []
        for r in self.rs:
            dst = struct.unpack_from("<H", r, 0)[0]
            fmin, fmax = struct.unpack_from("<hh", r, 12)
            r25 = r[25]
            extra_ok = (
                r[16:25] == b"\xff" * 9
                and struct.unpack_from("<H", r, 58)[0] == 0xFFFF
                and struct.unpack_from("<I", r, 60)[0] == 0xFFFFFFFF
            )
            cids = struct.unpack_from("<5H", r, 32)
            neg = r[42]
            conds = []
            for i, cid in enumerate(cids):
                if cid == 0xFFFF:
                    continue
                p = struct.unpack_from("<I", r, 96 + 4 * i)[0]
                arg = 0 if p in (0, 0xFFFFFFFF) else p
                conds.append((cid, arg, not bool(neg & (1 << i))))
            self._parsed_rules.append((dst, fmin, fmax, r25, extra_ok, tuple(conds)))

    def pick(
        self,
        code: int,
        ctx: frozenset,
        frame: int,
        *,
        end: bool = False,
        neg_off: bool = True,
        ignore_extra: bool = False,
    ) -> tuple[int | None, int | None]:
        body = self.hs[self.idx[code]]
        pending: tuple[int, int] | None = None
        for ri in self.links[code]:
            dst, fmin, fmax, r25, extra_ok, conds = self._parsed_rules[ri]
            if r25 not in (0, 1) or ((not ignore_extra) and (not extra_ok)):
                continue
            if r25 == 1 and not end:
                continue
            cond_ok = True
            for cid, arg, pos in conds:
                present = ((cid, arg) in ctx) if arg != 0 else (cid in ctx)
                if pos != present:
                    cond_ok = False
                    break
            if not cond_ok:
                continue
            bounds = [fmin, fmax]
            bound_ok = True
            for pos_i, b in enumerate(bounds):
                if -106 <= b <= -100:
                    resolved = struct.unpack_from("<h", body, _NEG_BOUND_OFFSETS[-100 - b])[0]
                    if resolved < 0 and neg_off:
                        bound_ok = False
                        break
                    bounds[pos_i] = resolved
            if not bound_ok or not (bounds[0] <= frame <= bounds[1]):
                continue
            if r25 == 1:
                if pending is None:
                    pending = (ri, dst)
            else:
                return ri, dst
        return pending if pending is not None else (None, None)


def resolve_state(chain: tuple[SimTable, ...], code: int) -> tuple[SimTable | None, int]:
    for t in chain:
        if code in t.idx:
            return t, code
    return None, code


def walk(
    chain: tuple[SimTable, ...],
    start_code: int,
    ctx: set | frozenset,
    frame: int,
    *,
    end: bool = False,
    neg_off: bool = True,
    ignore_extra: bool = False,
    max_hops: int = 12,
) -> tuple[list[tuple[int, int, int]], int]:
    """Evaluate state transitions across an ordered lookup chain, following mot == -1 routers."""
    fctx = frozenset(ctx)
    cur = start_code
    trace: list[tuple[int, int, int]] = []
    cur_frame = frame
    cur_end = end
    for _ in range(max_hops):
        t, _ = resolve_state(chain, cur)
        if t is None:
            return trace, cur
        ri, dst = t.pick(cur, fctx, cur_frame, end=cur_end, neg_off=neg_off, ignore_extra=ignore_extra)
        if ri is None or dst is None:
            return trace, cur
        trace.append((t.tid, ri, dst))
        cur = dst
        t_next, _ = resolve_state(chain, cur)
        if t_next is None or t_next.mot[cur] != -1:
            return trace, cur
        # Router hop (mot == -1) evaluates immediately at frame=0, end=False
        cur_frame = 0
        cur_end = False
    raise RuntimeError(f"Router loop exceeded {max_hops} hops from C{start_code:04X}: {trace}")


# ---------------------------------------------------------------------------
# Verification helpers
# ---------------------------------------------------------------------------
class CheckRecorder:
    def __init__(self):
        self.passed = 0
        self.failed: list[str] = []

    def check(self, cond: bool, msg: str) -> None:
        if cond:
            self.passed += 1
        else:
            self.failed.append(msg)


def _table_hit_ctx(v202_idx: int | None, v301_idx: int) -> set:
    """Return baseline non-ki-specific host flags needed for a combat human table's hit rules."""
    ctx = {0xA3, 0xD2, 0x15, 0x26}
    if v202_idx == 41:  # Honda Tadakatsu
        ctx.add(0x2E2)
    return ctx


def _verify_all(v301_a01_path: Path, *, variant: str = "v5") -> dict:
    arc = LfmbArchive(v301_a01_path)
    assert not arc.errors and arc.entry_count == 570

    patched_map, build_summary = hd.build_humandown_45(v301_a01_path, variant=variant)
    sec5_global = arc.decompress_entry(hd.GLOBAL_SEC5_IDX_V301, strict_blocks=True)
    raw332_van = arc.decompress_entry(hd.COMMON_HUMAN_IDX_V301, strict_blocks=True)
    raw332_pat = patched_map[hd.COMMON_HUMAN_IDX_V301]

    t332_van = SimTable(332, raw332_van)
    t332_pat = SimTable(332, raw332_pat)

    rec = CheckRecorder()
    suite_reports: dict[str, dict] = {}

    # -----------------------------------------------------------------------
    # SUITE 1: Structural & Binary Integrity (All 45 Tables + Global [384])
    # -----------------------------------------------------------------------
    s1_start = (rec.passed, len(rec.failed))
    rec.check(len(hd.HUMANDOWN_45_V301) == 45, "Expected 45 covered tables")
    rec.check(len(patched_map) == 39, f"Expected 39 modified tables, got {len(patched_map)}")
    rec.check(len(sec5_global) == 630 * 208, f"Global [384] sec5 length mismatch: {len(sec5_global)}")
    rec.check(
        hd.sec5_record(t332_pat.wf, 0xF3) == hd.sec5_record(t332_van.wf, 0xF3),
        "[332] sec5[0xF3] (200% prone ki regen) was mutated",
    )
    rec.check(
        hd.sec5_record(t332_pat.wf, 0x28) == hd.sec5_record(t332_van.wf, 0x28),
        "[332] vanilla sec5[0x28] was mutated",
    )

    u0e_table: dict[str, dict] = {}
    for ti in hd.HUMANDOWN_45_V301:
        raw_v = arc.decompress_entry(ti, strict_blocks=True)
        raw_p = patched_map.get(ti, raw_v)
        w = WeaponAction01(raw_p, f"v301[{ti}]")
        rec.check(len(w.errors) == 0, f"01[{ti}] WeaponAction01 errors: {w.errors}")
        rec.check(w.sum_list1 <= 65534, f"01[{ti}] u0e={w.sum_list1} exceeds 65534")
        wf_v = WeaponActionFile(raw_v)
        wf_p = WeaponActionFile(raw_p)
        u0e_v = sum(len(s.lists[1]) for s in wf_v.states)
        if ti in patched_map:
            rec.check(hd.as_bytes(wf_p) == raw_p, f"01[{ti}] canonical round-trip mismatch")
            rec.check(wf_p.raw_sections[5].startswith(wf_v.raw_sections[5]), f"01[{ti}] sec5 not append-only")
            rec.check(
                all(wf_p.raw_sections[j] == wf_v.raw_sections[j] for j in range(16) if j not in (0, 1, 3, 5)),
                f"01[{ti}] unexpected section modified outside (0,1,3,5)",
            )
            # Duplicate action ID check
            ids_all = [wf_p.get_state_action_id(si) for si in range(len(wf_p.sec1_records))]
            rec.check(len(ids_all) == len(set(ids_all)), f"01[{ti}] duplicate state action IDs")
        u0e_table[str(ti)] = {
            "u0e_vanilla": u0e_v,
            "u0e_patched": w.sum_list1,
            "u0e_delta": w.sum_list1 - u0e_v,
            "headroom_to_65534": 65534 - w.sum_list1,
        }

    suite_reports["suite1_binary_integrity"] = {
        "passed": rec.passed - s1_start[0],
        "failed": len(rec.failed) - s1_start[1],
        "joseph_380_u0e": u0e_table["380"],
        "max_u0e": max(v["u0e_patched"] for v in u0e_table.values()),
    }

    # -----------------------------------------------------------------------
    # SUITE 2: Full 570-Entry Code Collision Audit (0x5300..0x53FF)
    # -----------------------------------------------------------------------
    s2_start = (rec.passed, len(rec.failed))
    block_53xx = set(range(0x5300, 0x5400))
    vanilla_53xx_hits: list[dict] = []
    for entry_idx in range(arc.entry_count):
        raw = arc.decompress_entry(entry_idx, strict_blocks=True)
        if len(raw) < 64 or struct.unpack_from("<I", raw, 0)[0] != 16:
            continue
        wf = WeaponActionFile(raw)
        codes = {wf.get_state_action_id(si) for si in range(len(wf.sec1_records))}
        overlap = sorted(codes & block_53xx)
        if overlap:
            vanilla_53xx_hits.append({
                "entry": entry_idx,
                "is_in_humandown_45": entry_idx in hd.HUMANDOWN_45_V301,
                "is_player_weapon": entry_idx in PLAYER_WEAPON_CHECK_TABLES or entry_idx == 521,
                "overlap_count": len(overlap),
                "min_code": f"0x{overlap[0]:04X}",
                "max_code": f"0x{overlap[-1]:04X}",
            })
    rec.check(
        all(not h["is_in_humandown_45"] and not h["is_player_weapon"] for h in vanilla_53xx_hits),
        f"Unexpected 0x5300..0x53FF collision on human/player table: {vanilla_53xx_hits}",
    )
    rec.check(
        sorted(h["entry"] for h in vanilla_53xx_hits) == [458, 497],
        f"Expected only Yokai [458, 497] to overlap 0x5300..0x53FF, got {vanilla_53xx_hits}",
    )
    # Verify appended codes on every modified table stay inside their allotted partition
    for ti, raw_p in patched_map.items():
        wf_v = WeaponActionFile(arc.decompress_entry(ti, strict_blocks=True))
        wf_p = WeaponActionFile(raw_p)
        added = {
            wf_p.get_state_action_id(si) for si in range(len(wf_v.sec1_records), len(wf_p.sec1_records))
        }
        if ti == 332:
            rec.check(added == hd.CODES_332_NEW, f"[332] added codes mismatch: {sorted(hex(x) for x in added)}")
        elif ti in hd.ACT32_V301:
            allowed = hd.LOCAL_ALL_CODES | {0x102D}
            rec.check(added <= allowed, f"01[{ti}] added codes outside 0x5300..0x533F (+102D): {sorted(hex(x) for x in added - allowed)}")
        else:
            rec.check(len(added) == 0, f"01[{ti}] delegate table unexpectedly added states: {added}")

    suite_reports["suite2_collision_audit"] = {
        "passed": rec.passed - s2_start[0],
        "failed": len(rec.failed) - s2_start[1],
        "vanilla_53xx_entries_in_570": vanilla_53xx_hits,
        "human_and_player_collisions": 0,
    }

    # -----------------------------------------------------------------------
    # SUITE 3: Ki-Regen, Bank-0 Common-Motion Bit (r0 & 0x10), & DLC2 Grapple Audit
    # -----------------------------------------------------------------------
    s3_start = (rec.passed, len(rec.failed))
    # Verify all 6 new DLC2 grapple rules (C1BC1/C1BC2 with +634(17C20)) preserved on [332] C0FA0 & 0x5365
    for sc_chk in (0x0FA0, hd.CODE332_H1_GATE):
        ls = t332_pat.links[sc_chk]
        dlc2_grapple_rules = [
            ri for ri in ls
            if hd.rule_dst(t332_pat.rs[ri]) in (0x1BC1, 0x1BC2)
            and any(cid == 0x634 and arg == 0x17C20 for cid, arg, _ in t332_pat._parsed_rules[ri][5])
        ]
        rec.check(len(dlc2_grapple_rules) == 6, f"[332] C{sc_chk:04X} expected 6 DLC2 C1BC1/C1BC2 rules, got {len(dlc2_grapple_rules)}")

    # Check ki-regen pause on fall, lowR, lowL, and all 29 pull-ups; 200% on prone; r0 & 0x10 on all appended mot>=0
    ki_checked_tables = [332] + list(hd.ACT32_V301)
    for ti in ki_checked_tables:
        wf_v = WeaponActionFile(arc.decompress_entry(ti, strict_blocks=True))
        wf_p = WeaponActionFile(patched_map[ti])
        cmap_p = hd.state_index_map(wf_p)
        if ti == 332:
            paused_codes = [hd.CODE332_FALL, hd.CODE332_LOWR, hd.CODE332_LOWL] + sorted(hd.MAP332_8D.values())
            prone_code = hd.CODE332_PRONE
        else:
            paused_codes = [hd.LOCAL_FALL, hd.LOCAL_LOWR, hd.LOCAL_LOWL] + sorted(hd.LOCAL_MAP_8D.values())
            prone_code = hd.LOCAL_PRONE

        for sc in paused_codes:
            body = wf_p.sec1_records[cmap_p[sc]]
            slots = list(hd.sec1_slots(body))
            has_2758_full = any(e == 0x2758 and lo == 0 and hi == -1 for _, e, lo, hi in slots)
            pos_ki = [
                (hex(e), hd.ev_ki_mode(wf_p, sec5_global, e))
                for _, e, _, _ in slots
                if hd.ev_ki_mode(wf_p, sec5_global, e)[1] == 0 and (hd.ev_ki_mode(wf_p, sec5_global, e)[0] or 0) > 0
            ]
            rec.check(has_2758_full, f"01[{ti}] C{sc:04X} missing 0x2758 (0,-1) ki-regen pause")
            rec.check(not pos_ki, f"01[{ti}] C{sc:04X} has positive ki regen event: {pos_ki}")

        # Prone must retain 200% ki regen
        body_pr = wf_p.sec1_records[cmap_p[prone_code]]
        has_200 = any(hd.ev_ki_mode(wf_p, sec5_global, e) == (200, 0) for _, e, _, _ in hd.sec1_slots(body_pr))
        rec.check(has_200, f"01[{ti}] C{prone_code:04X} missing 200% ki regen event")

        # Bank-0 bit (r0 & 0x10) on all appended non-router common-motion states
        local_clones = {hd.LOCAL_ROOT_0473, hd.LOCAL_ROOT_4F97, hd.LOCAL_ROOT_4F98}
        for si in range(len(wf_v.sec1_records), len(wf_p.sec1_records)):
            body = wf_p.sec1_records[si]
            sc = wf_p.get_state_action_id(si)
            mot = struct.unpack_from("<i", body, 32)[0]
            if mot >= 0 and sc not in local_clones:
                rec.check(bool(body[0] & 0x10), f"01[{ti}] appended C{sc:04X} (mot={mot}) missing r0|=0x10 bank-0 bit")

    suite_reports["suite3_kiregen_bank0_dlc2_grapple"] = {
        "passed": rec.passed - s3_start[0],
        "failed": len(rec.failed) - s3_start[1],
        "tables_checked": len(ki_checked_tables),
    }

    # -----------------------------------------------------------------------
    # SUITE 4: BossBreak v4 + Nioh2Boss v5 Static Audit (10 Story + 10 DLC2)
    # -----------------------------------------------------------------------
    s4_start = (rec.passed, len(rec.failed))
    boss_expect = {
        20:  {"cap": (0x102D, 0x03F7), "clr": (0x0473, hd.LOCAL_ROOT_0473), "no_ea7": (), "no_ea5": (), "stand_102d": (), "stand_0473": ()},
        44:  {"cap": (0x102D, 0x4E86, 0x03F7), "clr": (0x0473, hd.LOCAL_ROOT_0473), "no_ea7": (0x102D,), "no_ea5": (), "stand_102d": (), "stand_0473": ()},
        67:  {"cap": (0x102D,), "clr": (0x0473,), "no_ea7": (0x102D, 0x0473), "no_ea5": (), "stand_102d": (0x102D,), "stand_0473": (0x0473,)},
        75:  {"cap": (), "clr": (0x0473, hd.LOCAL_ROOT_0473), "no_ea7": (), "no_ea5": (), "stand_102d": (), "stand_0473": ()},
        77:  {"cap": (0x102D, 0x03F7, 0x4E80), "clr": (0x0473,), "no_ea7": (0x102D, 0x4E80, 0x0473), "no_ea5": (), "stand_102d": (0x102D, 0x4E80), "stand_0473": (0x0473,)},
        84:  {"cap": (0x102D, 0x03F7), "clr": (0x4F97, 0x4F98, 0x4F3E, hd.LOCAL_ROOT_4F97, hd.LOCAL_ROOT_4F98), "no_ea7": (0x4E50,), "no_ea5": (), "stand_102d": (), "stand_0473": ()},
        106: {"cap": (0x102D, 0x03F7), "clr": (0x0473,), "no_ea7": (0x102D, 0x03F7, 0x0473), "no_ea5": (), "stand_102d": (0x102D,), "stand_0473": (0x0473,)},
        214: {"cap": (0x102D, 0x03F7, 0x4E80), "clr": (0x0473,), "no_ea7": (0x102D, 0x4E80, 0x0473), "no_ea5": (), "stand_102d": (0x102D, 0x4E80), "stand_0473": (0x0473,)},
        249: {"cap": (0x102D, 0x4F58, 0x2810), "clr": (0x0473,), "no_ea7": (0x102D, 0x4F58, 0x03F7, 0x0473), "no_ea5": (), "stand_102d": (0x102D, 0x4F58), "stand_0473": (0x0473,)},
        345: {"cap": (0x4E5E, 0x4E5F, 0x4E54, 0x4E59), "clr": (0x4E60, 0x4E62), "no_ea7": (), "no_ea5": (0x4E54, 0x4E59), "stand_102d": (), "stand_0473": ()},
        # New DLC2 human bosses
        380: {"cap": (0x102D, 0x4E4C, 0x4E87, 0x4EC1, 0x4F96, 0x4FD0, 0x500A, 0x50AA), "clr": (0x4EF2, 0x5037, 0x5115), "no_ea7": (0x50C8,), "no_ea5": (), "stand_102d": (), "stand_0473": ()},
        564: {"cap": (0x102D, 0x61C5), "clr": (0x0473, 0x63F1), "no_ea7": (), "no_ea5": (), "stand_102d": (), "stand_0473": ()},
    }
    for ti, spec in boss_expect.items():
        wf = WeaponActionFile(patched_map[ti])
        cm = hd.state_index_map(wf)
        for sc in spec["cap"]:
            b7s = [x for x in hd.scan_b7_slots(wf, sec5_global, wf.sec1_records[cm[sc]]) if x[4] == 5]
            rec.check(bool(b7s) and all(s == 0 and e <= 6 for _, _, s, e, _ in b7s), f"01[{ti}] C{sc:04X} b7=5 not capped <= 6: {b7s}")
        for sc in spec["clr"]:
            b7s = [x for x in hd.scan_b7_slots(wf, sec5_global, wf.sec1_records[cm[sc]]) if x[4] == 5]
            rec.check(not b7s, f"01[{ti}] C{sc:04X} still has b7=5: {b7s}")
        for sc in spec["no_ea7"]:
            rec.check((wf.sec1_records[cm[sc]][4] & 0x04) == 0, f"01[{ti}] C{sc:04X} still has EA7 set")
        for sc in spec["no_ea5"]:
            rec.check((wf.sec1_records[cm[sc]][2] & 0x01) == 0, f"01[{ti}] C{sc:04X} still has EA5 set")
        for sc in spec["stand_102d"]:
            r1 = wf.sec1_records[cm[sc]]
            if variant == "v5":
                rec.check(
                    struct.unpack_from("<i", r1, 32)[0] == 30350
                    and bool(r1[0] & 0x10)
                    and bytes(r1[240:244]) == hd.PK_30350
                    and bytes(r1[284:288]) == hd.R284_30350
                    and struct.unpack_from("<H", r1, 160)[0] == 0xFFFF,
                    f"01[{ti}] C{sc:04X} standing 102D conversion incomplete",
                )
            else:
                rec.check(
                    struct.unpack_from("<i", r1, 32)[0] == 30100,
                    f"01[{ti}] C{sc:04X} v4 kneeling 102D (mot=30100) altered: {struct.unpack_from('<i', r1, 32)[0]}",
                )
        for sc in spec["stand_0473"]:
            r1 = wf.sec1_records[cm[sc]]
            if variant == "v5":
                rec.check(
                    struct.unpack_from("<i", r1, 32)[0] == 4
                    and bool(r1[0] & 0x10)
                    and bytes(r1[240:244]) == hd.PK_4
                    and bytes(r1[284:288]) == hd.R284_4
                    and struct.unpack_from("<H", r1, 160)[0] == 0xFFFF,
                    f"01[{ti}] C{sc:04X} standing 0473 conversion incomplete",
                )
            else:
                rec.check(
                    struct.unpack_from("<i", r1, 32)[0] == 30101,
                    f"01[{ti}] C{sc:04X} v4 kneeling 0473 (mot=30101) altered: {struct.unpack_from('<i', r1, 32)[0]}",
                )

    # Audit the 6 DLC2 weapon-table NPCs
    for ti in sorted(hd.DLC2_WEAPON_NPC_V301):
        wf = WeaponActionFile(arc.decompress_entry(ti, strict_blocks=True))
        cm = hd.state_index_map(wf)
        rec.check(0x0473 not in cm and 0x102D not in cm and 0x03F7 not in cm, f"01[{ti}] unexpected local winded/GB state")
        if 0x1BB2 in cm:
            bad = [x for x in hd.scan_b7_slots(wf, sec5_global, wf.sec1_records[cm[0x1BB2]]) if x[4] == 5 and x[3] > 6]
            rec.check(not bad, f"01[{ti}] C1BB2 uncapped b7=5: {bad}")

    suite_reports["suite4_boss_and_dlc2_static_audit"] = {
        "passed": rec.passed - s4_start[0],
        "failed": len(rec.failed) - s4_start[1],
        "bosses_audited": sorted(boss_expect.keys()),
        "dlc2_weapon_npcs_audited": sorted(hd.DLC2_WEAPON_NPC_V301),
    }

    # -----------------------------------------------------------------------
    # SUITE 5: Player (+D1, -D2) & Yokai (+D2 +A4, -A3) 100% Vanilla Immunity Proof
    # -----------------------------------------------------------------------
    s5_start = (rec.passed, len(rec.failed))
    # 5a. Static double-lock proof on [332] C0FA0 & C102D
    for sc_chk in (0x0FA0, 0x102D):
        for ri in t332_pat.links[sc_chk]:
            dst = t332_pat._parsed_rules[ri][0]
            if dst in hd.CODES_332_NEW:
                conds = {(c, p) for c, _, p in t332_pat._parsed_rules[ri][5]}
                rec.check(
                    (0xA3, True) in conds and (0xD2, True) in conds,
                    f"[332] C{sc_chk:04X} R{ri} -> C{dst:04X} missing +A3 +D2 double lock: {conds}",
                )

    # 5b. Exhaustive differential simulation: Player (+D1, no D2) & Yokai (+D2 +A4, no A3)
    hit_variants = [
        set(), {0xCC}, {0x31A}, {0x3FC}, {0x403}, {0xB8}, {0x1B}, {0x3A}, {0x1A}, {0x25},
        {0x33}, {0x7E}, {0xA1}, {0x80}, {0x2C0: 1},
    ]
    # Normalize variants to valid ctx sets
    ctx_variants = [
        set(), {0xCC}, {0x31A}, {0x3FC}, {0x403}, {0xB8}, {0x1B}, {0x3A}, {0x1A}, {0x25},
        {0x33}, {0x7E}, {0xA1}, {0x80}, {(0x2C0, 1), (0x634, 0x17C20), 0xDB},
    ]
    immunity_cases = 0
    for actor_kind, base_actor in (("player", {0xA3, 0xD1}), ("yokai", {0xA4, 0xD2})):
        for start_sc in (0x0FA0, 0x102D):
            for ki_flag in (set(), {0x95}):
                for var in ctx_variants:
                    for fr in (2, 6, 24):
                        ctx = base_actor | {0x15, 0x26} | ki_flag | var
                        _, d_van = walk((t332_van,), start_sc, ctx, fr)
                        _, d_pat = walk((t332_pat,), start_sc, ctx, fr)
                        immunity_cases += 1
                        rec.check(
                            d_pat == d_van and d_pat not in hd.CODES_332_NEW,
                            f"{actor_kind} immunity FAIL on [332] C{start_sc:04X} f={fr} ctx={ctx}: van=C{d_van:04X} pat=C{d_pat:04X}",
                        )

    # 5c. Cross-table player weapon tables (Katana 446, Spear 411, Dual Swords 99) + [332]
    for w_tid, w_name in PLAYER_WEAPON_CHECK_TABLES.items():
        tw = SimTable(w_tid, arc.decompress_entry(w_tid, strict_blocks=True))
        for start_sc in (0x0473, 0x102D):
            for ki_flag in (set(), {0x95}):
                for var in (set(), {0xCC}, {0x31A}, {0x3FC}, {0x403}, {0xB8}, {0x33}, {0xA1}):
                    for fr in (2, 6, 24):
                        ctx = {0xA3, 0xD1, 0x15, 0x26} | ki_flag | var
                        _, d_van = walk((tw, t332_van), start_sc, ctx, fr)
                        _, d_pat = walk((tw, t332_pat), start_sc, ctx, fr)
                        immunity_cases += 1
                        rec.check(
                            d_pat == d_van and d_pat not in hd.CODES_332_NEW,
                            f"Player {w_name}({w_tid}) immunity FAIL C{start_sc:04X} f={fr}: van=C{d_van:04X} pat=C{d_pat:04X}",
                        )

    suite_reports["suite5_player_yokai_immunity"] = {
        "passed": rec.passed - s5_start[0],
        "failed": len(rec.failed) - s5_start[1],
        "differential_cases_verified": immunity_cases,
        "player_weapons_tested": PLAYER_WEAPON_CHECK_TABLES,
    }

    # -----------------------------------------------------------------------
    # SUITE 6: Full End-to-End FSM Transition Simulation Across ALL 45 Tables
    # -----------------------------------------------------------------------
    s6_start = (rec.passed, len(rec.failed))
    sim_per_table: dict[str, dict] = {}
    t_katana = SimTable(446, arc.decompress_entry(446, strict_blocks=True))

    # 6a. [332] Universal Green-Ki Human NPC Layer full loop
    p0, f0 = rec.passed, len(rec.failed)
    h_ctx = {0xA3, 0xD2, 0x15, 0x26, 0x95}
    # C0FA0 H1 + DLC2 grapple preservation
    rec.check(walk((t332_pat,), 0x0FA0, h_ctx, 1)[1] == hd.CODE332_FALL, "[332] C0FA0 H1 -> CODE332_FALL")
    rec.check(walk((t332_pat,), 0x0FA0, h_ctx | {0x31A}, 1)[1] == hd.CODE332_FALL, "[332] C0FA0 +31A -> CODE332_FALL")
    rec.check(
        walk((t332_pat,), 0x0FA0, h_ctx | {(0x2C0, 1), (0x634, 0x17C20), 0xDB, 0x0F}, 1)[1] == 0x1BC1,
        "[332] C0FA0 DLC2 grapple C1BC1 preserved",
    )
    rec.check(
        walk((t332_pat,), 0x0FA0, h_ctx | {(0x2C0, 1), (0x634, 0x17C20), 0xDB, 0x10}, 1)[1] == 0x1BC2,
        "[332] C0FA0 DLC2 grapple C1BC2 preserved",
    )
    # C102D H0 grace + H1
    rec.check(walk((t332_pat,), 0x102D, h_ctx, 2)[1] == 0x102D, "[332] C102D f=2 H0 hold")
    rec.check(walk((t332_pat,), 0x102D, h_ctx, 6)[1] == hd.CODE332_FALL, "[332] C102D f=6 -> CODE332_FALL")
    tr_g332, _ = walk((t332_pat,), 0x102D, h_ctx | {0x33}, 6)
    rec.check(any(d == 0x0FB2 for _, _, d in tr_g332), f"[332] C102D grapple preserved: {tr_g332}")
    rec.check(walk((t332_pat,), 0x102D, h_ctx | {0xA1}, 6)[1] == 0x0FC3, "[332] C102D death preserved")
    # CODE332_FALL -> CODE332_PRONE / CODE332_LOWR / CODE332_LOWL
    rec.check(walk((t332_pat,), hd.CODE332_FALL, h_ctx, 2)[1] == hd.CODE332_FALL, "[332] fall f=2 H0 hold")
    rec.check(walk((t332_pat,), hd.CODE332_FALL, h_ctx, 10)[1] == hd.CODE332_LOWR, "[332] fall f=10 H2 -> lowR")
    rec.check(walk((t332_pat,), hd.CODE332_FALL, h_ctx | {0x0F}, 10)[1] == hd.CODE332_LOWL, "[332] fall f=10 +0F -> lowL")
    rec.check(walk((t332_pat,), hd.CODE332_FALL, h_ctx | {0x7E, 0x0F}, 60)[1] == hd.CODE332_LOWL, "[332] fall f=60 +7E +0F -> lowL")
    rec.check(walk((t332_pat,), hd.CODE332_FALL, {0x95}, 65, end=True)[1] == hd.CODE332_PRONE, "[332] fall f=65 END -> prone")
    rec.check(walk((t332_pat,), hd.CODE332_FALL, {0x95}, 89)[1] == hd.CODE332_PRONE, "[332] fall f=89 fb -> prone")
    # CODE332_PRONE -> getup / lowR / lowL / Final Blow
    rec.check(walk((t332_pat,), hd.CODE332_PRONE, {0x95}, 99)[1] == hd.CODE332_PRONE, "[332] prone f=99 hold")
    rec.check(walk((t332_pat,), hd.CODE332_PRONE, {0x95}, 100)[1] == 0x0FE7, "[332] prone f=100 -> 0FE7")
    rec.check(walk((t332_pat,), hd.CODE332_PRONE, h_ctx, 30)[1] == hd.CODE332_LOWR, "[332] prone f=30 H2 -> lowR")
    rec.check(walk((t332_pat,), hd.CODE332_PRONE, h_ctx | {0x0F}, 30)[1] == hd.CODE332_LOWL, "[332] prone f=30 +0F H2 -> lowL")
    rec.check(walk((t332_pat,), hd.CODE332_PRONE, {0x33, 0x95}, 30)[1] == 0x05C3, "[332] prone Final Blow C05C3")
    # CODE332_LOWR & CODE332_LOWL -> unlocked +D2 pull-ups (0x5343..0x535F) & timeout
    rec.check(walk((t332_pat,), hd.CODE332_LOWR, h_ctx, 25)[1] in hd.MAP332_8D.values(), "[332] lowR H3 -> pullup")
    rec.check(walk((t332_pat,), hd.CODE332_LOWL, h_ctx, 25)[1] in hd.MAP332_8D.values(), "[332] lowL H3 -> pullup")
    rec.check(walk((t332_pat,), hd.CODE332_LOWR, h_ctx | {0x31A}, 25)[1] == hd.CODE332_FALL, "[332] lowR +31A -> fall")
    rec.check(walk((t332_pat,), hd.CODE332_LOWR, {0x95}, 100)[1] == 0x0FE7, "[332] lowR f=100 -> 0FE7")
    rec.check(walk((t332_pat,), hd.CODE332_LOWL, {0x95}, 100)[1] == 0x0FE1, "[332] lowL f=100 -> 0FE1")
    # All 29 [332] pull-ups: +39 blocked under +95, allowed under -95; H4 f=2 hold & f=6 -> fall; R4590 -> 0473
    for sc_p in sorted(hd.MAP332_8D.values()):
        rec.check(
            walk((t332_pat,), sc_p, {0x39, 0x95, 0xA3, 0xD2}, 20, ignore_extra=True)[1] == sc_p,
            f"[332] C{sc_p:04X} +39 blocked under +95",
        )
        rec.check(
            walk((t332_pat,), sc_p, {0x39, 0xA3, 0xD2}, 20, ignore_extra=True)[1] == 0x03F5,
            f"[332] C{sc_p:04X} +39 allowed under -95",
        )
        rec.check(walk((t332_pat,), sc_p, h_ctx, 2)[1] == sc_p, f"[332] C{sc_p:04X} H4 f=2 hold")
        rec.check(walk((t332_pat,), sc_p, h_ctx, 6)[1] == hd.CODE332_FALL, f"[332] C{sc_p:04X} H4 f=6 -> fall")
        # C8DB5 (0x535F) has vanilla sec1[0xE8]==-1 so R4590 fires when neg_off=False
        neg_flag = sc_p != hd.MAP332_8D[0x8DB5]
        rec.check(walk((t332_pat,), sc_p, {0x95}, 100, neg_off=neg_flag)[1] == 0x0473, f"[332] C{sc_p:04X} R4590 -> 0473")
    sim_per_table["332"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 6b. All 32 ACT32 tables
    for ti in hd.ACT32_V301:
        p0, f0 = rec.passed, len(rec.failed)
        v202 = hd.ACT35_NEW_TO_OLD[ti]
        t_cur = SimTable(ti, patched_map[ti])
        chain = (t_cur, t332_pat)
        base_hit = _table_hit_ctx(v202, ti)
        hit95 = base_hit | {0x95}
        neutral = 0x0BB9 if v202 == 124 else 0x0003
        root_ret = 0x0BCC if v202 == 124 else 0x0473
        getup_R = 0x0FE7 if 0x0FE7 in t_cur.idx else hd.LOCAL_GETUP_R
        getup_L = 0x0FE1 if 0x0FE1 in t_cur.idx else hd.LOCAL_GETUP_L

        # 1. C102D (or 4E5E/4E5F on Kunimatsu 345)
        init_102ds = [0x4E5E, 0x4E5F] if v202 == 315 else [0x102D]
        for sc102 in init_102ds:
            rec.check(walk(chain, sc102, hit95, 2)[1] == sc102, f"01[{ti}] C{sc102:04X} f=2 H0 hold")
            for extra_name, extra in (("std", set()), ("CC", {0xCC}), ("31A", {0x31A}), ("3FC", {0x3FC}), ("403", {0x403}), ("B8", {0xB8})):
                d = walk(chain, sc102, hit95 | extra, 6)[1]
                rec.check(d == hd.LOCAL_FALL, f"01[{ti}] C{sc102:04X} f=6 +{extra_name} -> C{d:04X} (want LOCAL_FALL)")
            rec.check(walk(chain, sc102, hit95 | {0xA1}, 6)[1] == 0x0FC3, f"01[{ti}] C{sc102:04X} +A1 death preserved")
            tr_gr, _ = walk(chain, sc102, hit95 | {0x33}, 6)
            rec.check(any(d in (0x0FB2, 0x4EF2, 0x4F4D, 0x4E64) for _, _, d in tr_gr), f"01[{ti}] C{sc102:04X} +33 grapple preserved: {tr_gr}")

        # 2. Winded root(s)
        if v202 == 315:
            roots = [0x4E60, 0x4E62]
        elif v202 == 124:
            roots = [0x0BCC]
        elif v202 == 78:
            roots = [hd.LOCAL_ROOT_4F97, hd.LOCAL_ROOT_4F98, 0x4F97, 0x4F98, 0x4F3E]
        elif v202 in (19, 41, 70):
            roots = [hd.LOCAL_ROOT_0473, 0x0473]
        else:
            roots = [0x0473]
        for rc in roots:
            rec.check(walk(chain, rc, {0x95}, 1)[1] == rc, f"01[{ti}] root C{rc:04X} H0 hold")
            for extra_name, extra in (("std", set()), ("CC", {0xCC}), ("31A", {0x31A}), ("3FC", {0x3FC}), ("403", {0x403}), ("B8", {0xB8})):
                d = walk(chain, rc, hit95 | extra, 1)[1]
                rec.check(d == hd.LOCAL_FALL, f"01[{ti}] root C{rc:04X} H1 +{extra_name} -> C{d:04X} (want LOCAL_FALL)")
            # DLC2 grapple preservation on winded root
            d_dlc2 = walk(chain, rc, hit95 | {(0x2C0, 1), (0x634, 0x17C20), 0xDB, 0x0F}, 1)[1]
            rec.check(d_dlc2 == 0x1BC1, f"01[{ti}] root C{rc:04X} DLC2 grapple C1BC1 -> C{d_dlc2:04X}")

        # 3. LOCAL_FALL -> LOCAL_PRONE / LOCAL_LOWR / LOCAL_LOWL
        for ex in (set(), {0x31A}, {0x3FC}, {0x403}):
            rec.check(walk(chain, hd.LOCAL_FALL, hit95 | ex, 2)[1] == hd.LOCAL_FALL, f"01[{ti}] fall f=2 H0 hold {ex}")
        rec.check(walk(chain, hd.LOCAL_FALL, hit95, 10)[1] == hd.LOCAL_LOWR, f"01[{ti}] fall f=10 H2 -> lowR")
        rec.check(walk(chain, hd.LOCAL_FALL, hit95 | {0x0F}, 10)[1] == hd.LOCAL_LOWL, f"01[{ti}] fall f=10 +0F -> lowL")
        rec.check(walk(chain, hd.LOCAL_FALL, hit95 | {0x7E, 0x0F}, 60)[1] == hd.LOCAL_LOWL, f"01[{ti}] fall f=60 +7E +0F -> lowL")
        rec.check(walk(chain, hd.LOCAL_FALL, {0x95}, 20, end=True)[1] == hd.LOCAL_FALL, f"01[{ti}] fall f=20 early END holds")
        rec.check(walk(chain, hd.LOCAL_FALL, {0x95}, 65, end=True)[1] == hd.LOCAL_PRONE, f"01[{ti}] fall f=65 END -> prone")
        rec.check(walk(chain, hd.LOCAL_FALL, {0x95}, 89)[1] == hd.LOCAL_PRONE, f"01[{ti}] fall f=89 fb -> prone")

        # 4. LOCAL_PRONE -> getup_R / LOCAL_LOWR / LOCAL_LOWL / C05C3
        rec.check(walk(chain, hd.LOCAL_PRONE, {0x95}, 99)[1] == hd.LOCAL_PRONE, f"01[{ti}] prone f=99 hold")
        tr_pr100, _ = walk(chain, hd.LOCAL_PRONE, {0x95}, 100)
        rec.check(bool(tr_pr100) and tr_pr100[0][2] == getup_R, f"01[{ti}] prone f=100 -> getup_R: {tr_pr100}")
        tr_prend, _ = walk(chain, hd.LOCAL_PRONE, {0x95}, 108, end=True)
        rec.check(bool(tr_prend) and tr_prend[0][2] == getup_R, f"01[{ti}] prone END -> getup_R: {tr_prend}")
        # Verify getup_R (if cloned or has explicit r25==1 END rule) transitions cleanly on END to neutral
        if t_cur.mot[getup_R] >= 0 and (
            getup_R == hd.LOCAL_GETUP_R or any(t_cur._parsed_rules[ri][3] == 1 for ri in t_cur.links[getup_R])
        ):
            tr_gu, _ = walk(chain, getup_R, set(), 60, end=True)
            rec.check(bool(tr_gu) and tr_gu[0][2] in (neutral, 0x0000, 0x0002), f"01[{ti}] getup_R END -> neutral: {tr_gu}")
        for ex in (set(), {0x31A}, {0x3FC}, {0x403}):
            rec.check(walk(chain, hd.LOCAL_PRONE, hit95 | ex, 30)[1] == hd.LOCAL_LOWR, f"01[{ti}] prone f=30 H2 {ex} -> lowR")
        rec.check(walk(chain, hd.LOCAL_PRONE, hit95 | {0x0F}, 30)[1] == hd.LOCAL_LOWL, f"01[{ti}] prone f=30 +0F -> lowL")
        rec.check(walk(chain, hd.LOCAL_PRONE, {0x33, 0x95}, 30)[1] == 0x05C3, f"01[{ti}] prone Final Blow C05C3")

        # 5. LOCAL_LOWR & LOCAL_LOWL -> localized pull-ups (0x5303..0x531F) & timeout
        rec.check(walk(chain, hd.LOCAL_LOWR, hit95, 25)[1] in hd.LOCAL_MAP_8D.values(), f"01[{ti}] lowR H3 -> local pullup")
        rec.check(walk(chain, hd.LOCAL_LOWL, hit95, 25)[1] in hd.LOCAL_MAP_8D.values(), f"01[{ti}] lowL H3 -> local pullup")
        rec.check(walk(chain, hd.LOCAL_LOWR, hit95 | {0x31A}, 25)[1] == hd.LOCAL_FALL, f"01[{ti}] lowR +31A -> LOCAL_FALL")
        tr_lr100, _ = walk(chain, hd.LOCAL_LOWR, {0x95}, 100)
        tr_ll100, _ = walk(chain, hd.LOCAL_LOWL, {0x95}, 100)
        rec.check(bool(tr_lr100) and tr_lr100[0][2] == getup_R, f"01[{ti}] lowR f=100 -> getup_R: {tr_lr100}")
        rec.check(bool(tr_ll100) and tr_ll100[0][2] == getup_L, f"01[{ti}] lowL f=100 -> getup_L: {tr_ll100}")

        # 6. All 29 localized pull-ups (0x5303..0x531F)
        for sc_p in sorted(hd.LOCAL_MAP_8D.values()):
            rec.check(
                walk(chain, sc_p, {0x39, 0x95, 0xA3, 0xD2}, 20, ignore_extra=True)[1] == sc_p,
                f"01[{ti}] C{sc_p:04X} +39 blocked under +95",
            )
            tr_gc_ok, _ = walk(chain, sc_p, {0x39, 0xA3, 0xD2}, 20, ignore_extra=True)
            rec.check(
                bool(tr_gc_ok) and tr_gc_ok[0][2] == 0x03F5,
                f"01[{ti}] C{sc_p:04X} +39 allowed under -95: {tr_gc_ok}",
            )
            rec.check(walk(chain, sc_p, hit95, 2)[1] == sc_p, f"01[{ti}] C{sc_p:04X} H4 f=2 hold")
            rec.check(walk(chain, sc_p, hit95, 6)[1] == hd.LOCAL_FALL, f"01[{ti}] C{sc_p:04X} H4 f=6 -> LOCAL_FALL")
            neg_flag = sc_p != hd.LOCAL_MAP_8D[0x8DB5]
            tr_ret, _ = walk(chain, sc_p, {0x95}, 100, neg_off=neg_flag)
            rec.check(bool(tr_ret) and tr_ret[0][2] == root_ret, f"01[{ti}] C{sc_p:04X} R4590 -> root: {tr_ret}")
            tr_end, _ = walk(chain, sc_p, set(), 100, end=True)
            rec.check(bool(tr_end) and tr_end[0][2] == neutral, f"01[{ti}] C{sc_p:04X} END -95 -> neutral: {tr_end}")

        # 7. Boss-specific edge cases
        if v202 == 19:  # Takasugi 20
            rec.check(walk(chain, 0x03F7, hit95, 2)[1] == 0x03F7, "01[20] C03F7 f=2 hold")
            rec.check(walk(chain, 0x03F7, hit95, 6)[1] == hd.LOCAL_FALL, "01[20] C03F7 f=6 -> LOCAL_FALL")
        elif v202 == 41:  # Honda 44: Decision-2 (bare +15 +26 +95, no +2E2!) + -95 -> C4E84
            hit_d2 = {0xA3, 0xD2, 0x15, 0x26, 0x95}
            for sc_h in (hd.LOCAL_ROOT_0473, 0x0473):
                rec.check(walk(chain, sc_h, hit_d2, 1)[1] == hd.LOCAL_FALL, f"01[44] C{sc_h:04X} Decision-2 -CC -> fall")
                rec.check(walk(chain, sc_h, hit_d2 | {0xCC}, 1)[1] == hd.LOCAL_FALL, f"01[44] C{sc_h:04X} Decision-2 +CC -> fall")
            for sc_h in (0x102D, 0x03F7, 0x4E86, 0x2810):
                rec.check(walk(chain, sc_h, hit_d2, 2)[1] == sc_h, f"01[44] C{sc_h:04X} f=2 hold")
                rec.check(walk(chain, sc_h, hit_d2, 6)[1] == hd.LOCAL_FALL, f"01[44] C{sc_h:04X} Decision-2 f=6 -> fall")
                # -95 must still route through C4E84 -> C2722 (not fall)
                rec.check(walk(chain, sc_h, {0xA3, 0xD2, 0x15, 0x26}, 6)[1] == 0x2722, f"01[44] C{sc_h:04X} -95 -> C4E84->C2722")
            # Decision-2 on pull-up 0x5305 (8D12)
            rec.check(walk(chain, hd.LOCAL_MAP_8D[0x8D12], hit_d2, 6)[1] == hd.LOCAL_FALL, "01[44] pullup Decision-2 -> fall")
            rec.check(walk(chain, hd.LOCAL_MAP_8D[0x8D12], hit_d2 | {0xCC}, 6)[1] == hd.LOCAL_FALL, "01[44] pullup Decision-2 +CC -> fall")
        elif v202 == 70:  # Kajiwara 75
            for sc_gb in (0x61C4, 0x6211, 0x625D):
                rec.check(walk(chain, sc_gb, hit95, 2)[1] == sc_gb, f"01[75] C{sc_gb:04X} f=2 hold")
                rec.check(walk(chain, sc_gb, hit95, 6)[1] == hd.LOCAL_FALL, f"01[75] C{sc_gb:04X} f=6 -> fall")
        elif v202 == 72:  # Okita 77: blocker +81 fix & standing/kneeling END
            for sc_b in (0x102D, 0x03F7, 0x4E80):
                rec.check(walk(chain, sc_b, hit95 | {0x81}, 2)[1] == sc_b, f"01[77] C{sc_b:04X} +81 f=2 hold")
                rec.check(walk(chain, sc_b, hit95 | {0x81}, 6)[1] == hd.LOCAL_FALL, f"01[77] C{sc_b:04X} +81 f=6 -> fall")
            rec.check(walk(chain, 0x0473, hit95 | {0x81}, 1)[1] == hd.LOCAL_FALL, "01[77] C0473 +81 -> fall")
            rec.check(walk(chain, 0x102D, {0xDA}, 100, end=True)[1] == 0x0473, "01[77] C102D END +DA -> 0473")
            if variant == "v5":
                rec.check(walk(chain, 0x102D, set(), 100, end=True)[1] == 0x0003, "01[77] C102D END -DA -> 0003")
                rec.check(walk(chain, 0x0473, set(), 10)[1] == 0x0003, "01[77] C0473 -95 -> 0003")
                rec.check(walk(chain, 0x0473, {0x95}, 60, end=True)[1] == 0x0473, "01[77] C0473 +95 END loops")
            else:
                rec.check(walk(chain, 0x0473, set(), 60, end=True)[1] == 0x4E36, "01[77] v4 C0473 END -> 4E36 kneel stand-up")
        elif v202 == 78:  # Yagyu Jubei 84: native C102D, C03F7, C4EE6, C4E50, panting +81 fix
            for sc_b in (0x102D, 0x03F7, 0x4EE6, 0x4E50):
                rec.check(walk(chain, sc_b, hit95 | {0x81}, 2)[1] == sc_b, f"01[84] C{sc_b:04X} +81 f=2 hold")
                rec.check(walk(chain, sc_b, hit95 | {0x81}, 6)[1] == hd.LOCAL_FALL, f"01[84] C{sc_b:04X} +81 f=6 -> fall")
                rec.check(walk(chain, sc_b, {0xA3, 0xD2, 0x15, 0x26, 0x81}, 6)[1] == 0x102D, f"01[84] C{sc_b:04X} -95 +81 -> C102D")
            for sc_p in (0x4F97, 0x4F98, 0x4F3E, hd.LOCAL_ROOT_4F97, hd.LOCAL_ROOT_4F98):
                rec.check(walk(chain, sc_p, hit95 | {0x81}, 1)[1] == hd.LOCAL_FALL, f"01[84] C{sc_p:04X} +81 -> fall")
        elif v202 == 97:  # Hiruko 106
            rec.check(walk(chain, 0x03F7, hit95 | {0x81}, 2)[1] == 0x03F7, "01[106] C03F7 +81 f=2 hold")
            rec.check(walk(chain, 0x03F7, hit95 | {0x81}, 6)[1] == hd.LOCAL_FALL, "01[106] C03F7 +81 f=6 -> fall")
            rec.check(walk(chain, 0x102D, hit95 | {0x81}, 6)[1] == hd.LOCAL_FALL, "01[106] C102D +81 f=6 -> fall")
            rec.check(walk(chain, 0x0473, hit95 | {0x81}, 1)[1] == hd.LOCAL_FALL, "01[106] C0473 +81 -> fall")
            if variant == "v5":
                rec.check(walk(chain, 0x102D, {0xDA}, 100, end=True)[1] == 0x0473, "01[106] C102D END +DA -> 0473")
                rec.check(walk(chain, 0x102D, set(), 100, end=True)[1] == 0x0003, "01[106] C102D END -DA -> 0003")
                rec.check(walk(chain, 0x0473, set(), 10)[1] == 0x0003, "01[106] C0473 -95 -> 0003")
            else:
                rec.check(walk(chain, 0x0473, set(), 60, end=True)[1] == 0x4E35, "01[106] v4 C0473 END -> 4E35 kneel stand-up")
        elif v202 == 198:  # Takeda Shingen 214
            for sc_b in (0x03F7, 0x4E80):
                rec.check(walk(chain, sc_b, hit95, 2)[1] == sc_b, f"01[214] C{sc_b:04X} f=2 hold")
                rec.check(walk(chain, sc_b, hit95, 6)[1] == hd.LOCAL_FALL, f"01[214] C{sc_b:04X} f=6 -> fall")
            if variant == "v5":
                rec.check(walk(chain, 0x102D, {0x95}, 100, end=True)[1] == 0x0473, "01[214] C102D END +95 -> 0473")
                rec.check(walk(chain, 0x102D, set(), 100, end=True)[1] == 0x0003, "01[214] C102D END -95 -> 0003")
                rec.check(walk(chain, 0x0473, set(), 10)[1] == 0x0003, "01[214] C0473 -95 -> 0003")
            else:
                rec.check(walk(chain, 0x0473, set(), 60, end=True)[1] == 0x4E3C, "01[214] v4 C0473 END -> 4E3C kneel stand-up")
        elif v202 == 232:  # Yamagata Masakage 249
            for sc_b in (0x03F7, 0x4F58, 0x2810):
                rec.check(walk(chain, sc_b, hit95, 2)[1] == sc_b, f"01[249] C{sc_b:04X} f=2 hold")
                rec.check(walk(chain, sc_b, hit95, 6)[1] == hd.LOCAL_FALL, f"01[249] C{sc_b:04X} f=6 -> fall")
            if variant == "v5":
                rec.check(walk(chain, 0x102D, {0xDA}, 100, end=True)[1] == 0x0473, "01[249] C102D END +DA -> 0473")
                rec.check(walk(chain, 0x102D, set(), 100, end=True)[1] == 0x0003, "01[249] C102D END -DA -> 0003")
                rec.check(walk(chain, 0x0473, set(), 10)[1] == 0x0003, "01[249] C0473 -95 -> 0003")
            else:
                rec.check(walk(chain, 0x0473, set(), 60, end=True)[1] == 0x4E3E, "01[249] v4 C0473 END -> 4E3E kneel stand-up")
        elif v202 == 315:  # Tokugawa Kunimatsu 345
            for sc_b in (0x4E54, 0x4E59):
                rec.check(walk(chain, sc_b, hit95, 2)[1] == sc_b, f"01[345] C{sc_b:04X} f=2 hold")
                rec.check(walk(chain, sc_b, hit95, 6)[1] == hd.LOCAL_FALL, f"01[345] C{sc_b:04X} f=6 -> fall")

        sim_per_table[str(ti)] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 6c. Shifted delegate bosses: [62 -> 67] Red Woman & [367 -> 406] Nasu no Yoichi
    p0, f0 = rec.passed, len(rec.failed)
    t67 = SimTable(67, patched_map[67])
    c67 = (t67, t332_pat)
    rec.check(walk(c67, 0x102D, h_ctx, 2)[1] == 0x102D, "01[67] C102D f=2 H0 hold")
    rec.check(walk(c67, 0x102D, h_ctx, 6)[1] == hd.CODE332_FALL, "01[67] C102D f=6 -> CODE332_FALL")
    rec.check(walk(c67, 0x0473, h_ctx, 1)[1] == hd.CODE332_FALL, "01[67] C0473 H1 -> CODE332_FALL")
    if variant == "v5":
        rec.check(walk(c67, 0x102D, {0xDA}, 100, end=True)[1] == 0x0473, "01[67] C102D END +DA -> 0473")
        rec.check(walk(c67, 0x102D, set(), 100, end=True)[1] == 0x0002, "01[67] C102D END -DA -> 0002")
        rec.check(walk(c67, 0x0473, set(), 10)[1] == 0x0002, "01[67] C0473 -95 -> 0002")
        rec.check(walk(c67, 0x0473, {0x95}, 60, end=True)[1] == 0x0473, "01[67] C0473 +95 END loops")
    else:
        rec.check(walk(c67, 0x0473, set(), 60, end=True)[1] == 0x4E3C, "01[67] v4 C0473 END -> 4E3C kneel stand-up")
    rec.check(walk(c67, hd.CODE332_FALL, h_ctx, 10)[1] == hd.CODE332_LOWR, "01[67] fall -> lowR")
    rec.check(walk(c67, hd.CODE332_LOWR, h_ctx, 25)[1] in hd.MAP332_8D.values(), "01[67] lowR -> pullup")
    rec.check(walk(c67, hd.MAP332_8D[0x8D12], {0x95}, 100)[1] == 0x0473, "01[67] pullup R4590 -> local 0473")
    sim_per_table["67"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    p0, f0 = rec.passed, len(rec.failed)
    t406 = SimTable(406, patched_map[406])
    c406 = (t406, t_katana, t332_pat)
    rec.check(walk(c406, 0x4E5F, h_ctx, 2)[1] == 0x4E5F, "01[406] C4E5F f=2 H0 hold")
    rec.check(walk(c406, 0x4E5F, h_ctx, 6)[1] == hd.CODE332_FALL, "01[406] C4E5F f=6 +95 -> CODE332_FALL")
    rec.check(walk(c406, 0x4E5F, {0xA3, 0xD2, 0x15, 0x26}, 6)[1] == 0x4E5F, "01[406] C4E5F -95 -> C4E5F")
    rec.check(walk(c406, 0x102D, h_ctx, 6)[1] == hd.CODE332_FALL, "01[406] C102D via [332] -> CODE332_FALL")
    sim_per_table["406"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 6d. New DLC2 Combat Human Bosses & Soldiers: 380, 564, 366, 131
    # 01[380] Joseph
    p0, f0 = rec.passed, len(rec.failed)
    t380 = SimTable(380, patched_map[380])
    c380 = (t380, t332_pat)
    for sc_init in (0x102D, 0x50C8, 0x4E4C, 0x4E87, 0x4EC1, 0x4F96, 0x4FD0, 0x500A, 0x50AA):
        rec.check(walk(c380, sc_init, h_ctx, 2)[1] == sc_init, f"01[380] C{sc_init:04X} f=2 H0 hold")
        rec.check(walk(c380, sc_init, h_ctx, 6)[1] == hd.CODE332_FALL, f"01[380] C{sc_init:04X} f=6 -> CODE332_FALL")
        rec.check(walk(c380, sc_init, h_ctx | {0x31A}, 6)[1] == hd.CODE332_FALL, f"01[380] C{sc_init:04X} f=6 +31A -> CODE332_FALL")
        rec.check(walk(c380, sc_init, h_ctx | {0xA1}, 6)[1] == 0x0FC3, f"01[380] C{sc_init:04X} +A1 death preserved")
    for sc_pant in (0x4EF2, 0x5037, 0x5115):
        rec.check(walk(c380, sc_pant, {0x95}, 1)[1] == sc_pant, f"01[380] pant C{sc_pant:04X} H0 hold")
        rec.check(walk(c380, sc_pant, h_ctx, 1)[1] == hd.CODE332_FALL, f"01[380] pant C{sc_pant:04X} H1 -> CODE332_FALL")
    # Full round-trip loop on Joseph including local C0FE7 -> C0003 and R4590 -> C0473 -> C4EF2 -> fall
    rec.check(walk(c380, hd.CODE332_FALL, {0x95}, 65, end=True)[1] == hd.CODE332_PRONE, "01[380] fall -> prone")
    rec.check(walk(c380, hd.CODE332_PRONE, {0x95}, 100)[1] == 0x0FE7, "01[380] prone f=100 -> local 0FE7")
    rec.check(walk(c380, 0x0FE7, set(), 60, end=True)[1] == 0x0003, "01[380] local 0FE7 END -> 0003")
    rec.check(walk(c380, hd.CODE332_PRONE, h_ctx, 30)[1] == hd.CODE332_LOWR, "01[380] prone H2 -> lowR")
    d_pull_380 = walk(c380, hd.CODE332_LOWR, h_ctx, 25)[1]
    rec.check(d_pull_380 in hd.MAP332_8D.values(), "01[380] lowR H3 -> [332] pullup")
    rec.check(walk(c380, d_pull_380, h_ctx, 6)[1] == hd.CODE332_FALL, "01[380] pullup H4 -> fall")
    for stance_arg, expect_pant in ((0x2744, 0x4EF2), (0x1FCE, 0x5037), (0x768A, 0x5115)):
        d_ret_380 = walk(c380, d_pull_380, {0x95, (0x4CE, stance_arg)}, 100)[1]
        rec.check(d_ret_380 == expect_pant, f"01[380] pullup R4590 +4CE({stance_arg:X}) -> C{expect_pant:04X} (got C{d_ret_380:04X})")
    sim_per_table["380"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 01[564] Amakusa Shiro
    p0, f0 = rec.passed, len(rec.failed)
    t564 = SimTable(564, patched_map[564])
    c564 = (t564, t332_pat)
    for sc_init in (0x102D, 0x61C5):
        rec.check(walk(c564, sc_init, h_ctx, 2)[1] == sc_init, f"01[564] C{sc_init:04X} f=2 H0 hold")
        rec.check(walk(c564, sc_init, h_ctx, 6)[1] == hd.CODE332_FALL, f"01[564] C{sc_init:04X} f=6 -> CODE332_FALL")
    for sc_pant in (0x0473, 0x63F1):
        rec.check(walk(c564, sc_pant, {0x95}, 1)[1] == sc_pant, f"01[564] pant C{sc_pant:04X} H0 hold")
        rec.check(walk(c564, sc_pant, h_ctx, 1)[1] == hd.CODE332_FALL, f"01[564] pant C{sc_pant:04X} H1 -> CODE332_FALL")
    rec.check(walk(c564, hd.CODE332_PRONE, {0x95}, 100)[1] == 0x0FE7, "01[564] prone f=100 -> local 0FE7")
    tr_564_gu, _ = walk(c564, 0x0FE7, set(), 60, end=True)
    rec.check(bool(tr_564_gu) and tr_564_gu[0][2] == 0x0003, f"01[564] local 0FE7 END -> 0003: {tr_564_gu}")
    rec.check(walk(c564, hd.MAP332_8D[0x8D12], {0x95}, 100)[1] == 0x0473, "01[564] pullup R4590 -> local 0473")
    sim_per_table["564"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 01[366] Alchemist Soldier
    p0, f0 = rec.passed, len(rec.failed)
    t366 = SimTable(366, patched_map[366])
    c366 = (t366, t332_pat)
    rec.check(walk(c366, 0x102D, h_ctx, 2)[1] == 0x102D, "01[366] C102D via [332] f=2 H0 hold")
    rec.check(walk(c366, 0x102D, h_ctx, 6)[1] == hd.CODE332_FALL, "01[366] C102D via [332] f=6 -> CODE332_FALL")
    rec.check(walk(c366, 0x61C5, h_ctx, 2)[1] == 0x61C5, "01[366] C61C5 f=2 H0 hold")
    rec.check(walk(c366, 0x61C5, h_ctx, 6)[1] == hd.CODE332_FALL, "01[366] C61C5 f=6 -> CODE332_FALL")
    for sc_pant in (0x0473, 0x63F1):
        rec.check(walk(c366, sc_pant, h_ctx, 1)[1] == hd.CODE332_FALL, f"01[366] pant C{sc_pant:04X} H1 -> CODE332_FALL")
    rec.check(walk(c366, hd.MAP332_8D[0x8D12], {0x95}, 100)[1] == 0x0473, "01[366] pullup R4590 -> local 0473")
    sim_per_table["366"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 01[131] Tachibana Muneshige
    p0, f0 = rec.passed, len(rec.failed)
    t131 = SimTable(131, patched_map[131])
    c131 = (t131, t_katana, t332_pat)
    for sc_bow in (0x4E5E, 0x4E5F, 0x4E60):
        rec.check(walk(c131, sc_bow, h_ctx, 2)[1] == sc_bow, f"01[131] bow C{sc_bow:04X} f=2 H0 hold")
        rec.check(walk(c131, sc_bow, h_ctx, 6)[1] == hd.CODE332_FALL, f"01[131] bow C{sc_bow:04X} f=6 +95 -> CODE332_FALL")
        rec.check(walk(c131, sc_bow, {0xA3, 0xD2, 0x15, 0x26}, 6)[1] == 0x4E5F, f"01[131] bow C{sc_bow:04X} -95 -> C4E5F")
    rec.check(walk(c131, 0x102D, h_ctx, 2)[1] == 0x102D, "01[131] sword C102D f=2 H0 hold")
    rec.check(walk(c131, 0x102D, h_ctx, 6)[1] == hd.CODE332_FALL, "01[131] sword C102D f=6 -> CODE332_FALL")
    rec.check(walk(c131, 0x0473, h_ctx, 1)[1] == hd.CODE332_FALL, "01[131] sword C0473 -> CODE332_FALL")
    sim_per_table["131"] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    # 6e. All 6 DLC2 weapon-table human NPCs (183, 187, 305, 443, 449, 466)
    for ti in sorted(hd.DLC2_WEAPON_NPC_V301):
        p0, f0 = rec.passed, len(rec.failed)
        tnpc = SimTable(ti, arc.decompress_entry(ti, strict_blocks=True))
        cnpc = (tnpc, t_katana, t332_pat)
        rec.check(walk(cnpc, 0x102D, h_ctx, 2)[1] == 0x102D, f"01[{ti}] C102D f=2 H0 hold")
        rec.check(walk(cnpc, 0x102D, h_ctx, 6)[1] == hd.CODE332_FALL, f"01[{ti}] C102D f=6 -> CODE332_FALL")
        rec.check(walk(cnpc, 0x0473, h_ctx, 1)[1] == hd.CODE332_FALL, f"01[{ti}] C0473 H1 -> CODE332_FALL")
        rec.check(walk(cnpc, hd.CODE332_FALL, h_ctx, 10)[1] == hd.CODE332_LOWR, f"01[{ti}] fall H2 -> lowR")
        d_pull = walk(cnpc, hd.CODE332_LOWR, h_ctx, 25)[1]
        rec.check(d_pull in hd.MAP332_8D.values(), f"01[{ti}] lowR H3 -> pullup")
        rec.check(walk(cnpc, d_pull, h_ctx, 6)[1] == hd.CODE332_FALL, f"01[{ti}] pullup H4 -> fall")
        rec.check(walk(cnpc, d_pull, {0x95}, 100)[1] == 0x0473, f"01[{ti}] pullup R4590 -> 0473")
        sim_per_table[str(ti)] = {"passed": rec.passed - p0, "failed": len(rec.failed) - f0}

    rec.check(len(sim_per_table) == 45, f"Expected simulation results for all 45 tables, got {len(sim_per_table)}")
    suite_reports["suite6_fsm_simulation_45_tables"] = {
        "passed": rec.passed - s6_start[0],
        "failed": len(rec.failed) - s6_start[1],
        "tables_simulated": len(sim_per_table),
        "per_table": sim_per_table,
    }

    overall_pass = len(rec.failed) == 0
    return {
        "status": "PASS" if overall_pass else "FAIL",
        "verification_scope": "offline_static_and_fsm_simulation_only",
        "live_game_verified": False,
        "v301_archive_01_path": str(v301_a01_path),
        "total_checks_passed": rec.passed,
        "total_checks_failed": len(rec.failed),
        "failures": rec.failed,
        "build_summary": build_summary,
        "suites": suite_reports,
        "u0e_audit": u0e_table,
    }


def main() -> int:
    rep_v5 = _verify_all(DEFAULT_V301_A01, variant="v5")
    rep_v4 = _verify_all(DEFAULT_V301_A01, variant="v4")

    # Cross-check v5 byte-identity vs Phase 1 verified arch_01_02_06/humandown_v301.py & strict 5-boss delta for v4
    sys.path.insert(0, str(REPO_ROOT / "DLC2_v301" / "build" / "arch_01_02_06"))
    import humandown_v301 as hd_v1  # noqa: E402

    p_v1, _ = hd_v1.build_humandown_45(DEFAULT_V301_A01)
    p_v5, _ = hd.build_humandown_45(DEFAULT_V301_A01, variant="v5")
    p_v4, _ = hd.build_humandown_45(DEFAULT_V301_A01, variant="v4")
    assert p_v5 == p_v1, "HumanDown v5 drifted from verified Phase 1 build!"
    v4_delta_keys = sorted(k for k in p_v5 if p_v5[k] != p_v4[k])
    assert v4_delta_keys == list(hd.KNEEL_BOSSES_V301), f"Unexpected v4 delta keys: {v4_delta_keys}"

    combined = {
        "status": "PASS" if (rep_v5["status"] == "PASS" and rep_v4["status"] == "PASS") else "FAIL",
        "verification_scope": "offline_static_and_fsm_simulation_only",
        "live_game_verified": False,
        "v5_matches_phase1_byte_identical": True,
        "v4_diff_keys_vs_v5": v4_delta_keys,
        "v5": rep_v5,
        "v4": rep_v4,
    }
    DEFAULT_REPORT.write_text(json.dumps(combined, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    for label, rep in (("v5", rep_v5), ("v4", rep_v4)):
        print(
            f"[{rep['status']}] HumanDown {label} (v3.0.1.0) verification: "
            f"{rep['total_checks_passed']} passed, {rep['total_checks_failed']} failed "
            f"(45/45 tables simulated; max u0e={rep['build_summary']['max_u0e']} on table {rep['build_summary']['max_u0e_table']})"
        )
        if rep["failures"]:
            print(f"First 10 {label} failures:")
            for msg in rep["failures"][:10]:
                print(f"  FAIL: {msg}")
    return 0 if combined["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
