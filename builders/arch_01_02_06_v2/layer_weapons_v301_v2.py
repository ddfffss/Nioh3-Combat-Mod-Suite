"""Modular v3.0.1.0 Weapon Bases (a0/a1 x off/balanced/full + katana_d12_a1_*) & Combat 4-Bit Op Extractor.

Strictly read-only on DLC2_v301/build/arch_01_02_06/, DLC2_v301/baseline/, and Wave11_next/.
Conforms 1:1 to DLC2_v301/manager_v2/composer/PATCH_FORMAT.md §3.3 (zero-pattern-matching ops
with negative local rule IDs -1, -2, ... resolved against base_n3).
"""
from __future__ import annotations

import copy
import json
from pathlib import Path
import struct
import sys

_ROOT = Path(r"<REPO_ROOT>")
_V1_DIR = str(_ROOT / "DLC2_v301/build/arch_01_02_06")
if _V1_DIR not in sys.path:
    sys.path.insert(0, _V1_DIR)

from common_v301 import (  # noqa: E402
    ROOT,
    SPLIT09_ARCHIVE_DIR,
    V202_VANILLA_A01,
    V301_A03_BUILT,
    V301_BASELINE_DIR,
    LfmbArchive,
    WeaponAction01,
    build_lfmo_v2_to_v3_map,
    codec,
    norm124,
    u16,
    u32,
)
import layer_weapons_v301 as lw1  # noqa: E402
import layer_katana_d12_v301 as lk1  # noqa: E402
import layer_yokai_burst_v301 as ly1  # noqa: E402

v3 = lw1.v3
slots = lw1.slots
dsm = lw1.dsm
ao = lw1.ao
SAMURAI_WIDS = lw1.SAMURAI_WIDS


# ---------------------------------------------------------------------------
# Katana D12 v2 helper: works cleanly on dash_skates = off, balanced, AND full
# ---------------------------------------------------------------------------
_ORIG_SHARED_RULE_MAP = lk1._build_v2_to_v3_shared_rule_map


def _build_v2_to_v3_shared_rule_map_v2(w_jf: WeaponAction01, w_v3: WeaponAction01) -> dict[int, int]:
    """Extend layer_katana_d12_v301._build_v2_to_v3_shared_rule_map to also match the global
    Hold-A Sprint rule (v2 R9371 -> 0x0870) when dash_skates_mode is 'off' or 'balanced'.
    """
    mapping = _ORIG_SHARED_RULE_MAP(w_jf, w_v3)
    if 9371 not in mapping:
        rc = [0] * w_v3.n_sec3
        for sl in w_v3.state_lists:
            for ri in sl[1]:
                rc[ri] += 1
        cands = [
            r.idx
            for r in w_v3.rules
            if rc[r.idx] >= 50
            and r.target_code == 0x0870
            and any(k == 0x0002 and m == 0x00 for k, m in r.inps)
            and any(c[0] == 0x05A4 and c[2] for c in r.conds)
            and any(c[0] == 0x0048 and not c[2] for c in r.conds)
        ]
        assert len(cands) == 1, f"Katana global Hold-A sprint rule match failed on dash_skates=off/bal: {cands}"
        mapping[9371] = cands[0]
    return mapping


def build_katana_d12_01_v2(raw446_base: bytes) -> tuple[bytes, dict]:
    """Run layer_katana_d12_v301.build_katana_d12_01 using _build_v2_to_v3_shared_rule_map_v2."""
    orig_fn = lk1._build_v2_to_v3_shared_rule_map
    try:
        lk1._build_v2_to_v3_shared_rule_map = _build_v2_to_v3_shared_rule_map_v2
        return lk1.build_katana_d12_01(raw446_base)
    finally:
        lk1._build_v2_to_v3_shared_rule_map = orig_fn


