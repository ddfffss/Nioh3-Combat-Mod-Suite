"""Task 1 (v2.0.0-beta1): Exact 64-entry v3.0.1.0 Dash Attack Tracking table + Flying Monkey audit.

Generates the verified 64-entry melee dash-attack tracking table across all 16 player melee weapons
(8 Samurai x 6 [High/Mid/Low x DQ/DS] + 8 Ninja x 2 [DQ/DS] = 64 entries) directly from clean
Steam v3.0.1.0 vanilla archive_01.bin, classifying Samurai stance strictly from 0x0469/0x046A
dispatcher stance conditions (0x02DA=High, 0x02DB=Mid, 0x02DC=Low) rather than motion-ID prefix.

Three tracking modes (per #58, #62, #65):
  - strong_heavy (NEW DEFAULT):
      * 24 entries (16 Samurai High/Mid Dash Strong + 8 Ninja Dash Strong):
        100% exact v3.0.1.0 vanilla sec1+0x130 bytes (no artificial boost).
      * 40 entries (24 Samurai Dash Quick + 8 Ninja Dash Quick + 8 Samurai Low Dash Strong):
        FullSkates low-tracking skate curve [(3, 0, 4), (0, 5, -1), (-1, 0, -1), ...].
  - low_all:
      * All 64 entries use FullSkates low-tracking skate curve [(3, 0, 4), (0, 5, -1), ...].
  - vanilla_all:
      * All 64 entries use 100% exact v3.0.1.0 vanilla sec1+0x130 bytes.

Note: sec1+0x130 holds 5 x <hhh> = 30 bytes (0x130..0x14D). In clean v3.0.1.0 vanilla, slots 3 & 4
are (-1, 0, -1) across all 64 dash attacks (HokoSam 01[266] Low DS uses 3 slots 0..2 = 18 bytes),
so both 18-byte (3-slot) and 30-byte (5-slot) views are 100% lossless and verified here.
"""
from __future__ import annotations

import json
from pathlib import Path
import struct
import sys

_ROOT = Path(r"<REPO_ROOT>")
_V1_DIR = str(_ROOT / "DLC2_v301/build/arch_01_02_06")
_DSM_DIR = str(_ROOT / "仁王3冲A滑板鞋优化/build")
for _d in (_V1_DIR, _DSM_DIR):
    if _d not in sys.path:
        sys.path.insert(0, _d)

from common_v301 import (  # noqa: E402
    V301_BASELINE_DIR,
    LfmbArchive,
    WeaponAction01,
    build_lfmo_v2_to_v3_map,
    verify_v301_baseline_pins,
)
import build_dash_skates_mod as dsm  # noqa: E402

STANCE_BY_COND = {0x02DA: "High", 0x02DB: "Mid", 0x02DC: "Low"}
LOW_SLOTS_5 = ((3, 0, 4), (0, 5, -1), (-1, 0, -1), (-1, 0, -1), (-1, 0, -1))
LOW_BYTES_30 = b"".join(struct.pack("<hhh", *s) for s in LOW_SLOTS_5)
LOW_BYTES_18 = LOW_BYTES_30[:18]