# ---------------------------------------------------------------------------
# Build all 9 weapon bases + 3 common307 combos
# ---------------------------------------------------------------------------
def build_all_weapon_bases_and_common307(
    v3_a01: LfmbArchive,
    v3_a02: LfmbArchive,
    m01: dict[int, int],
    m02: dict[int, int],
) -> tuple[dict[str, dict[int, bytes]], dict[str, bytes], dict[int, int], dict]:
    """Build:
      - weapon_bases: dict[base_id, dict[entry_idx, raw_bytes]] for all 9 base_ids:
          a0_off, a0_balanced, a0_full, a1_off, a1_balanced, a1_full (each 17 entries: 16 melee + 521)
          katana_d12_a1_off, katana_d12_a1_balanced, katana_d12_a1_full (each 1 entry: 446)
      - common307: dict['a1_y0'|'a0_y1'|'a1_y1', raw_bytes]
      - wid_to_v3_entry: dict[wid, entry_idx] (including ao.SHEATHED -> 521)
      - summary: build stats
    """
    v2_a01 = LfmbArchive(V202_VANILLA_A01)
    assert not v2_a01.errors

    # Load v3.0.1.0 rebuilt 03[351] (196B rows, 1191 vanilla + 112 Samurai stance unlocks)
    a03_arc = LfmbArchive(V301_A03_BUILT)
    raw351 = a03_arc.decompress_entry(351)
    cnt351 = u32(raw351, 4)
    assert raw351[:4] == b"\x00\x22\x04\x20" and len(raw351) == 8 + cnt351 * 196
    rows351 = [bytearray(raw351[8 + i * 196 : 8 + (i + 1) * 196]) for i in range(cnt351)]
    sid_to_row351 = {u32(rows351[i], 0x18): i for i in range(1191)}

    v3_spec_orig = json.loads((ROOT / "仁王3武技槽位魔改/re_bugs/v3_patch_spec.json").read_text("utf-8"))
    dash_spec = json.loads(dsm.DEFAULT_SPEC.read_text("utf-8"))
    dash_meta_by_v2 = {w["archive_01_idx"]: w for w in dash_spec["entries_17"]}

    remapped_spec = {"weapons": {}}
    all_v3_anchors: dict[tuple[int, int], int] = {}
    v2_spec_weapons = {int(k): w for k, w in v3_spec_orig["weapons"].items()}
    wid_to_v3_entry: dict[int, int] = {}

    for wid in sorted(v2_spec_weapons):
        w_v2 = v2_spec_weapons[wid]
        v2_ent = w_v2["archive_01_entry"]
        v3_ent = m01[v2_ent]
        wid_to_v3_entry[wid] = v3_ent
        w2_p = WeaponAction01(v2_a01.decompress_entry(v2_ent), f"v2_w{wid}")
        w3_p = WeaponAction01(v3_a01.decompress_entry(v3_ent), f"v3_w{wid}")
        w_v3, anchors = lw1._remap_v3_weapon_spec(wid, w_v2, w2_p, w3_p, sid_to_row351)
        w_v3["archive_01_entry"] = v3_ent
        remapped_spec["weapons"][str(wid)] = w_v3
        all_v3_anchors.update(anchors)

    v3_sheathed_idx = m01[472]  # 521
    v3_common_idx = m01[282]    # 307
    assert v3_sheathed_idx == 521 and v3_common_idx == 307
    wid_to_v3_entry[ao.SHEATHED] = v3_sheathed_idx

    class _RowWrap:
        def __init__(self, recs):
            self.records = recs

    plan = v3.build_profile_plan(
        "v3.0_Universal_All16",
        remapped_spec,
        _RowWrap(rows351),
        v2_diff={},
        sg_cross_stance=False,
        include_unreleased=False,
    )

    # Precompute Step 1 (v3.0_Universal_All16) once for all active_slots=1 bases
    u16_by_wid: dict[int, bytes] = {}
    orig_anchors = v3.SPECIAL_INSERT_ANCHORS
    try:
        v3.SPECIAL_INSERT_ANCHORS = all_v3_anchors
        for wid in sorted(v2_spec_weapons):
            w_v3 = remapped_spec["weapons"][str(wid)]
            raw_van = v3_a01.decompress_entry(w_v3["archive_01_entry"])
            b_u, _ = v3.patch_weapon_archive_01(wid, w_v3, plan["weapons"][wid], raw_van, sg_cross_stance=False)
            u16_by_wid[wid] = b_u
    finally:
        v3.SPECIAL_INSERT_ANCHORS = orig_anchors

    weapon_bases: dict[str, dict[int, bytes]] = {}
    summary: dict = {"weapon_bases": {}, "common307": {}}

    # ---- 6 standard bases: active_slots in (0, 1) x dash in ('off', 'balanced', 'full') ----
    for active in (0, 1):
        for dash_mode, tier_name in (("off", None), ("balanced", "Balanced"), ("full", "FullSkates")):
            base_id = f"a{active}_{dash_mode}"
            cur_by_wid: dict[int, bytes] = {}
            for wid in sorted(v2_spec_weapons):
                v3_ent = wid_to_v3_entry[wid]
                cur = u16_by_wid[wid] if active else v3_a01.decompress_entry(v3_ent)
                if tier_name is not None:
                    v2_ent = v2_spec_weapons[wid]["archive_01_entry"]
                    cur, _ = lw1._patch_dash_skates_v301(
                        cur, dash_meta_by_v2[v2_ent], dash_spec["tiers"][tier_name], is_katana=(wid == 0)
                    )
                cur_by_wid[wid] = cur

            b_sh = v3_a01.decompress_entry(v3_sheathed_idx)
            if tier_name is not None:
                b_sh, _ = lw1._patch_dash_skates_v301(
                    b_sh, dash_meta_by_v2[472], dash_spec["tiers"][tier_name], is_katana=False
                )

            if active:
                templates = lw1._resolve_active_slots_donors(v2_a01, v2_spec_weapons, cur_by_wid)
                for wid in sorted(v2_spec_weapons):
                    w_v3 = remapped_spec["weapons"][str(wid)]
                    cur_by_wid[wid], _ = slots.Routes(cur_by_wid[wid], w_v3, rows351).build(templates)
                b_sh = slots.recovery_callers(b_sh)

            entry_map = {wid_to_v3_entry[wid]: cur_by_wid[wid] for wid in sorted(v2_spec_weapons)}
            entry_map[v3_sheathed_idx] = b_sh

            # Validate every table immediately
            max_u0e = (0, 0)
            for idx, raw in entry_map.items():
                wa = WeaponAction01(raw, f"{base_id}[{idx}]")
                assert not wa.errors and wa.sum_list1 <= 65534, (base_id, idx, wa.errors[:3], wa.sum_list1)
                if wa.sum_list1 > max_u0e[1]:
                    max_u0e = (idx, wa.sum_list1)

            weapon_bases[base_id] = entry_map
            summary["weapon_bases"][base_id] = {
                "entry_count": len(entry_map),
                "max_u0e_entry": max_u0e[0],
                "max_u0e": max_u0e[1],
            }

    # ---- 3 Katana D12 overrides: katana_d12_a1_{off,balanced,full} (01[446] only) ----
    for dash_mode in ("off", "balanced", "full"):
        src_base = f"a1_{dash_mode}"
        kd_id = f"katana_d12_a1_{dash_mode}"
        raw_kd, st_kd = build_katana_d12_01_v2(weapon_bases[src_base][446])
        weapon_bases[kd_id] = {446: raw_kd}
        summary["weapon_bases"][kd_id] = {
            "entry_count": 1,
            "sum_list1": st_kd["sum_list1_after_compaction"],
            "u16_margin": st_kd["u16_margin"],
            "n_sec1": st_kd["n_sec1"],
            "n_sec2": st_kd["n_sec2"],
            "n_sec3": st_kd["n_sec3"],
        }

    # ---- 3 common307 combos: a1_y0, a0_y1, a1_y1 ----
    raw307_van = v3_a01.decompress_entry(v3_common_idx)
    raw307_a1_y0 = slots.recovery_callers(raw307_van)
    l3_a01_a0, _, _ = ly1.build_layer3_yokai_burst(v3_a01, v3_a02, m01, m02, raw307_van)
    l3_a01_a1, _, _ = ly1.build_layer3_yokai_burst(v3_a01, v3_a02, m01, m02, raw307_a1_y0)

    common307 = {
        "a1_y0": raw307_a1_y0,
        "a0_y1": l3_a01_a0[v3_common_idx],
        "a1_y1": l3_a01_a1[v3_common_idx],
    }
    for ck, raw in common307.items():
        wa = WeaponAction01(raw, f"common307_{ck}")
        assert not wa.errors and wa.sum_list1 <= 65534
        summary["common307"][ck] = {"n_sec1": wa.n_sec1, "n_sec2": wa.n_sec2, "n_sec3": wa.n_sec3, "sum_list1": wa.sum_list1}

    return weapon_bases, common307, wid_to_v3_entry, summary


# ---------------------------------------------------------------------------
# Reference Python Executor for PATCH_FORMAT.md §3.3 (exact C++ mirror!)
# ---------------------------------------------------------------------------
def apply_combat_ops_ref(raw_bytes: bytes, entry_ops: dict) -> bytes:
    """Reference executor for a single entry_ops block conforming 1:1 to PATCH_FORMAT.md §3.3."""
    af = codec.WeaponActionFile(raw_bytes)
    base_n3 = len(af.sec3_records)

    for r_hex in entry_ops.get("append_sec3", []):
        r_bytes = bytes.fromhex(r_hex)
        assert len(r_bytes) == 128, f"append_sec3 rule length {len(r_bytes)} != 128"
        af.append_transition(r_bytes)

    def resolve(rid: int) -> int:
        if rid >= 0:
            assert rid < base_n3, f"Base rule ID {rid} >= base_n3 {base_n3}"
            return rid
        loc = base_n3 + (-rid - 1)
        assert base_n3 <= loc < len(af.sec3_records), f"Local rule ID {rid} OOB ({loc}/{len(af.sec3_records)})"
        return loc

    for op_rec in entry_ops.get("ops", []):
        kind = op_rec["op"]
        if kind == "append_sec1_state":
            ac = int(op_rec["action_code"], 16)
            assert not af.find_state_by_action_id(ac), f"append_sec1_state collision {ac:#x}"
            raw336 = bytes.fromhex(op_rec["raw_336_hex"])
            assert len(raw336) == 336 and u16(raw336, 0x0C) == ac
            if "lists" in op_rec:
                lists = [list(x) for x in op_rec["lists"]]
                assert len(lists) == 8 and not lists[0], "append_sec1_state must have empty lists[0]"
                lists[1] = [resolve(r) for r in lists[1]]
            else:
                l1 = [resolve(r) for r in op_rec["list1"]]
                lists = [[], l1, [], [], [], [], [], []]
            af.sec1_records.append(bytearray(raw336))
            af.states.append(codec.StateSublists(lists))
            continue

        si = op_rec["state_idx"]
        ac = int(op_rec["action_code"], 16)
        assert 0 <= si < len(af.sec1_records), f"state_idx {si} OOB"
        assert af.get_state_action_id(si) == ac, f"state {si} code {af.get_state_action_id(si):#x} != {ac:#x}"
        l1 = af.states[si].lists[1]

        if kind == "list1_remove_values":
            rem = {resolve(r) for r in op_rec["rules"]}
            l1[:] = [r for r in l1 if r not in rem]
        elif kind == "list1_insert_before":
            anch = resolve(op_rec["anchor_rule"])
            pos = l1.index(anch)
            ins = [resolve(r) for r in op_rec["rules"]]
            l1[pos:pos] = ins
        elif kind == "list1_insert_after":
            anch = resolve(op_rec["anchor_rule"])
            pos = l1.index(anch) + 1
            ins = [resolve(r) for r in op_rec["rules"]]
            l1[pos:pos] = ins
        elif kind == "list1_append":
            ins = [resolve(r) for r in op_rec["rules"]]
            skip = bool(op_rec.get("skip_if_present", False))
            for r in ins:
                if not skip or r not in l1:
                    l1.append(r)
        elif kind == "list1_replace":
            old_r = resolve(op_rec["old_rule"])
            if "new_rules" in op_rec:
                new_rs = [resolve(r) for r in op_rec["new_rules"]]
            else:
                new_rs = [resolve(op_rec["new_rule"])]
            replace_all = bool(op_rec.get("replace_all", False))
            found = False
            out: list[int] = []
            for r in l1:
                if r == old_r and (replace_all or not found):
                    out.extend(new_rs)
                    found = True
                else:
                    out.append(r)
            assert found, f"list1_replace old_rule {old_r} not found in S[{si}] ({ac:#x})"
            l1[:] = out
        elif kind == "set_sec1_bytes":
            off = op_rec["offset"]
            new_b = bytes.fromhex(op_rec["bytes_hex"])
            rec = bytearray(af.sec1_records[si])
            if "expected_old_hex" in op_rec:
                exp_b = bytes.fromhex(op_rec["expected_old_hex"])
                assert bytes(rec[off : off + len(exp_b)]) == exp_b
            rec[off : off + len(new_b)] = new_b
            af.sec1_records[si] = rec
        else:
            raise AssertionError(f"Unknown combat_ops op: {kind}")

    preserve = bool(entry_ops.get("preserve_state_blen", True))
    return af.to_bytes(preserve_state_blen=preserve, update_sum_list1=True)