def build_dash_tracking_table(v3_a01: LfmbArchive | None = None) -> dict:
    """Extract and verify all 64 melee dash attacks from clean v3.0.1.0 vanilla archive_01.bin."""
    verify_v301_baseline_pins()
    if v3_a01 is None:
        v3_a01 = LfmbArchive(V301_BASELINE_DIR / "archive_01.bin")
    assert not v3_a01.errors and v3_a01.entry_count == 570

    m01, _, _ = build_lfmo_v2_to_v3_map("01")
    dash_spec = json.loads(dsm.DEFAULT_SPEC.read_text("utf-8"))

    entries: list[dict] = []
    for wmeta in dash_spec["entries_17"]:
        style = wmeta["style"]
        if style not in ("Sam", "Nin"):
            continue
        v3_idx = m01[wmeta["archive_01_idx"]]
        w = WeaponAction01(v3_a01.decompress_entry(v3_idx), wmeta["name"])
        assert not w.errors
        s_by_aid = {a.action_code: a.idx for a in w.actions}

        # 0x0469 Dash Quick
        dq_list: list[tuple[int, str]] = []
        for ri in w.state_lists[s_by_aid[0x0469]][1]:
            r = w.rules[ri]
            ts = s_by_aid.get(r.target_code)
            if ts is not None and 2000 <= w.actions[ts].motion_id < 5000 and r.sk3c < 0:
                if style == "Nin":
                    st = "Nin"
                else:
                    st_matches = [STANCE_BY_COND[c[0]] for c in r.conds if c[0] in STANCE_BY_COND and not c[2]]
                    assert len(st_matches) == 1, f"{wmeta['name']} DQ S[{ts}] stance ambiguous: {r.conds}"
                    st = st_matches[0]
                if ts not in [x[0] for x in dq_list]:
                    dq_list.append((ts, st))

        dq_set = {x[0] for x in dq_list}

        # 0x046A Dash Strong (exclude any fallback rules targeting DQ states, e.g. Axe 01[338])
        ds_list: list[tuple[int, str]] = []
        for ri in w.state_lists[s_by_aid[0x046A]][1]:
            r = w.rules[ri]
            ts = s_by_aid.get(r.target_code)
            if ts is not None and 2000 <= w.actions[ts].motion_id < 5000 and r.sk3c < 0 and ts not in dq_set:
                if style == "Nin":
                    st = "Nin"
                else:
                    st_matches = [STANCE_BY_COND[c[0]] for c in r.conds if c[0] in STANCE_BY_COND and not c[2]]
                    assert len(st_matches) == 1, f"{wmeta['name']} DS S[{ts}] stance ambiguous: {r.conds}"
                    st = st_matches[0]
                if ts not in [x[0] for x in ds_list]:
                    ds_list.append((ts, st))

        exp_n = 3 if style == "Sam" else 1
        assert len(dq_list) == exp_n and len(ds_list) == exp_n, (wmeta["name"], dq_list, ds_list)
        if style == "Sam":
            assert {s for _, s in dq_list} == {"High", "Mid", "Low"}
            assert {s for _, s in ds_list} == {"High", "Mid", "Low"}

        for attack_kind, lst in (("dash_quick", dq_list), ("dash_strong", ds_list)):
            for ts, st in lst:
                act = w.actions[ts]
                van_30 = bytes(act.raw[0x130:0x14E])
                van_18 = van_30[:18]
                slots5 = [list(struct.unpack_from("<hhh", van_30, 6 * k)) for k in range(5)]
                # Verify slots 3 & 4 are always empty (-1, 0, -1) on clean v3.0.1.0 vanilla
                assert slots5[3] == [-1, 0, -1] and slots5[4] == [-1, 0, -1], (
                    f"{wmeta['name']} S[{ts}] populated slot 3/4: {slots5}"
                )
                keep_vanilla_in_strong_heavy = (attack_kind == "dash_strong" and st in ("High", "Mid", "Nin"))
                sh_30 = van_30 if keep_vanilla_in_strong_heavy else LOW_BYTES_30
                sh_18 = van_18 if keep_vanilla_in_strong_heavy else LOW_BYTES_18

                entries.append({
                    "weapon_id": wmeta["weapon_id"],
                    "weapon_name": wmeta["name"],
                    "style": style,
                    "archive_01_idx": v3_idx,
                    "state_idx": ts,
                    "action_code": f"0x{act.action_code:04X}",
                    "motion_id": act.motion_id,
                    "attack_kind": attack_kind,
                    "stance": st,
                    "strong_heavy_policy": "vanilla" if keep_vanilla_in_strong_heavy else "low_skate",
                    "vanilla_slots_3": slots5[:3],
                    "bytes_18": {
                        "strong_heavy": sh_18.hex(),
                        "low_all": LOW_BYTES_18.hex(),
                        "vanilla_all": van_18.hex(),
                    },
                    "bytes_30": {
                        "strong_heavy": sh_30.hex(),
                        "low_all": LOW_BYTES_30.hex(),
                        "vanilla_all": van_30.hex(),
                    },
                })

    assert len(entries) == 64, f"Expected 64 melee dash attacks, got {len(entries)}"
    n_van_sh = sum(1 for e in entries if e["strong_heavy_policy"] == "vanilla")
    n_low_sh = sum(1 for e in entries if e["strong_heavy_policy"] == "low_skate")
    assert (n_van_sh, n_low_sh) == (24, 40), (n_van_sh, n_low_sh)

    return {
        "schema_version": "2.0.0",
        "game_version": "3.0.1.0",
        "sec1_offset": "0x130",
        "slot_count_18": 3,
        "slot_count_30": 5,
        "entry_count": len(entries),
        "strong_heavy_counts": {"vanilla": n_van_sh, "low_skate": n_low_sh},
        "low_skate_slots": [list(s) for s in LOW_SLOTS_5[:3]],
        "entries": entries,
    }