# ---------------------------------------------------------------------------
# Op Extractors for the 4 Combat Bits (exact parity with layer_weapons_v301!)
# ---------------------------------------------------------------------------
def extract_combat_iai01_ops(raw446: bytes) -> dict:
    """Extract PATCH_FORMAT.md §3.3 ops for Katana 01[446] Iai01 (0x660A..0x660C + 0x638B)."""
    af = codec.WeaponActionFile(raw446)
    for c in (0x660A, 0x660B, 0x660C):
        assert not af.find_state_by_action_id(c), f"Iai01 collision {c:#x}"

    def find_one(code: int) -> int:
        res = af.find_state_by_action_id(code)
        assert len(res) == 1, f"Missing Katana state {code:#x}"
        return res[0]

    s_29b = find_one(0x629B)
    s_29e = find_one(0x629E)
    s_2f7 = find_one(0x62F7)
    s_38b = find_one(0x638B)

    appended: list[str] = []

    def add_local_rule(ri: int, *, dst: int | None = None, inps: list[tuple[int, int]] | None = None) -> int:
        b = bytearray(af.sec3_records[ri])
        if dst is not None:
            struct.pack_into("<H", b, 0, dst)
        if inps is not None:
            v3.sec3_set_inps(b, inps)
        appended.append(bytes(b).hex().upper())
        return -len(appended)

    # 0x660A from 0x629B
    l1_a = list(af.states[s_29b].lists[1])
    rep_a = 0
    for k, ri in enumerate(l1_a):
        r = af.sec3_records[ri]
        tgt, sk, inps = u16(r, 0), u32(r, 0x3C), slots.buttons(r)
        if tgt == 0x62F7 and sk == 0xC95E and r[25] == 1:
            l1_a[k] = add_local_rule(ri, dst=0x660C)
            rep_a += 1
        elif tgt == 0x629E and sk == 0xFFFFFFFF and r[25] == 1:
            l1_a[k] = add_local_rule(ri, dst=0x660B)
            rep_a += 1
        elif tgt == 0x62C3 and inps == [(20, 3), (1, 3), (0, 3)]:
            l1_a[k] = add_local_rule(ri, inps=[(20, 3)])
            rep_a += 1
    assert rep_a == 3

    # 0x660B from 0x629E
    l1_b = list(af.states[s_29e].lists[1])
    rep_b = 0
    for k, ri in enumerate(l1_b):
        r = af.sec3_records[ri]
        if u16(r, 0) in (0x62C3, 0x62A0) and slots.buttons(r) == [(20, 3), (1, 3), (0, 3)]:
            l1_b[k] = add_local_rule(ri, inps=[(20, 3)])
            rep_b += 1
    assert rep_b == 2

    # 0x660C from 0x62F7
    l1_c = list(af.states[s_2f7].lists[1])
    rep_c = 0
    for k, ri in enumerate(l1_c):
        r = af.sec3_records[ri]
        tgt, inps = u16(r, 0), slots.buttons(r)
        if tgt == 0x62F7 and not inps:
            l1_c[k] = add_local_rule(ri, dst=0x660C)
            rep_c += 1
        elif tgt in (0x62C3, 0x62A0) and inps == [(20, 3), (1, 3), (0, 3)]:
            l1_c[k] = add_local_rule(ri, inps=[(20, 3)])
            rep_c += 1
    assert rep_c == 4

    ops: list[dict] = []
    for src_si, new_code, new_l1 in ((s_29b, 0x660A, l1_a), (s_29e, 0x660B, l1_b), (s_2f7, 0x660C, l1_c)):
        hdr = bytearray(af.sec1_records[src_si])
        struct.pack_into("<H", hdr, 0x0C, new_code)
        lists = [list(x) for x in af.states[src_si].lists]
        assert not lists[0]
        lists[1] = new_l1
        ops.append({
            "op": "append_sec1_state",
            "action_code": f"0x{new_code:04X}",
            "raw_336_hex": bytes(hdr).hex().upper(),
            "lists": lists,
        })

    # Rewrite 0x638B sheathe dispatcher's 0x91B3 -> 0x629B rules to -> 0x660A
    disp_rewrites = 0
    for ri in af.states[s_38b].lists[1]:
        r = af.sec3_records[ri]
        if u32(r, 0x3C) == 0x91B3 and u16(r, 0) == 0x629B:
            loc_id = add_local_rule(ri, dst=0x660A)
            ops.append({
                "op": "list1_replace",
                "state_idx": s_38b,
                "action_code": "0x638B",
                "old_rule": ri,
                "new_rule": loc_id,
            })
            disp_rewrites += 1
    assert disp_rewrites == 2

    entry_ops = {
        "entry_idx": 446,
        "preserve_state_blen": True,
        "append_sec3": appended,
        "ops": ops,
    }
    # Assert 100% byte-identical parity with lw1._patch_katana_iai01!
    direct_out, _ = lw1._patch_katana_iai01(raw446)
    ref_out = apply_combat_ops_ref(raw446, entry_ops)
    assert ref_out == direct_out, "combat_iai01 ops output diverged from _patch_katana_iai01!"
    return entry_ops


def extract_combat_recoil2_ops(raw: bytes, wid: int, entry_idx: int) -> dict | None:
    """Extract PATCH_FORMAT.md §3.3 ops for combat_recoil2:
      - Axe (wid=5, 01[338]): add shared 0x627E / 0x627F recoil rules onto 0x624C & 0x625C
      - All 8 Samurai weapons: strip high-stance (b11==0, non-owned-skill) recoil rules
    """
    if wid not in SAMURAI_WIDS:
        return None
    af = codec.WeaponActionFile(raw)
    ops: list[dict] = []

    if wid == 5:  # Axe Recoil2
        r_7e = [
            ri for ri, r in enumerate(af.sec3_records)
            if u16(r, 0) == 0x627E
            and not slots.buttons(r)
            and u32(r, 0x3C) == 0xFFFFFFFF
            and [(c[0], c[2]) for c in slots.conditions(r)] == [(0x78, 0), (0x341, 0), (0x7A, 0), (0x2DA, 1), (0xD9, 0)]
        ]
        r_7f = [
            ri for ri, r in enumerate(af.sec3_records)
            if u16(r, 0) == 0x627F
            and not slots.buttons(r)
            and u32(r, 0x3C) == 0xFFFFFFFF
            and [(c[0], c[2]) for c in slots.conditions(r)] == [(0x78, 0), (0x341, 0), (0x2DA, 1), (0xD9, 0)]
        ]
        assert r_7e and r_7f
        pair = [r_7e[0], r_7f[0]]
        for code in (0x624C, 0x625C):
            si = af.find_state_by_action_id(code)[0]
            assert u32(af.sec1_records[si], 0x20) == 4100
            ops.append({
                "op": "list1_append",
                "state_idx": si,
                "action_code": f"0x{code:04X}",
                "rules": pair,
                "skip_if_present": True,
            })

    # Strip high-stance (b11==0, non-owned-skill) recoil rules on all 8 Samurai weapons
    motions = {
        af.get_state_action_id(i): u32(r, 32)
        for i, r in enumerate(af.sec1_records)
        if u32(r, 32) in (1072, 1073)
    }
    for i, rec in enumerate(af.sec1_records):
        if u32(rec, 0xDC) != 0xFFFFFFFF or rec[11] != 0:
            continue
        refs = af.states[i].lists[1]
        recoil_refs = [j for j in refs if u16(af.sec3_records[j]) in motions]
        if not recoil_refs:
            continue
        for j in recoil_refs:
            r = af.sec3_records[j]
            conds = slots.conditions(r)
            ids = [c[0] for c in conds]
            target_mot = motions[u16(r)]
            assert (
                not slots.buttons(r)
                and len(conds) == (5 if target_mot == 1072 else 4)
                and ids[:2] == [0x78, 0x341]
                and ids[3:] == ([0x7A, 0xD9] if target_mot == 1072 else [0xD9])
                and conds[2][0] in (0x2DA, 0x2DB, 0x2DC)
                and not any(c[3] for c in conds)
            )
        ops.append({
            "op": "list1_remove_values",
            "state_idx": i,
            "action_code": f"0x{af.get_state_action_id(i):04X}",
            "rules": sorted(set(recoil_refs)),
        })

    if not ops:
        return None
    return {
        "entry_idx": entry_idx,
        "preserve_state_blen": True,
        "append_sec3": [],
        "ops": ops,
    }