def apply_dash_tracking_to_raw(raw_01_entry: bytes, entry_idx: int, mode: str, table: dict) -> bytes:
    """Apply dash_tracking mode ('strong_heavy'|'low_all'|'vanilla_all') in-place on a single 01 entry."""
    assert mode in ("strong_heavy", "low_all", "vanilla_all"), f"Unknown dash_tracking mode: {mode}"
    targets = [e for e in table["entries"] if e["archive_01_idx"] == entry_idx]
    if not targets:
        return raw_01_entry
    sec0_off = struct.unpack_from("<I", raw_01_entry, 4)[0]
    sec1_off = struct.unpack_from("<I", raw_01_entry, 12)[0]
    n_sec1, s1_stride = struct.unpack_from("<HH", raw_01_entry, sec0_off + 4)
    assert s1_stride == 336
    out = bytearray(raw_01_entry)
    for e in targets:
        si = e["state_idx"]
        assert 0 <= si < n_sec1
        code = struct.unpack_from("<H", out, sec1_off + si * 336 + 0x0C)[0]
        assert code == int(e["action_code"], 16), (entry_idx, si, hex(code), e["action_code"])
        patch30 = bytes.fromhex(e["bytes_30"][mode])
        out[sec1_off + si * 336 + 0x130 : sec1_off + si * 336 + 0x14E] = patch30
    return bytes(out)


def audit_flying_monkey_and_swallows_wing(spear_raw: bytes, katana_raw: bytes) -> dict:
    """Explicitly verify Spear 01[411] Flying Monkey (飞猿, 0xA6E1) dual-input slots & Katana Swallow's Wing."""
    w_sp = WeaponAction01(spear_raw, "Spear_411")
    w_kt = WeaponAction01(katana_raw, "Katana_446")
    assert not w_sp.errors and not w_kt.errors

    # Flying Monkey (飞猿): skill_id = 0xA6E1 (orig 0x6370 forward-dodge after attack + 15 custom ground slots)
    fm_callers = sorted({
        a.action_code
        for a in w_sp.actions
        for ri in w_sp.state_lists[a.idx][1]
        if w_sp.rules[ri].sk3c == 0xA6E1
    })
    assert 0x6370 in fm_callers, "Spear Flying Monkey missing native 0x6370 (forward-dodge after attack)!"
    assert 0x636D in fm_callers and 0x05CF in fm_callers, (
        "Spear Flying Monkey missing custom ground dispatchers (0x636D light->skill1 / 0x05CF)!"
    )
    assert len(fm_callers) == 16, f"Expected 16 Spear Flying Monkey dispatchers, got {len(fm_callers)}: {[hex(x) for x in fm_callers]}"

    # Katana Swallow's Wing (飞天剑): 0xAC88 & 0xEE16
    sw_callers = {}
    for sid in (0xAC88, 0xEE16):
        cs = sorted({
            a.action_code
            for a in w_kt.actions
            for ri in w_kt.state_lists[a.idx][1]
            if w_kt.rules[ri].sk3c == sid
        })
        assert 0x05CF in cs and 0x638C in cs and len(cs) >= 16, (hex(sid), len(cs))
        sw_callers[f"0x{sid:04X}"] = [f"0x{c:04X}" for c in cs]

    return {
        "spear_01_411_flying_monkey_0xA6E1": {
            "dispatcher_count": len(fm_callers),
            "has_forward_dodge_after_attack_0x6370": True,
            "has_light_skill1_0x636D": True,
            "has_custom_ground_0x05CF": True,
            "dispatchers": [f"0x{c:04X}" for c in fm_callers],
        },
        "katana_01_446_swallows_wing": sw_callers,
    }


if __name__ == "__main__":
    tbl = build_dash_tracking_table()
    mod_a01 = LfmbArchive(_ROOT / "DLC2_v301/build/arch_01_02_06/archive/archive_01.bin")
    fm = audit_flying_monkey_and_swallows_wing(mod_a01.decompress_entry(411), mod_a01.decompress_entry(446))
    print(
        f"DashTracking v3.0.1.0 OK: {tbl['entry_count']} entries "
        f"(strong_heavy: {tbl['strong_heavy_counts']['vanilla']} vanilla + {tbl['strong_heavy_counts']['low_skate']} low_skate)"
    )
    print("Flying Monkey & Swallow's Wing audit OK:", json.dumps(fm, indent=2))