def extract_combat_preinput_ops(raw: bytes, wid: int, entry_idx: int) -> dict | None:
    """Extract PATCH_FORMAT.md §3.3 ops for combat_preinput (action_options COMBO buffers)."""
    if wid == ao.SHEATHED:
        return None
    items = [item for item in ao.COMBO_ROWS if item["weapon"] == wid]
    if not items:
        return None
    af = codec.WeaponActionFile(raw)
    appended: list[str] = []
    cache: dict[bytes, int] = {}

    def put_local(rule: bytearray | bytes) -> int:
        k = bytes(rule)
        if k not in cache:
            appended.append(k.hex().upper())
            cache[k] = -len(appended)
        return cache[k]

    ops: list[dict] = []
    for item in items:
        code = item["action"]
        sis = af.find_state_by_action_id(code)
        assert len(sis) == 1
        si = sis[0]
        rec = af.sec1_records[si]
        start, new = item["start"], item["earlier"]
        assert (u32(rec, 32), u16(rec, 0x100), u16(rec, 36)) == (item["motion"], start, item["execute"])
        refs = af.states[si].lists[1]
        matched = [
            j for j in list(refs)
            if ao.window(af.sec3_records[j]) == (-100, -101)
            and af.sec3_records[j][25] == 2
            and u32(af.sec3_records[j], 60) == 0xFFFFFFFF
            and (slots.EQUIPPED, item["slot"], 0, 0) in slots.conditions(af.sec3_records[j])
            and af.sec3_records[j][0x5A] == 128
            and len(slots.buttons(af.sec3_records[j])) == 1
        ]
        assert len(matched) == len(item["rules"])
        for j in matched:
            r = af.sec3_records[j]
            clone = bytearray(r)
            struct.pack_into("<h", clone, 12, new)
            clone[0x5A] = 127
            v3.sec3_set_inps(clone, slots.buttons(r) + [(5, 3)])
            loc_id = put_local(clone)
            ops.append({
                "op": "list1_insert_after",
                "state_idx": si,
                "action_code": f"0x{code:04X}",
                "anchor_rule": j,
                "rules": [loc_id],
            })

    if not ops:
        return None
    return {
        "entry_idx": entry_idx,
        "preserve_state_blen": True,
        "append_sec3": appended,
        "ops": ops,
    }


def extract_combat_guard_dash_ops(raw: bytes, wid: int, entry_idx: int) -> dict | None:
    """Extract PATCH_FORMAT.md §3.3 ops for combat_guard_dash (EVASION guarded-evade priority + dispatchers)."""
    af = codec.WeaponActionFile(raw)
    appended: list[str] = []
    cache: dict[bytes, int] = {}

    def put_local(rule: bytearray | bytes) -> int:
        k = bytes(rule)
        if k not in cache:
            appended.append(k.hex().upper())
            cache[k] = -len(appended)
        return cache[k]

    ops: list[dict] = []
    touched: set[int] = set()

    # Part A: evade states
    for i, state in enumerate(af.states):
        rec = af.sec1_records[i]
        if u32(rec, 0xDC) != 0xFFFFFFFF:
            continue
        if wid == ao.SHEATHED:
            if u32(rec, 32) not in (*range(80, 84), *range(90, 94)):
                continue
        elif u32(rec, 24) not in (0x12080000, 0x10080000, 0x120C0000):
            continue
        refs = state.lists[1]
        rules = [af.sec3_records[j] for j in refs]
        if u32(rec, 32) not in slots.EVASION and not any(u16(r) in ao.EVADE_DISPATCH for r in rules):
            continue
        native = [(r, lw1._dodge_button_v301(r, wid)) for r in rules]
        native = [(r, key) for r, key in native if key is not None]
        if not native:
            continue
        assert {key for _, key in native} == {0, 1}, f"Missing evade pair: {wid}/{i}"
        choices = [
            p for p, r in enumerate(rules)
            if (u16(r) in ao.SKILL_ROUTES and u16(r, 16) in (0xD1, 0xD2))
            or u16(r) == 0x6518
            or (slots.EQUIPPED, 24, 0, 0) in slots.conditions(r)
        ]
        if not choices:
            continue
        anchor_pos = min(choices)
        anchor_rule = refs[anchor_pos]
        # Verify anchor_rule appears uniquely at anchor_pos (or first occurrence is anchor_pos!)
        assert refs.index(anchor_rule) == anchor_pos, f"Anchor rule {anchor_rule} duplicated before pos {anchor_pos} on {wid}/{i}"
        added: list[int] = []
        for r, key in native:
            for button in (key, 0xD1 + key):
                clone = bytearray(r)
                if wid == 6 and slots.conditions(clone) == [(slots.EQUIPPED, 3, 1, 0)]:
                    v3.sec3_clear_all_conds(clone)
                v3.sec3_set_inps(clone, [(button, 1), (5, 0)])
                added.append(put_local(clone))
        ops.append({
            "op": "list1_insert_before",
            "state_idx": i,
            "action_code": f"0x{af.get_state_action_id(i):04X}",
            "anchor_rule": anchor_rule,
            "rules": added,
        })
        touched.add(i)

    # Part B: heavy evade dispatchers (guard_evade_dispatch)
    for i, state in enumerate(af.states):
        code = af.get_state_action_id(i)
        if code not in ao.HEAVY_DISPATCH:
            continue
        disp_ops: list[dict] = []
        for j in state.lists[1]:
            r = af.sec3_records[j]
            conditions = slots.conditions(r)
            gate = [c for c in conditions if c[0] == slots.EQUIPPED and c[1] in (24, 40, 49)]
            if not gate:
                continue
            assert (
                len(gate) == 1
                and not any(c[3] for c in conditions)
                and u32(af.sec1_records[i], 32) == 0xFFFFFFFF
                and not state.lists[0]
                and r[25] == 0
                and slots.buttons(r) in ([], [(0xD1, 1)], [(0xD2, 1)])
            )
            clone = bytearray(r)
            if gate[0][2]:
                assert wid == 9 and u16(r) == 0x6243 and gate[0][1] == 24 and not slots.buttons(r)
                v3.sec3_set_conds(clone, [(slots.EQUIPPED, 24, 0, 0) if c == gate[0] else c for c in conditions])
                v3.sec3_set_inps(clone, [(5, 0)])
                loc_id = put_local(clone)
                disp_ops.append({
                    "op": "list1_insert_after",
                    "state_idx": i,
                    "action_code": f"0x{code:04X}",
                    "anchor_rule": j,
                    "rules": [loc_id],
                })
            else:
                v3.sec3_set_inps(clone, slots.buttons(r) + [(5, 3)])
                loc_id = put_local(clone)
                disp_ops.append({
                    "op": "list1_replace",
                    "state_idx": i,
                    "action_code": f"0x{code:04X}",
                    "old_rule": j,
                    "new_rule": loc_id,
                })
        if disp_ops:
            assert all(
                k in touched
                for k, s in enumerate(af.states)
                if any(u16(af.sec3_records[j]) == code for j in s.lists[1])
            )
            ops.extend(disp_ops)

    if not ops:
        return None
    return {
        "entry_idx": entry_idx,
        "preserve_state_blen": True,
        "append_sec3": appended,
        "ops": ops,
    }


def build_combat_ops_document(
    weapon_bases: dict[str, dict[int, bytes]],
    wid_to_v3_entry: dict[int, int],
) -> dict:
    """Build complete PATCH_FORMAT.md §3.3 combat_ops.json covering all 9 weapon base_ids."""
    entry_to_wid = {ent: wid for wid, ent in wid_to_v3_entry.items()}
    bases_doc: dict[str, dict[str, list[dict]]] = {}

    for base_id in (
        "a0_off", "a0_balanced", "a0_full",
        "a1_off", "a1_balanced", "a1_full",
        "katana_d12_a1_off", "katana_d12_a1_balanced", "katana_d12_a1_full",
    ):
        emap = weapon_bases[base_id]
        feat_map: dict[str, list[dict]] = {
            "combat_iai01": [],
            "combat_recoil2": [],
            "combat_preinput": [],
            "combat_guard_dash": [],
        }
        for entry_idx in sorted(emap.keys()):
            wid = entry_to_wid[entry_idx]
            raw = emap[entry_idx]
            if wid == 0 and not base_id.startswith("a0_"):
                feat_map["combat_iai01"].append(extract_combat_iai01_ops(raw))
            rec2 = extract_combat_recoil2_ops(raw, wid, entry_idx)
            if rec2 is not None:
                feat_map["combat_recoil2"].append(rec2)
            pre = extract_combat_preinput_ops(raw, wid, entry_idx)
            if pre is not None:
                feat_map["combat_preinput"].append(pre)
            gd = extract_combat_guard_dash_ops(raw, wid, entry_idx)
            if gd is not None:
                feat_map["combat_guard_dash"].append(gd)

        bases_doc[base_id] = feat_map

    return {
        "schema_version": "2.0.0",
        "bases": bases_doc,
    }


if __name__ == "__main__":
    v3_a1 = LfmbArchive(V301_BASELINE_DIR / "archive_01.bin")
    v3_a2 = LfmbArchive(V301_BASELINE_DIR / "archive_02.bin")
    m01, _, _ = build_lfmo_v2_to_v3_map("01")
    m02, _, _ = build_lfmo_v2_to_v3_map("02")
    wb, c307, w2e, rep = build_all_weapon_bases_and_common307(v3_a1, v3_a2, m01, m02)
    cops = build_combat_ops_document(wb, w2e)
    cops_json = json.dumps(cops, separators=(",", ":"))
    print("Weapon bases & common307 built OK:", json.dumps(rep, indent=2))
    print(f"combat_ops.json built OK: {len(cops['bases'])} bases, compact size={len(cops_json):,} B")
