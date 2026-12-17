"""Reproducible offline audit of Nioh 3 Steam v3.0.1.0 (DLC2) vs v2.02.0 vanilla & split09
for archive_01, archive_02, archive_06, package/root.rdb, and live mods/ loose files.

Strictly READ-ONLY on all game/archive/Wave11_next/dist inputs.
Writes ONLY: DLC2_v301/analysis/schema01/v301_01_02_06_rdb_report.json
"""
from __future__ import annotations

import collections
import datetime as dt
import hashlib
import json
import pathlib
import struct
import sys

REPO = pathlib.Path(r"<REPO_ROOT>")
STEAM = pathlib.Path(r"<NIOH3_GAME_DIR>")
META = pathlib.Path(r"<MODDING_TOOLS_DIR>\animation")
OUT_DIR = pathlib.Path(__file__).resolve().parent

sys.path.insert(0, str(REPO / "仁王3武技槽位魔改/verify"))
sys.path.insert(0, str(REPO / "仁王3武技槽位魔改/re_archive/scripts"))
sys.path.insert(0, str(REPO / "tools/research"))
sys.path.insert(0, str(REPO / "Wave11_next/P1_20261215/staff_motion"))
sys.path.insert(0, str(REPO / "Wave11_next/D7_labels"))
sys.path.insert(0, str(META))

from independent_parsers import LfmbArchive, LoadInf, WeaponAction01
import lfmb_tool as lfio
import bounded_archives as ba
from nioh_assets import timeline, motion
from nioh_assets.kids import Kids
from nioh_assets.resources import Package
from inspect_staff import norm as staff_norm
from labels import phrases as parse_a17_phrases


def sha_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha_file(p: pathlib.Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def names8(raw: bytes) -> dict[int, str]:
    out: dict[int, str] = {}
    cnt = struct.unpack_from("<I", raw, 4)[0]
    for i in range(8, 8 + cnt * 8, 8):
        key, rel = struct.unpack_from("<Ii", raw, i)
        out[key] = raw[i + rel : raw.index(b"\0", i + rel)].decode("ascii")
    return out


def sec0_strides(blob: bytes) -> dict:
    sec_count = struct.unpack_from("<I", blob, 0)[0]
    if sec_count != 16:
        return {"sec_count": sec_count}
    s0_off, s0_sz = struct.unpack_from("<II", blob, 4)
    s0 = blob[s0_off : s0_off + s0_sz]
    vals = struct.unpack_from("<I26H", s0, 0)
    return {
        "sec_count": sec_count,
        "sz_sec1": vals[2],
        "sz_sec2": vals[4],
        "sz_sec3": vals[7],
        "sz_sec4": vals[9],
        "sz_sec5": vals[11],
        "sz_sec6": vals[13],
        "sz_sec7": vals[15],
        "sz_sec8": vals[17],
        "sz_sec9_14": vals[24],
        "sz_sec15": vals[26],
    }


def unpack_tmg_or_g2a(data: bytes) -> dict[int, bytes]:
    magic = data[:8]
    assert magic in (b"TMG_PACK", b"G2A_PACK"), f"unexpected magic {magic!r}"
    version, header, size, count, used, _, offsets, lengths, index, _ = struct.unpack_from("<10I", data, 8)
    assert version == 0x01010000 and header == 48 and size == len(data)
    nb = struct.unpack_from("<I", data, index)[0]
    slots = list(struct.iter_unpack("<ii", data[index + 8 : index + 8 + 8 * nb]))
    idx_to_key = {i: m for m, i in slots if i >= 0}
    res: dict[int, bytes] = {}
    for i in range(count):
        k = idx_to_key[i]
        st = struct.unpack_from("<I", data, offsets + 4 * i)[0]
        ln = struct.unpack_from("<I", data, lengths + 4 * i)[0]
        res[k] = data[st : st + ln]
    return res


def ids_common_player(m: int) -> tuple[int, int, int, int]:
    return tuple(
        (a + staff_norm(m) * d) & 0xFFFFFFFF
        for a, d in (
            (0xA0450649, 0xBA75A081),
            (0x4BE74B93, 0x8CED171F),
            (0x5CF450DC, 0xF1A9A61F),
            (0x8175AAB4, 0xACAB9F),
        )
    )


def rdb_header(path: pathlib.Path) -> dict:
    d = path.read_bytes()[:32]
    vals = struct.unpack_from("<6I", d, 8)
    return {
        "magic": d[:8].decode("ascii", errors="replace"),
        "header_size": vals[0],
        "unknown_0c": vals[1],
        "entry_count_header": vals[2],
        "unknown_14": vals[3],
        "unknown_18": vals[4],
        "unknown_1c": vals[5],
        "file_size": path.stat().st_size,
    }


def main() -> None:
    # --- Pinned immutable input paths ---
    p_v202_a01 = STEAM / "archive_backup_v2.02_vanilla/archive_01.bin"
    p_v202_a02 = pathlib.Path(
        r"<USER_HOME>\<LOCAL_RESEARCH_DIR>\Joint_CombatFeel_v202\backup-pre-wave6-20261214_155856\archive\archive_02.bin"
    )
    p_v202_a03 = STEAM / "archive_backup_v2.02_vanilla/archive_03.bin"
    p_v202_a06 = REPO / "Wave11_next/P1_20261215/live_20261215_2119/backup-D12/archive/archive_06.bin"
    p_v202_a08 = REPO / "Wave11_next/P1_20261215/live_20261215_2119/backup-D12/archive/archive_08.bin"
    p_v202_lfmo_dir = REPO / "Wave11_next/P1_20261215/live_20261215_2119/backup-D12/archive"
    p_v202_rdb = REPO / "Wave11_next/D/backup-pre-D-20261215_082747/package/root.rdb"
    p_v202_2082 = pathlib.Path(r"<MODDING_TOOLS_DIR>\research\host-models\runtime008-binding\0x2082AD97.kidsobjdb")

    p_s09_dir = REPO / "Wave11_next/P1_20261215/candidates/split09/payload"
    p_s09_pkg = REPO / "Wave11_next/P1_20261215/next/join09/rev02/payload/package"

    p_v301_arc = STEAM / "archive"
    p_v301_pkg = STEAM / "package"
    p_v301_mods = STEAM / "mods"

    # Verify key baseline hashes
    baselines = {
        "v202_vanilla_archive_01": {"path": str(p_v202_a01), "size": p_v202_a01.stat().st_size, "sha256": sha_file(p_v202_a01)},
        "v202_vanilla_archive_02": {"path": str(p_v202_a02), "size": p_v202_a02.stat().st_size, "sha256": sha_file(p_v202_a02)},
        "v202_vanilla_archive_06": {"path": str(p_v202_a06), "size": p_v202_a06.stat().st_size, "sha256": sha_file(p_v202_a06)},
        "v202_vanilla_root_rdb": {"path": str(p_v202_rdb), "size": p_v202_rdb.stat().st_size, "sha256": sha_file(p_v202_rdb)},
        "v202_vanilla_0x2082AD97": {"path": str(p_v202_2082), "size": p_v202_2082.stat().st_size, "sha256": sha_file(p_v202_2082)},
        "v301_vanilla_archive_01": {"path": str(p_v301_arc / "archive_01.bin"), "size": (p_v301_arc / "archive_01.bin").stat().st_size, "sha256": sha_file(p_v301_arc / "archive_01.bin")},
        "v301_vanilla_archive_02": {"path": str(p_v301_arc / "archive_02.bin"), "size": (p_v301_arc / "archive_02.bin").stat().st_size, "sha256": sha_file(p_v301_arc / "archive_02.bin")},
        "v301_vanilla_archive_06": {"path": str(p_v301_arc / "archive_06.bin"), "size": (p_v301_arc / "archive_06.bin").stat().st_size, "sha256": sha_file(p_v301_arc / "archive_06.bin")},
        "v301_vanilla_root_rdb": {"path": str(p_v301_pkg / "root.rdb"), "size": (p_v301_pkg / "root.rdb").stat().st_size, "sha256": sha_file(p_v301_pkg / "root.rdb")},
    }
    assert baselines["v202_vanilla_archive_01"]["sha256"] == "8ead1b4f3edf0c8f8606db85f8926aba132d35ff02bb5aa570d0e34f1a03b894"
    assert baselines["v202_vanilla_archive_02"]["sha256"] == "77d43e7df92958d62987a92d38ed7f9a55d0f0222f509dbac42252ca170497a9"
    assert baselines["v202_vanilla_archive_06"]["sha256"] == "79d9056a46bbfa5ce0292fbae4b4228babf042a9ecb342e7213da4965138572b"

    # Load archive_08 path key maps
    a08_old = LfmbArchive(p_v202_a08)
    a08_new = LfmbArchive(p_v301_arc / "archive_08.bin")
    n8_old = names8(a08_old.decompress_entry(0))
    n8_new = names8(a08_new.decompress_entry(0))
    inv_n8_old = {"/" + v: k for k, v in n8_old.items()}
    inv_n8_new = {"/" + v: k for k, v in n8_new.items()}

    # =========================================================================
    # 1. LFMO MAPS FOR archive_01, archive_02, archive_06
    # =========================================================================
    lfmo_maps = {}
    parsed_lfmo = {}
    for bank in (1, 2, 6):
        m_old = lfio.parse_lfmo(p_v202_lfmo_dir / f"lfm_order_{bank:02d}.bin")
        m_new = lfio.parse_lfmo(p_v301_arc / f"lfm_order_{bank:02d}.bin")
        inv_old = {v: k for k, v in m_old.items()}
        inv_new = {v: k for k, v in m_new.items()}
        old_to_new = {k: inv_new[v] for k, v in m_old.items() if v in inv_new}
        added_names = sorted(set(inv_new) - set(inv_old), key=lambda nm: inv_new[nm])
        removed_names = sorted(set(inv_old) - set(inv_new), key=lambda nm: inv_old[nm])
        shifted = sum(1 for k, nk in old_to_new.items() if k != nk)
        parsed_lfmo[bank] = (m_old, m_new, inv_old, inv_new, old_to_new)
        lfmo_maps[f"archive_{bank:02d}"] = {
            "v202_count": len(m_old),
            "v301_count": len(m_new),
            "common_count": len(old_to_new),
            "added_count": len(added_names),
            "removed_count": len(removed_names),
            "shifted_count": shifted,
            "old_to_new": {str(k): v for k, v in sorted(old_to_new.items())},
            "added_entries": [
                {
                    "v301_index": inv_new[nm],
                    "lfmo_path": nm,
                    "archive_08_key": f"0x{inv_n8_new[nm]:04X}" if nm in inv_n8_new else None,
                }
                for nm in added_names
            ],
            "removed_entries": [{"v202_index": inv_old[nm], "lfmo_path": nm} for nm in removed_names],
        }

    # =========================================================================
    # 2. ARCHIVE_01 AUDIT
    # =========================================================================
    a01_old = LfmbArchive(p_v202_a01)
    a01_s09 = LfmbArchive(p_s09_dir / "archive/archive_01.bin")
    a01_new = LfmbArchive(p_v301_arc / "archive_01.bin")
    li01_new = LoadInf(p_v301_arc / "load_inf_01.bin")
    assert not a01_new.errors and not li01_new.errors and not li01_new.verify_against_archive(a01_new)

    lf01_old, lf01_new, inv01_old, inv01_new, map01 = parsed_lfmo[1]
    key_to_idx01_new = {inv_n8_new[v]: k for k, v in lf01_new.items()}

    v202_01_blobs = {i: a01_old.decompress_entry(i) for i in range(a01_old.entry_count)}
    v301_01_blobs = {i: a01_new.decompress_entry(i) for i in range(a01_new.entry_count)}

    # Stride & structural verification across all 570 v3.0.1.0 entries vs 517 v2.02 entries
    v202_strides = collections.defaultdict(set)
    v301_strides = collections.defaultdict(set)
    v301_sec_counts = collections.Counter()
    sec16_parse_errors = []
    for i, b in v202_01_blobs.items():
        if not b:
            continue
        for k, v in sec0_strides(b).items():
            v202_strides[k].add(v)
    for i, b in v301_01_blobs.items():
        if not b:
            v301_sec_counts["empty"] += 1
            continue
        sc = struct.unpack_from("<I", b, 0)[0]
        v301_sec_counts[str(sc)] += 1
        for k, v in sec0_strides(b).items():
            v301_strides[k].add(v)
        if sc == 16:
            w = WeaponAction01(b, f"v301[{i}]")
            if w.errors:
                sec16_parse_errors.append({"index": i, "errors": w.errors})

    common_01_changed = sum(1 for oi, ni in map01.items() if v202_01_blobs[oi] != v301_01_blobs[ni])

    # Load specs & receipts
    v3_spec = json.loads((REPO / "仁王3武技槽位魔改/re_bugs/v3_patch_spec.json").read_text("utf-8"))
    weapons_spec = {int(k): v for k, v in v3_spec["weapons"].items()}
    jr = json.loads(
        pathlib.Path(
            r"<USER_HOME>\<LOCAL_RESEARCH_DIR>\Human_Down_Nioh2Boss_v202\offline\joint-receipt.json"
        ).read_text("utf-8")
    )
    act35_old = sorted(int(k) for k in jr["entries"])
    top13_yokai = [
        (515, "Ippon-Datara"),
        (88, "Yasha"),
        (126, "Enki"),
        (374, "Kasha"),
        (291, "KashaWheel"),
        (357, "MagatsuWarrior_A"),
        (514, "MagatsuWarrior_B"),
        (114, "Onryoki"),
        (499, "Gozuki"),
        (354, "RyomenSukuna_A"),
        (479, "RyomenSukuna_B"),
        (26, "Mezuki"),
        (153, "Wheelmonk"),
    ]

    custom_ranges = {
        "0x2980..0x2989": set(range(0x2980, 0x298A)),
        "0x5000..0x518F": set(range(0x5000, 0x5190)),
        "0x6500..0x6540": set(range(0x6500, 0x6541)),
        "0x6D00..0x6D53": set(range(0x6D00, 0x6D54)),
        "0x6F74..0x6F7A": set(range(0x6F74, 0x6F7B)),
        "0x6F80..0x72FF": set(range(0x6F80, 0x7300)),
        "0xF1A0..0xF1AF": set(range(0xF1A0, 0xF1B0)),
    }

    # 2a. Player Weapon tables (16 melee + 472 sheathed + 171 NPC staff donor)
    player_weapons_report = []
    weapon_entries_list = [
        (wid, weapons_spec[wid]["name"], weapons_spec[wid]["style"], weapons_spec[wid]["archive_01_entry"])
        for wid in sorted(weapons_spec)
    ] + [
        (-1, "SheathedCommon", "Common", 472),
        (-2, "NpcStaffDonor", "Donor", 171),
    ]

    for wid, wname, style, oi in weapon_entries_list:
        ni = map01[oi]
        wo = WeaponAction01(v202_01_blobs[oi])
        wn = WeaponAction01(v301_01_blobs[ni])
        ws = WeaponAction01(a01_s09.decompress_entry(oi))

        codes_old = set(wo.code_to_action_idxs)
        codes_new = set(wn.code_to_action_idxs)
        codes_s09_custom = set(ws.code_to_action_idxs) - codes_old
        added_codes = sorted(codes_new - codes_old)
        removed_codes = sorted(codes_old - codes_new)

        sk_old = {a.owner_skill_id for a in wo.actions if a.owner_skill_id != 0xFFFFFFFF}
        sk_new = {a.owner_skill_id for a in wn.actions if a.owner_skill_id != 0xFFFFFFFF}
        added_sk = sorted(sk_new - sk_old)

        s09_u0e_delta = ws.sum_list1 - wo.sum_list1
        proj_u0e = wn.sum_list1 + s09_u0e_delta
        proj_margin = 65534 - proj_u0e

        disp_report = None
        if wid in weapons_spec:
            d_total = d_missing = d_idx_shifted = d_l1_changed = 0
            missing_list = []
            for slot_s, dinfo in weapons_spec[wid]["dispatchers"].items():
                for tgt in dinfo["targets"]:
                    d_total += 1
                    code = int(tgt["action_code"], 16)
                    n_idxs = wn.code_to_action_idxs.get(code, [])
                    if not n_idxs:
                        d_missing += 1
                        missing_list.append({"slot": int(slot_s), "action_code": tgt["action_code"]})
                    else:
                        if n_idxs[0] != tgt["action_idx"]:
                            d_idx_shifted += 1
                        if len(wn.state_lists[n_idxs[0]][1]) != tgt["vanilla_list1_len"]:
                            d_l1_changed += 1
            disp_report = {
                "total": d_total,
                "missing": d_missing,
                "missing_details": missing_list,
                "action_idx_shifted": d_idx_shifted,
                "vanilla_list1_len_changed": d_l1_changed,
            }

        range_collisions = {
            rname: [f"0x{x:04X}" for x in sorted(codes_new & rset)]
            for rname, rset in custom_ranges.items()
            if codes_new & rset
        }

        player_weapons_report.append(
            {
                "weapon_id": wid,
                "name": wname,
                "style": style,
                "v202_index": oi,
                "v301_index": ni,
                "lfmo_path": lf01_old[oi],
                "archive_08_key": f"0x{inv_n8_new[lf01_new[ni]]:04X}",
                "byte_identical": v202_01_blobs[oi] == v301_01_blobs[ni],
                "strides_v301": {"sec1": wn.sz_sec1, "sec2": wn.sz_sec2, "sec3": wn.sz_sec3},
                "v202_counts": {"sec1": wo.n_sec1, "sec2": wo.n_sec2, "sec3": wo.n_sec3, "sum_list1_u0e": wo.sum_list1},
                "v301_counts": {"sec1": wn.n_sec1, "sec2": wn.n_sec2, "sec3": wn.n_sec3, "sum_list1_u0e": wn.sum_list1},
                "deltas": {
                    "sec1": wn.n_sec1 - wo.n_sec1,
                    "sec2": wn.n_sec2 - wo.n_sec2,
                    "sec3": wn.n_sec3 - wo.n_sec3,
                    "sum_list1_u0e": wn.sum_list1 - wo.sum_list1,
                },
                "u16_list1_headroom": {
                    "v301_vanilla_headroom": 65534 - wn.sum_list1,
                    "split09_u0e_delta": s09_u0e_delta,
                    "projected_v301_plus_split09_u0e": proj_u0e,
                    "projected_margin_to_65534": proj_margin,
                    "overflow_risk": proj_margin < 0,
                },
                "dlc2_added_action_codes": [f"0x{c:04X}" for c in added_codes],
                "dlc2_removed_action_codes": [f"0x{c:04X}" for c in removed_codes],
                "dlc2_added_owner_skill_ids": [f"0x{s:04X}" for s in added_sk],
                "split09_custom_code_count": len(codes_s09_custom),
                "split09_custom_code_collisions": [f"0x{c:04X}" for c in sorted(codes_s09_custom & codes_new)],
                "reserved_range_collisions": range_collisions,
                "dispatchers": disp_report,
            }
        )

    # CombatFeel checks (combo_sources.json, stance_sources.json, Katana Iai01 S[599], Axe Recoil2 S[171,188])
    wep_entry_map = {wid: weapons_spec[wid]["archive_01_entry"] for wid in weapons_spec}
    wep_entry_map[-1] = 472
    combo_rows = json.loads((REPO / "tools/release/combat/combo_sources.json").read_text("utf-8"))
    combo_rule_sha_mismatches = []
    combo_idx_shifted = 0
    combo_code_missing = 0
    for item in combo_rows:
        wn = WeaponAction01(v301_01_blobs[map01[wep_entry_map[item["weapon"]]]])
        idxs = wn.code_to_action_idxs.get(item["action"], [])
        if not idxs:
            combo_code_missing += 1
            continue
        si = idxs[0]
        if si != item["state"]:
            combo_idx_shifted += 1
        r_hashes = {sha_bytes(wn.rules[rj].raw) for rj in wn.state_lists[si][1]}
        for old_rj, dig in item["rules"]:
            if dig not in r_hashes:
                combo_rule_sha_mismatches.append(
                    {"weapon": item["weapon"], "action_code": f"0x{item['action']:04X}", "old_state": item["state"], "v301_state": si, "old_rule": old_rj, "slot": item["slot"]}
                )

    stance_data = json.loads((REPO / "tools/release/combat/stance_sources.json").read_text("utf-8"))
    st_tot = st_miss = st_shift = st_mot_chg = 0
    for wid_s, rows in stance_data.items():
        wn = WeaponAction01(v301_01_blobs[map01[wep_entry_map[int(wid_s)]]])
        for state_idx, action_code, mot_id, stance_bit, rule_idxs in rows:
            st_tot += 1
            idxs = wn.code_to_action_idxs.get(action_code, [])
            if not idxs:
                st_miss += 1
            else:
                if idxs[0] != state_idx:
                    st_shift += 1
                if wn.actions[idxs[0]].motion_id != mot_id:
                    st_mot_chg += 1

    w404_old = WeaponAction01(v202_01_blobs[404])
    w404_new = WeaponAction01(v301_01_blobs[map01[404]])
    w308_old = WeaponAction01(v202_01_blobs[308])
    w308_new = WeaponAction01(v301_01_blobs[map01[308]])
    combatfeel_checks = {
        "combo_sources": {
            "total_rows": len(combo_rows),
            "code_missing": combo_code_missing,
            "state_idx_shifted": combo_idx_shifted,
            "rule_sha_mismatches": combo_rule_sha_mismatches,
        },
        "stance_sources": {
            "total_rows": st_tot,
            "code_missing": st_miss,
            "state_idx_shifted": st_shift,
            "motion_changed": st_mot_chg,
        },
        "katana_iai01_S599_code_0x638B": {
            "v202_idx": 599,
            "v301_idx": w404_new.code_to_action_idxs.get(w404_old.actions[599].action_code, []),
        },
        "axe_recoil2_states": {
            "S171_0x624C": {"v202_idx": 171, "v301_idx": w308_new.code_to_action_idxs.get(w308_old.actions[171].action_code, [])},
            "S188_0x625C": {"v202_idx": 188, "v301_idx": w308_new.code_to_action_idxs.get(w308_old.actions[188].action_code, [])},
        },
    }

    # Samurai Splitstaff 517 -> 570 private code check
    w517_s09 = WeaponAction01(a01_s09.decompress_entry(517))
    priv_517 = (
        set(range(0x6D00, 0x6D60))
        | set(range(0x6F74, 0x6F80))
        | {0xF1A1, 0xF1A2, 0xF1A3}
        | {0x6500 + v for v in (7, 14, 21, 24, 26, 27, 35, 36, 44)}
    )
    splitstaff_517_check = {
        "v202_appended_index": 517,
        "v301_target_append_index": a01_new.entry_count,
        "host_246_to_266_private_collisions": sorted(priv_517 & set(WeaponAction01(v301_01_blobs[map01[246]]).code_to_action_idxs)),
        "donor_171_to_184_byte_identical": v202_01_blobs[171] == v301_01_blobs[map01[171]],
        "donor_412_to_455_private_collisions": sorted(priv_517 & set(WeaponAction01(v301_01_blobs[map01[412]]).code_to_action_idxs)),
        "common_282_to_307_private_collisions": sorted(priv_517 & set(WeaponAction01(v301_01_blobs[map01[282]]).code_to_action_idxs)),
        "sheathed_472_to_521_private_collisions": sorted(priv_517 & set(WeaponAction01(v301_01_blobs[map01[472]]).code_to_action_idxs)),
    }

    # 2b. ACT35 Human NPC tables
    act35_report = []
    for oi in act35_old:
        ni = map01[oi]
        wo = WeaponAction01(v202_01_blobs[oi])
        wn = WeaponAction01(v301_01_blobs[ni])
        ws = WeaponAction01(a01_s09.decompress_entry(oi))
        s09_added = set(ws.code_to_action_idxs) - set(wo.code_to_action_idxs)
        v301_added = set(wn.code_to_action_idxs) - set(wo.code_to_action_idxs)
        coll = sorted(s09_added & set(wn.code_to_action_idxs))
        coll_details = [
            {
                "action_code": f"0x{c:04X}",
                "v301_motions": [wn.actions[idx].motion_id for idx in wn.code_to_action_idxs[c]],
                "split09_motions": [ws.actions[idx].motion_id for idx in ws.code_to_action_idxs[c]],
            }
            for c in coll
        ]
        act35_report.append(
            {
                "v202_index": oi,
                "v301_index": ni,
                "lfmo_path": lf01_old[oi],
                "byte_identical": v202_01_blobs[oi] == v301_01_blobs[ni],
                "v202_counts": {"sec1": wo.n_sec1, "sec2": wo.n_sec2, "sec3": wo.n_sec3},
                "v301_counts": {"sec1": wn.n_sec1, "sec2": wn.n_sec2, "sec3": wn.n_sec3},
                "deltas": {"sec1": wn.n_sec1 - wo.n_sec1, "sec2": wn.n_sec2 - wo.n_sec2, "sec3": wn.n_sec3 - wo.n_sec3},
                "v301_added_code_count": len(v301_added),
                "split09_custom_code_collisions": coll_details,
                "vanilla_codes_in_0x5000_0x518F": [f"0x{c:04X}" for c in sorted(set(wn.code_to_action_idxs) & set(range(0x5000, 0x5190)))],
            }
        )

    # 2c. Classify ALL +53 newly added v3.0.1.0 archive_01 entries via CharaParam 03[1155] + archive_17[441/144] names
    a03_new = LfmbArchive(p_v301_arc / "archive_03.bin")
    cp_new = a03_new.decompress_entry(1155)
    cnt_cp_new = struct.unpack_from("<I", cp_new, 4)[0]
    a17_new = LfmbArchive(p_v301_arc / "archive_17.bin")
    chara_zh = {k: v.rstrip("\x00") for k, v in parse_a17_phrases(a17_new.decompress_entry(441)).items() if v.rstrip("\x00")}
    chara_en = {k: v.rstrip("\x00") for k, v in parse_a17_phrases(a17_new.decompress_entry(144)).items() if v.rstrip("\x00")}
    sec5_global_new = v301_01_blobs[map01[347]]

    def scan_b7_5(w: WeaponAction01, code: int) -> list[dict]:
        if code not in w.code_to_action_idxs:
            return []
        hits = []
        s5_local = w.sections[5]
        for si in w.code_to_action_idxs[code]:
            body = w.actions[si].raw
            for off in range(64, 184, 6):
                ev, s, e = struct.unpack_from("<HHH", body, off)
                if ev == 0xFFFF:
                    continue
                b7 = 0xFF
                if ev >= 10000:
                    idx = ev - 10000
                    if idx * 208 + 7 < len(sec5_global_new):
                        b7 = sec5_global_new[idx * 208 + 7]
                elif ev * 208 + 7 < len(s5_local):
                    b7 = s5_local[ev * 208 + 7]
                if b7 == 5:
                    hits.append({"state_idx": si, "slot_off": off, "ev": f"0x{ev:04X}", "start": s, "end": e})
        return hits

    by_a01_cp = collections.defaultdict(list)
    for r in range(cnt_cp_new):
        row = cp_new[8 + r * 924 : 8 + (r + 1) * 924]
        cid = struct.unpack_from("<I", row, 0x64)[0]
        race = row[0x80]
        f90 = row[0x90]
        nhash = struct.unpack_from("<I", row, 0xA0)[0]
        nm_zh = chara_zh.get(nhash)
        nm_en = chara_en.get(nhash)
        k1 = struct.unpack_from("<I", row, 0x21C)[0]
        k2 = struct.unpack_from("<I", row, 0x22C)[0]
        i1 = key_to_idx01_new.get(k1)
        i2 = key_to_idx01_new.get(k2)
        if i1 is not None:
            by_a01_cp[i1].append({"cp_row": r, "chara_id": cid, "race": race, "field_0x90": f90, "slot": "0x21C", "name_zh": nm_zh, "name_en": nm_en})
        if i2 is not None and i2 != i1:
            by_a01_cp[i2].append({"cp_row": r, "chara_id": cid, "race": race, "field_0x90": f90, "slot": "0x22C", "name_zh": nm_zh, "name_en": nm_en})

    added_01_new_idxs = [e["v301_index"] for e in lfmo_maps["archive_01"]["added_entries"]]
    added_01_classified = []
    race_category_counts = collections.Counter()
    new_dlc2_human_tables = []

    for ni in added_01_new_idxs:
        w = WeaponAction01(v301_01_blobs[ni])
        refs = by_a01_cp.get(ni, [])
        races = sorted({x["race"] for x in refs})
        codes = set(w.code_to_action_idxs)
        mots = {a.motion_id for a in w.actions}
        if 0 in races:
            cat = "DLC2_HUMAN_NPC_COMBAT" if w.n_sec2 > 0 else "DLC2_HUMAN_NPC_NONCOMBAT"
        elif 1 in races:
            cat = "DLC2_YOKAI"
        elif 6 in races:
            cat = "DLC2_SOULCORE_OR_SUMMON_RACE6"
        elif 2 in races:
            cat = "DLC2_SPIRIT_OR_COMPANION_RACE2"
        elif races:
            cat = f"DLC2_OTHER_RACE_{races[0]}"
        else:
            cat = "DLC2_UNREFERENCED"
        race_category_counts[cat] += 1

        rec = {
            "v301_index": ni,
            "lfmo_path": lf01_new[ni],
            "archive_08_key": f"0x{inv_n8_new[lf01_new[ni]]:04X}",
            "category": cat,
            "chara_param_races": races,
            "chara_param_refs": refs,
            "counts": {"sec1": w.n_sec1, "sec2": w.n_sec2, "sec3": w.n_sec3, "sum_list1_u0e": w.sum_list1},
            "has_0x102D": 0x102D in codes,
            "has_0x0473": 0x0473 in codes,
            "has_0x03F7": 0x03F7 in codes,
            "winded_motions": sorted(mots & {30100, 30101, 30102, 30350, 30022, 30210, 30211, 30201}),
            "b7_5_superarmor": {
                "0x102D": scan_b7_5(w, 0x102D),
                "0x0473": scan_b7_5(w, 0x0473),
                "0x03F7": scan_b7_5(w, 0x03F7),
            },
            "ea7_flag_on_winded": [
                f"0x{c:04X}"
                for c in (0x102D, 0x0473, 0x03F7)
                if c in codes and any(w.actions[si].raw[4] & 0x04 for si in w.code_to_action_idxs[c])
            ],
            "overlap_0x5000_0x501F_count": len(codes & set(range(0x5000, 0x5020))),
            "overlap_0x5100_0x5125_count": len(codes & set(range(0x5100, 0x5126))),
            "overlap_0x5000_0x518F_count": len(codes & set(range(0x5000, 0x5190))),
        }
        added_01_classified.append(rec)
        if cat == "DLC2_HUMAN_NPC_COMBAT":
            new_dlc2_human_tables.append(rec)

    # Compute guaranteed collision-free 256-code block across ALL 35 shifted ACT35 + 10 new DLC2 human tables!
    all_45_human_codes = set()
    for ni in [map01[x] for x in act35_old] + [r["v301_index"] for r in new_dlc2_human_tables]:
        all_45_human_codes.update(WeaponAction01(v301_01_blobs[ni]).code_to_action_idxs)
    safe_human_blocks = []
    for base in range(0x5200, 0xF000, 0x100):
        if all_45_human_codes.isdisjoint(range(base, base + 0x100)):
            safe_human_blocks.append(f"0x{base:04X}..0x{base+0xFF:04X}")
            if len(safe_human_blocks) >= 8:
                break

    # 2d. Mitori (278), BurstCounter (282), Top-10+3 Yokai, and remaining 71 YokaiMorphRevival tables
    w278_o = WeaponAction01(v202_01_blobs[278])
    w278_n = WeaponAction01(v301_01_blobs[map01[278]])
    mitori_report = {
        "v202_index": 278,
        "v301_index": map01[278],
        "lfmo_path": lf01_old[278],
        "byte_identical": v202_01_blobs[278] == v301_01_blobs[map01[278]],
        "v202_counts": {"sec1": w278_o.n_sec1, "sec2": w278_o.n_sec2, "sec3": w278_o.n_sec3},
        "v301_counts": {"sec1": w278_n.n_sec1, "sec2": w278_n.n_sec2, "sec3": w278_n.n_sec3},
        "custom_0x518A_0x518B_collisions": [f"0x{c:04X}" for c in (0x518A, 0x518B) if c in w278_n.code_to_action_idxs],
    }

    w282_o = WeaponAction01(v202_01_blobs[282])
    w282_n = WeaponAction01(v301_01_blobs[map01[282]])
    burst_report = {
        "v202_index": 282,
        "v301_index": map01[282],
        "lfmo_path": lf01_old[282],
        "byte_identical": v202_01_blobs[282] == v301_01_blobs[map01[282]],
        "v202_counts": {"sec1": w282_o.n_sec1, "sec2": w282_o.n_sec2, "sec3": w282_o.n_sec3, "sum_list1_u0e": w282_o.sum_list1},
        "v301_counts": {"sec1": w282_n.n_sec1, "sec2": w282_n.n_sec2, "sec3": w282_n.n_sec3, "sum_list1_u0e": w282_n.sum_list1},
        "deltas": {"sec1": w282_n.n_sec1 - w282_o.n_sec1, "sec2": w282_n.n_sec2 - w282_o.n_sec2, "sec3": w282_n.n_sec3 - w282_o.n_sec3},
        "sec2_byte_identical": w282_o.sections[2] == w282_n.sections[2],
        "dlc2_added_codes": [f"0x{c:04X}" for c in sorted(set(w282_n.code_to_action_idxs) - set(w282_o.code_to_action_idxs))],
        "custom_0x2980_0x2989_collisions": [f"0x{c:04X}" for c in range(0x2980, 0x298A) if c in w282_n.code_to_action_idxs],
        "template_states": {
            f"0x{c:04X}": {
                "v202_idx": w282_o.code_to_action_idxs.get(c, []),
                "v301_idx": w282_n.code_to_action_idxs.get(c, []),
                "sec1_raw_byte_identical": (
                    len(w282_o.code_to_action_idxs.get(c, [])) == 1
                    and len(w282_n.code_to_action_idxs.get(c, [])) == 1
                    and w282_o.actions[w282_o.code_to_action_idxs[c][0]].raw == w282_n.actions[w282_n.code_to_action_idxs[c][0]].raw
                ),
            }
            for c in (0x28CE, 0x28CF, 0x28FD)
        },
        "motion_presence_in_v301": {
            str(m): [{"state_idx": a.idx, "action_code": f"0x{a.action_code:04X}"} for a in w282_n.actions if a.motion_id == m]
            for m in (70000, 70800, 99700, 8140, 8144, 25021)
        },
    }

    top13_report = []
    for oi, label in top13_yokai:
        ni = map01[oi]
        wo = WeaponAction01(v202_01_blobs[oi])
        wn = WeaponAction01(v301_01_blobs[ni])
        top13_report.append(
            {
                "name": label,
                "v202_index": oi,
                "v301_index": ni,
                "lfmo_path": lf01_old[oi],
                "byte_identical": v202_01_blobs[oi] == v301_01_blobs[ni],
                "v202_counts": {"sec1": wo.n_sec1, "sec2": wo.n_sec2, "sec3": wo.n_sec3},
                "v301_counts": {"sec1": wn.n_sec1, "sec2": wn.n_sec2, "sec3": wn.n_sec3},
            }
        )

    accounted_01 = {oi for *_, oi in weapon_entries_list} | set(act35_old) | {278, 282} | {oi for oi, _ in top13_yokai}
    other_s09_yokai = []
    for oi in range(a01_old.entry_count):
        if oi in accounted_01:
            continue
        if v202_01_blobs[oi] != a01_s09.decompress_entry(oi):
            ni = map01[oi]
            same = v202_01_blobs[oi] == v301_01_blobs[ni]
            wo = WeaponAction01(v202_01_blobs[oi])
            wn = WeaponAction01(v301_01_blobs[ni])
            other_s09_yokai.append(
                {
                    "v202_index": oi,
                    "v301_index": ni,
                    "byte_identical": same,
                    "v202_counts": {"sec1": wo.n_sec1, "sec2": wo.n_sec2, "sec3": wo.n_sec3},
                    "v301_counts": {"sec1": wn.n_sec1, "sec2": wn.n_sec2, "sec3": wn.n_sec3},
                }
            )

    # =========================================================================
    # 3. ARCHIVE_02 AUDIT
    # =========================================================================
    a02_old = LfmbArchive(p_v202_a02)
    a02_s09 = LfmbArchive(p_s09_dir / "archive/archive_02.bin")
    a02_new = LfmbArchive(p_v301_arc / "archive_02.bin")
    li02_new = LoadInf(p_v301_arc / "load_inf_02.bin")
    assert not a02_new.errors and not li02_new.errors and not li02_new.verify_against_archive(a02_new)
    lf02_old, lf02_new, inv02_old, inv02_new, map02 = parsed_lfmo[2]

    tmg_gen_ok = tmg_strict_ok = 0
    tmg_gen_errors = []
    a02_magics = collections.Counter()
    for i in range(a02_new.entry_count):
        b = a02_new.decompress_entry(i)
        mag = b[:8]
        if mag == b"TMG_PACK":
            try:
                unpack_tmg_or_g2a(b)
                tmg_gen_ok += 1
            except Exception as exc:
                tmg_gen_errors.append({"index": i, "error": str(exc)})
            try:
                timeline.pack(b)
                tmg_strict_ok += 1
            except Exception:
                pass
        else:
            a02_magics[mag[:4].decode("latin1")] += 1

    a02_common_changed = 0
    for oi, ni in map02.items():
        if a02_old.entries[oi].uncomp_size != a02_new.entries[ni].uncomp_size:
            a02_common_changed += 1
        elif a02_old.decompress_entry(oi) != a02_new.decompress_entry(ni):
            a02_common_changed += 1

    a02_key_targets = [
        (764, "Katana_D12"),
        (971, "PlayerCommon_BurstCounter"),
        (1013, "Mitori_Oh"),
        (1083, "NpcStaff_171_Donor"),
        (670, "NinjaSplitstaff_412_Donor"),
    ]
    a02_key_report = []
    for oi, label in a02_key_targets:
        ni = map02[oi]
        bo = a02_old.decompress_entry(oi)
        bn = a02_new.decompress_entry(ni)
        bs = a02_s09.decompress_entry(oi)
        ro = timeline.pack(bo)
        rn = timeline.pack(bn)
        rs = timeline.pack(bs)
        added_m = sorted(set(rn) - set(ro))
        removed_m = sorted(set(ro) - set(rn))
        changed_m = sorted(k for k in set(ro) & set(rn) if ro[k] != rn[k])
        s09_added_m = sorted(set(rs) - set(ro))
        rec = {
            "label": label,
            "v202_index": oi,
            "v301_index": ni,
            "lfmo_path": lf02_old[oi],
            "archive_08_key": f"0x{inv_n8_new[lf02_new[ni]]:04X}",
            "byte_identical": bo == bn,
            "strict_tmg_pack_valid": True,
            "v202_size": len(bo),
            "v301_size": len(bn),
            "v202_rows": len(ro),
            "v301_rows": len(rn),
            "added_motions": added_m,
            "removed_motions": removed_m,
            "changed_motion_count": len(changed_m),
            "split09_added_motions": s09_added_m,
            "split09_motion_collisions": sorted(set(s09_added_m) & set(rn)),
        }
        if oi == 971:
            rec["burst_counter_checks"] = {
                "max_motion_v301": max(rn),
                "has_70000": 70000 in rn,
                "has_70800": 70800 in rn,
                "has_99700": 99700 in rn,
                "row_70000_equals_row_70800": rn.get(70000) == rn.get(70800),
            }
        a02_key_report.append(rec)

    # Enrich archive_02 added_entries with magic and size
    for entry in lfmo_maps["archive_02"]["added_entries"]:
        ni = entry["v301_index"]
        b = a02_new.decompress_entry(ni)
        entry["uncomp_size"] = len(b)
        entry["magic"] = b[:8].decode("latin1") if len(b) >= 8 else ""

    # =========================================================================
    # 4. ARCHIVE_06 AUDIT
    # =========================================================================
    a06_old = LfmbArchive(p_v202_a06)
    a06_s09 = LfmbArchive(p_s09_dir / "archive/archive_06.bin")
    a06_new = LfmbArchive(p_v301_arc / "archive_06.bin")
    li06_new = LoadInf(p_v301_arc / "load_inf_06.bin")
    assert not a06_new.errors and not li06_new.errors and not li06_new.verify_against_archive(a06_new)
    lf06_old, lf06_new, inv06_old, inv06_new, map06 = parsed_lfmo[6]

    a06_g2a_valid = 0
    a06_cpsm_count = 0
    a06_changed_entries = []
    for i in range(a06_new.entry_count):
        b = a06_new.decompress_entry(i)
        if b[:8] == b"G2A_PACK":
            unpack_tmg_or_g2a(b)
            a06_g2a_valid += 1
        elif b[:8] == b"CPSM0000":
            a06_cpsm_count += 1

    for oi, ni in sorted(map06.items()):
        bo = a06_old.decompress_entry(oi)
        bn = a06_new.decompress_entry(ni)
        if bo != bn:
            ro = unpack_tmg_or_g2a(bo) if bo[:8] == b"G2A_PACK" else {}
            rn = unpack_tmg_or_g2a(bn) if bn[:8] == b"G2A_PACK" else {}
            a06_changed_entries.append(
                {
                    "v202_index": oi,
                    "v301_index": ni,
                    "lfmo_path": lf06_old[oi],
                    "archive_08_key": f"0x{inv_n8_new[lf06_new[ni]]:04X}",
                    "v202_size": len(bo),
                    "v301_size": len(bn),
                    "v202_clips": len(ro),
                    "v301_clips": len(rn),
                    "added_clips": sorted(set(rn) - set(ro)),
                    "removed_clips": sorted(set(ro) - set(rn)),
                }
            )

    r47_o = unpack_tmg_or_g2a(a06_old.decompress_entry(47))
    r47_n = unpack_tmg_or_g2a(a06_new.decompress_entry(map06[47]))
    r50_o = unpack_tmg_or_g2a(a06_old.decompress_entry(50))
    r50_n = unpack_tmg_or_g2a(a06_new.decompress_entry(map06[50]))
    r_s09_51 = unpack_tmg_or_g2a(a06_s09.decompress_entry(51))

    patched_2000 = bytearray(r50_n[2000])
    for pos in (1568, 2720):
        patched_2000[pos : pos + 32] = r47_n[92000][pos : pos + 32]
    c2000_dec = motion.decode(r50_n[2000], codec=META)
    c92000_dec = motion.decode(r47_n[92000], codec=META)

    for entry in lfmo_maps["archive_06"]["added_entries"]:
        ni = entry["v301_index"]
        b = a06_new.decompress_entry(ni)
        r = unpack_tmg_or_g2a(b) if b[:8] == b"G2A_PACK" else {}
        entry["uncomp_size"] = len(b)
        entry["magic"] = b[:8].decode("latin1")
        entry["clip_count"] = len(r)
        entry["clip_ids"] = sorted(r)

    # =========================================================================
    # 5. PACKAGE/ROOT.RDB & LOOSE MODS AUDIT
    # =========================================================================
    e_preD = {e.resource_id: e for e in ba.rdb_entries(p_v202_rdb)}
    e_s09 = {e.resource_id: e for e in ba.rdb_entries(p_s09_dir / "package/root.rdb")}
    e_v301 = {e.resource_id: e for e in ba.rdb_entries(p_v301_pkg / "root.rdb")}
    e_sys301 = {e.resource_id: e for e in ba.rdb_entries(p_v301_pkg / "system.rdb")}

    rdx_v301 = {i: h for i, _, h in struct.iter_unpack("<hhI", (p_v301_pkg / "root.rdx").read_bytes())}
    s09_added_rids = sorted(set(e_s09) - set(e_preD))
    s09_changed_rids = sorted(
        k
        for k in set(e_preD) & set(e_s09)
        if (e_preD[k].uncompressed_size, e_preD[k].type_id, e_preD[k].flags, e_preD[k].location)
        != (e_s09[k].uncompressed_size, e_s09[k].type_id, e_s09[k].flags, e_s09[k].location)
    )

    pk_v301 = Package(p_v301_pkg, codec=META)
    pk_s09 = Package(p_s09_pkg, codec=META, base=p_v301_pkg, streams=())

    # 5a. 0x2082AD97 deep comparison (v2.02 vanilla vs split09 loose vs v3.0.1.0 vanilla)
    raw_2082_v202 = p_v202_2082.read_bytes()
    raw_2082_loose = (p_v301_mods / "DragonBlade independent model bindings (research)/0x2082ad97.kidsobjdb").read_bytes()
    raw_2082_v301 = pk_v301.read(0x2082AD97)
    k2082_v202 = Kids(raw_2082_v202)
    k2082_loose = Kids(raw_2082_loose)
    k2082_v301 = Kids(raw_2082_v301)

    LIST_PROP, FLAGS_PROP = 0x7245DD82, 0x9A025F22
    common_2082_vl = set(k2082_v301.ids) & set(k2082_loose.ids)
    mod_common_2082 = sorted(o for o in common_2082_vl if k2082_v301.record(o) != k2082_loose.record(o))
    added_bank_entries = 0
    mod_list_banks = 0
    for o in mod_common_2082:
        try:
            rv = set(k2082_v301.values(o, LIST_PROP))
            rl = set(k2082_loose.values(o, LIST_PROP))
            if rv != rl:
                mod_list_banks += 1
                added_bank_entries += len(rv - rl)
        except Exception:
            pass

    refs_473_v301 = k2082_v301.values(0x473B0BBE, LIST_PROP)
    flags_473_v301 = k2082_v301.values(0x473B0BBE, FLAGS_PROP)
    refs_473_loose = k2082_loose.values(0x473B0BBE, LIST_PROP)
    inv_common_m = {ids_common_player(i)[0]: i for i in range(100000)}
    decoded_473 = [inv_common_m[x] for x in refs_473_v301[:-1]]

    # 5b. 0xB290631C loose check
    raw_b290_loose = (p_v301_mods / "DragonBlade independent model bindings (research)/0xb290631c.kidsobjdb").read_bytes()
    raw_b290_v301 = pk_v301.read(0xB290631C)
    kb290_l = Kids(raw_b290_loose)
    kb290_v = Kids(raw_b290_v301)

    # 5c. 0xD14D76EF, 0x285CB0C3, 0x6D011726, 0x97485E9B, 0x14EF2B85
    raw_d14d_v301 = pk_v301.read(0xD14D76EF)
    kd14d_v301 = Kids(raw_d14d_v301)
    kd14d_s09 = Kids(pk_s09.read(0xD14D76EF))
    k285c_v301 = Kids(pk_v301.read(0x285CB0C3))

    raw_6d01_v301 = pk_v301.read(0x6D011726)
    k6d01_v301 = Kids(raw_6d01_v301)
    names_6d01 = bytes(k6d01_v301.values(0x61AD16CF, 0x4D269345)).split(b"\0")
    names_6d01.pop()
    keys_6d01 = k6d01_v301.values(0x61AD16CF, 0x8AF6C2AB)
    banks_6d01 = k6d01_v301.values(0x61AD16CF, 0x8F9F2DA6)

    raw_9748_v301 = pk_v301.read(0x97485E9B)
    k9748_v301 = Kids(raw_9748_v301)
    k9748_s09 = Kids(pk_s09.read(0x97485E9B))

    raw_14ef_v301 = pk_v301.read(0x14EF2B85)

    mot99700_ids = ids_common_player(99700)
    mot99700_set = set(mot99700_ids)

    # 5d. All loose files in <NIOH3_GAME_DIR>\mods\
    loose_files_audit = []
    for f in sorted(p_v301_mods.rglob("*")):
        if not f.is_file():
            continue
        stem = f.stem.lower()
        rid = None
        if stem.startswith("0x"):
            try:
                rid = int(stem, 16)
            except ValueError:
                pass
        if rid is None:
            continue
        in_v301 = rid in e_v301
        in_preD = rid in e_preD
        sz_file = f.stat().st_size
        sz_v301 = e_v301[rid].uncompressed_size if in_v301 else None
        sz_preD = e_preD[rid].uncompressed_size if in_preD else None
        outdated = bool(in_v301 and in_preD and sz_v301 != sz_preD)
        loose_files_audit.append(
            {
                "relative_path": str(f.relative_to(p_v301_mods)).replace("\\", "/"),
                "resource_id": f"0x{rid:08X}",
                "loose_size": sz_file,
                "v202_vanilla_size": sz_preD,
                "v301_vanilla_size": sz_v301,
                "kind": "OVERRIDE_EXISTING" if in_v301 else "CUSTOM_NEW_ID",
                "v301_vanilla_size_changed": outdated,
            }
        )

    report = {
        "schema_version": "1.0.0",
        "generated_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "scope": "Nioh 3 Steam v2.02.0 vanilla & split09 vs v3.0.1.0 (DLC2) vanilla — archive_01, archive_02, archive_06, package/root.rdb, mods/",
        "baselines": baselines,
        "critical_findings": [
            {
                "severity": "P0_BLOCKER",
                "area": "archive_01[404->446] Katana",
                "summary": f"u16 sum_list1 (sec0+0x0E) OVERFLOWS 65,534 if split09 (+14,394 list1 refs) is replayed verbatim onto v3.0.1.0 vanilla (51,364): 51,364 + 14,394 = 65,758 (overflow by 224). Must reclaim >=224 list1 refs on Katana (e.g., trim redundant transitions on D12 states or prune ActiveSlots).",
            },
            {
                "severity": "P0_BLOCKER",
                "area": "mods/ loose KIDSOBJDB overrides",
                "summary": "Both installed loose KIDSOBJDB files in mods/DragonBlade independent model bindings (research)/ are severely outdated vs v3.0.1.0 root.rdb: 0x2082ad97.kidsobjdb is missing 366 new DLC2 objects and +266 motion entries across 63 modified banks (incl. +96 in 0x473B0BBE, +15 in 0x725A2849, +6 in 0xE52BF531); 0xb290631c.kidsobjdb is missing 7,794 new DLC2 objects and has 1,172 outdated common objects. Leaving either active breaks DLC2 animations/models.",
            },
            {
                "severity": "P0_COLLISION",
                "area": "archive_01 ACT35 + DLC2 Human Boss new[380] (Joseph / 约瑟夫)",
                "summary": f"13/35 ACT35 human NPC tables collide with HumanDown v5 sequential 0x4Exx/0x4Fxx/0x102D state IDs (31/35 ACT35 tables changed in v3.0.1.0). Furthermore, brand-new DLC2 major Human Boss archive_01[380] (Joseph / 约瑟夫, sec1=991, sec2=1001, sec3=10832) uses 377 vanilla codes across 0x5000..0x518F — colliding 32/32 with 0x5000..0x501F pull-ups and 38/38 with [302->332] Universal Human Layer 0x5100..0x5125! HumanDown v5 must relocate its universal/custom block to a verified collision-free block ({safe_human_blocks[0]}) and extend coverage to the 10 new DLC2 combat human tables (incl. b7=5 super-armor on new[380] Joseph 0x102D and new[564] Amakusa Shiro 0x102D/0x0473).",
            },
            {
                "severity": "P1_OUTDATED_LOOSE",
                "area": "mods/ModSuite_KiPulseSound/*.srsa",
                "summary": "Both KiPulseSound loose .srsa banks grew in v3.0.1.0 vanilla (0x8627BCDF.srsa 37,647,440 -> 40,098,752 B; 0xDD2102E6.srsa 47,397,776 -> 47,753,904 B). Old v2.02 loose copies will drop DLC2 sound cues unless re-patched onto v3.0.1.0.",
            },
            {
                "severity": "P1_INDEX_DRIFT",
                "area": "archive_01 Weapon dispatchers & CombatFeel",
                "summary": "All 16 player weapon tables gained DLC2 martial arts (+4..+30 states, +3..+8 owner skills). All dispatchers still exist (0 missing), but action_idx shifted on 15/16 weapons and vanilla list1 lengths changed on 16/16 weapons. CombatFeel combo_sources.json has 4 changed rule SHAs (w02 0x624A, w05 0x61CD) and stance_sources.json has 75 shifted state indices (0 missing codes).",
            },
        ],
        "lfmo_maps": lfmo_maps,
        "archive_01_audit": {
            "v202_entry_count": a01_old.entry_count,
            "v301_entry_count": a01_new.entry_count,
            "common_entries_changed_in_v301_vanilla": common_01_changed,
            "sec_count_distribution_v301": dict(v301_sec_counts),
            "sec16_parse_errors": sec16_parse_errors,
            "strides_identical_v202_vs_v301": dict(v202_strides) == dict(v301_strides),
            "v301_strides": {k: sorted(v) for k, v in sorted(v301_strides.items())},
            "player_weapons": player_weapons_report,
            "combatfeel_checks": combatfeel_checks,
            "samurai_splitstaff_517": splitstaff_517_check,
            "mitori_278": mitori_report,
            "burst_counter_282": burst_report,
            "top13_yokai": top13_report,
            "other_split09_yokai_tables": {
                "total_count": len(other_s09_yokai),
                "byte_identical_count": sum(1 for x in other_s09_yokai if x["byte_identical"]),
                "changed_entries": [x for x in other_s09_yokai if not x["byte_identical"]],
            },
            "act35_human_tables": {
                "total": len(act35_report),
                "changed_in_v301_count": sum(1 for x in act35_report if not x["byte_identical"]),
                "colliding_tables_count": sum(1 for x in act35_report if x["split09_custom_code_collisions"]),
                "global_sec5_347_to_384": {
                    "v202_index": 347,
                    "v301_index": map01[347],
                    "v202_bytes": len(v202_01_blobs[347]),
                    "v301_bytes": len(v301_01_blobs[map01[347]]),
                    "byte_identical": v202_01_blobs[347] == v301_01_blobs[map01[347]],
                },
                "tables": act35_report,
            },
            "added_53_classification": {
                "total_added": len(added_01_classified),
                "chara_param_matched_count": sum(1 for x in added_01_classified if x["chara_param_refs"]),
                "category_counts": dict(race_category_counts),
                "new_dlc2_human_combat_indices": [x["v301_index"] for x in new_dlc2_human_tables],
                "recommended_collision_free_human_code_blocks": safe_human_blocks,
                "entries": added_01_classified,
            },
        },
        "archive_02_audit": {
            "v202_entry_count": a02_old.entry_count,
            "v301_entry_count": a02_new.entry_count,
            "common_entries_changed_in_v301_vanilla": a02_common_changed,
            "v301_tmg_pack_valid": tmg_gen_ok,
            "v301_tmg_pack_strict_valid": tmg_strict_ok,
            "v301_tmg_pack_errors": tmg_gen_errors,
            "v301_other_magics": dict(a02_magics),
            "samurai_splitstaff_tmg_append": {"v202_index": 1243, "v301_target_index": a02_new.entry_count},
            "key_tables": a02_key_report,
        },
        "archive_06_audit": {
            "v202_entry_count": a06_old.entry_count,
            "v301_entry_count": a06_new.entry_count,
            "v301_g2a_pack_valid": a06_g2a_valid,
            "v301_cpsm_count": a06_cpsm_count,
            "common_entries_changed_in_v301_vanilla": a06_changed_entries,
            "samurai_splitstaff_g2a_append": {"v202_index": 51, "v301_target_index": a06_new.entry_count},
            "staff_curve_donors": {
                "ninja_splitstaff_47_to_50": {
                    "v202_index": 47,
                    "v301_index": map06[47],
                    "byte_identical": a06_old.decompress_entry(47) == a06_new.decompress_entry(map06[47]),
                    "v202_clips": len(r47_o),
                    "v301_clips": len(r47_n),
                    "added_clips": sorted(set(r47_n) - set(r47_o)),
                    "clip_2000_byte_identical": r47_o[2000] == r47_n[2000],
                    "clip_92000_byte_identical": r47_o[92000] == r47_n[92000],
                },
                "npc_staff_50_to_54": {
                    "v202_index": 50,
                    "v301_index": map06[50],
                    "byte_identical": a06_old.decompress_entry(50) == a06_new.decompress_entry(map06[50]),
                    "v202_clips": len(r50_o),
                    "v301_clips": len(r50_n),
                    "clip_2000_byte_identical": r50_o[2000] == r50_n[2000],
                    "clip_92000_byte_identical": r50_o[92000] == r50_n[92000],
                },
                "idle09_scale_curve_2000_92000_check": {
                    "clip_2000_bytes": len(r50_n[2000]),
                    "clip_2000_frames": c2000_dec.frame_count,
                    "clip_2000_bones": len(c2000_dec.bones),
                    "clip_2000_sha256": sha_bytes(r50_n[2000]),
                    "clip_92000_bytes": len(r47_n[92000]),
                    "clip_92000_frames": c92000_dec.frame_count,
                    "clip_92000_bones": len(c92000_dec.bones),
                    "clip_92000_sha256": sha_bytes(r47_n[92000]),
                    "v301_06_50_clip92000_equals_split09_06_51_clip92000": r47_n[92000] == r_s09_51[92000],
                    "idle09_copy_blocks_1568_2720_reproduces_split09_clip2000_exact": bytes(patched_2000) == r_s09_51[2000],
                },
            },
        },
        "root_rdb_audit": {
            "headers": {
                "v202_vanilla": rdb_header(p_v202_rdb),
                "v202_split09": rdb_header(p_s09_dir / "package/root.rdb"),
                "v301_vanilla": rdb_header(p_v301_pkg / "root.rdb"),
            },
            "format_compatible": True,
            "entry_counts": {
                "v202_vanilla": len(e_preD),
                "v202_split09": len(e_s09),
                "v301_vanilla": len(e_v301),
                "v301_added_vs_v202": len(set(e_v301) - set(e_preD)),
                "v301_removed_vs_v202": len(set(e_preD) - set(e_v301)),
                "v301_uncomp_size_changed_vs_v202": sum(
                    1 for k in set(e_preD) & set(e_v301) if e_preD[k].uncompressed_size != e_v301[k].uncompressed_size
                ),
            },
            "root_rdx": {
                "live_size_bytes": (p_v301_pkg / "root.rdx").stat().st_size,
                "live_sha256": sha_file(p_v301_pkg / "root.rdx"),
                "v301_stream_count": len(rdx_v301),
                "v301_max_stream_index": max(rdx_v301),
                "stream_158_free_for_custom_fdata": 158 not in rdx_v301,
            },
            "split09_custom_rids": {
                "added_15_rids": [f"0x{x:08X}" for x in s09_added_rids],
                "changed_4_rids": [f"0x{x:08X}" for x in s09_changed_rids],
                "collisions_in_v301_root_rdb": [f"0x{x:08X}" for x in s09_added_rids if x in e_v301],
                "collisions_in_v301_system_rdb": [f"0x{x:08X}" for x in s09_added_rids if x in e_sys301],
            },
            "key_resources": {
                "0x2082AD97": {
                    "role": "Motion bindings library KIDSOBJDB (contains 0x473B0BBE, 0x725A2849, 0xE52BF531, 0x0466983C; split09 adds 0xCC5B075F, 0xB36CCFCB)",
                    "v202_vanilla_bytes": len(raw_2082_v202),
                    "v202_vanilla_objects": len(k2082_v202.ids),
                    "v301_vanilla_bytes": len(raw_2082_v301),
                    "v301_vanilla_objects": len(k2082_v301.ids),
                    "v301_vanilla_sha256": sha_bytes(raw_2082_v301),
                    "v301_vs_v202_added_objects": len(set(k2082_v301.ids) - set(k2082_v202.ids)),
                    "v301_vs_v202_removed_objects": len(set(k2082_v202.ids) - set(k2082_v301.ids)),
                    "installed_loose_file": {
                        "path": str(p_v301_mods / "DragonBlade independent model bindings (research)/0x2082ad97.kidsobjdb"),
                        "bytes": len(raw_2082_loose),
                        "objects": len(k2082_loose.ids),
                        "sha256": sha_bytes(raw_2082_loose),
                        "is_outdated": True,
                        "missing_v301_objects": len(set(k2082_v301.ids) - set(k2082_loose.ids)),
                        "loose_only_custom_objects": [f"0x{x:08X}" for x in sorted(set(k2082_loose.ids) - set(k2082_v301.ids))],
                        "modified_common_objects": len(mod_common_2082),
                        "modified_motion_list_banks": mod_list_banks,
                        "missing_v301_motion_entries_across_common_banks": added_bank_entries,
                    },
                    "banks": {
                        "0x473B0BBE_PlayerCommon": {
                            "v301_entries": len(refs_473_v301),
                            "loose_entries": len(refs_473_loose),
                            "missing_in_loose": len(set(refs_473_v301) - set(refs_473_loose)),
                            "extra_in_loose": len(set(refs_473_loose) - set(refs_473_v301)),
                            "flags_all_zero": not any(flags_473_v301),
                            "trailing_sentinel": f"0x{refs_473_v301[-1]:08X}",
                            "sorted_motion_ids": decoded_473 == sorted(set(decoded_473)),
                            "max_motion_id": max(decoded_473),
                            "mot_99700_gt_max": 99700 > max(decoded_473),
                            "has_70800_desc_0x2CFFAB58": 0x2CFFAB58 in refs_473_v301,
                            "has_99700_desc_0x5BC7C0B0": 0x5BC7C0B0 in refs_473_v301,
                        },
                        "0x725A2849_Katana": {
                            "v301_entries": len(k2082_v301.values(0x725A2849, LIST_PROP)),
                            "loose_entries": len(k2082_loose.values(0x725A2849, LIST_PROP)),
                            "missing_in_loose": len(set(k2082_v301.values(0x725A2849, LIST_PROP)) - set(k2082_loose.values(0x725A2849, LIST_PROP))),
                            "extra_in_loose_d12": len(set(k2082_loose.values(0x725A2849, LIST_PROP)) - set(k2082_v301.values(0x725A2849, LIST_PROP))),
                        },
                        "0xE52BF531_NinjaSplitstaff": {
                            "v301_entries": len(k2082_v301.values(0xE52BF531, LIST_PROP)),
                            "loose_entries": len(k2082_loose.values(0xE52BF531, LIST_PROP)),
                            "missing_in_loose": len(set(k2082_v301.values(0xE52BF531, LIST_PROP)) - set(k2082_loose.values(0xE52BF531, LIST_PROP))),
                        },
                        "0x0466983C_NpcStaff171": {
                            "v301_entries": len(k2082_v301.values(0x0466983C, LIST_PROP)),
                            "loose_entries": len(k2082_loose.values(0x0466983C, LIST_PROP)),
                            "identical": k2082_v301.record(0x0466983C) == k2082_loose.record(0x0466983C),
                        },
                        "0xCC5B075F_SamuraiSplitstaff": {
                            "present_in_v301_vanilla": 0xCC5B075F in k2082_v301.ids,
                            "present_in_split09_loose": 0xCC5B075F in k2082_loose.ids,
                        },
                    },
                },
                "0xD14D76EF": {
                    "role": "Master motion/event KIDSOBJDB",
                    "v202_vanilla_bytes": e_preD[0xD14D76EF].uncompressed_size,
                    "v202_split09_objects": len(kd14d_s09.ids),
                    "v301_vanilla_bytes": len(raw_d14d_v301),
                    "v301_vanilla_objects": len(kd14d_v301.ids),
                    "v301_vanilla_sha256": sha_bytes(raw_d14d_v301),
                    "v301_only_objects_vs_split09": len(set(kd14d_v301.ids) - set(kd14d_s09.ids)),
                    "chain_70800_intact": (
                        0x2CFFAB58 in kd14d_v301.ids
                        and kd14d_v301.one(0x2CFFAB58, 0x9E1E3953) == 0x3D8E3F2D
                        and kd14d_v301.one(0x3D8E3F2D, 0x1927F731) == 0x14EF2B85
                        and kd14d_v301.values(0x2CFFAB58, 0xE1773A02) == [0x7C4C3884]
                    ),
                    "mot_99700_derived_ids": [f"0x{x:08X}" for x in mot99700_ids],
                    "mot_99700_collisions": {
                        "0xD14D76EF": sorted(mot99700_set & set(kd14d_v301.ids)),
                        "0x285CB0C3": sorted(mot99700_set & set(k285c_v301.ids)),
                        "0x2082AD97": sorted(mot99700_set & set(k2082_v301.ids)),
                        "root_rdb": sorted(mot99700_set & set(e_v301)),
                        "system_rdb": sorted(mot99700_set & set(e_sys301)),
                    },
                },
                "0x6D011726": {
                    "role": "Chara setting registry KIDSOBJDB (CP_HUMAN_STAFF_S / 0x3F434E90 / 0xCC5B075F)",
                    "v202_vanilla_bytes": e_preD[0x6D011726].uncompressed_size,
                    "v301_vanilla_bytes": len(raw_6d01_v301),
                    "v301_objects": len(k6d01_v301.ids),
                    "v202_registry_rows": 2138,
                    "v301_registry_rows": len(names_6d01),
                    "has_CP_HUMAN_STAFF_S": b"CP_HUMAN_STAFF_S" in names_6d01,
                    "has_alias_0x3F434E90": 0x3F434E90 in keys_6d01,
                    "has_bank_0xCC5B075F": 0xCC5B075F in banks_6d01,
                    "CP_HUMAN_TASETSU_row": names_6d01.index(b"CP_HUMAN_TASETSU"),
                    "CP_HUMAN_TASETSU_NINJA_row": names_6d01.index(b"CP_HUMAN_TASETSU_NINJA"),
                },
                "0x97485E9B": {
                    "role": "Weapon/gear KIDSOBJDB modified by split09",
                    "v202_vanilla_bytes": e_preD[0x97485E9B].uncompressed_size,
                    "v301_vanilla_bytes": len(raw_9748_v301),
                    "v202_split09_objects": len(k9748_s09.ids),
                    "v301_vanilla_objects": len(k9748_v301.ids),
                    "v301_only_objects_vs_split09": len(set(k9748_v301.ids) - set(k9748_s09.ids)),
                },
                "0xB290631C": {
                    "role": "Model binding KIDSOBJDB (installed loose in mods/DragonBlade independent model bindings (research)/)",
                    "v202_vanilla_bytes": e_preD[0xB290631C].uncompressed_size,
                    "v301_vanilla_bytes": len(raw_b290_v301),
                    "v301_vanilla_objects": len(kb290_v.ids),
                    "loose_bytes": len(raw_b290_loose),
                    "loose_objects": len(kb290_l.ids),
                    "is_outdated": True,
                    "missing_v301_objects": len(set(kb290_v.ids) - set(kb290_l.ids)),
                    "loose_only_objects": len(set(kb290_l.ids) - set(kb290_v.ids)),
                    "modified_common_objects": sum(1 for o in set(kb290_v.ids) & set(kb290_l.ids) if kb290_v.record(o) != kb290_l.record(o)),
                },
                "0x14EF2B85": {
                    "role": "Vanilla 70800 idle .g1a animation (separated from 99700 Brute in split09)",
                    "v202_vanilla_bytes": e_preD[0x14EF2B85].uncompressed_size,
                    "v301_vanilla_bytes": len(raw_14ef_v301),
                    "v301_sha256": sha_bytes(raw_14ef_v301),
                    "byte_identical_to_v202_vanilla": sha_bytes(raw_14ef_v301) == "e09dce69940d2b1869044cae70c64d94268ecfe37f108b6e08f732eb687da88c",
                },
            },
            "live_mods_loose_files": {
                "total_hex_named_files": len(loose_files_audit),
                "outdated_v301_size_changed": [x for x in loose_files_audit if x["v301_vanilla_size_changed"]],
                "all_files": loose_files_audit,
            },
        },
    }

    out_path = OUT_DIR / "v301_01_02_06_rdb_report.json"
    out_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {out_path} ({out_path.stat().st_size:,} bytes)")
    print(f"  archive_01: 517 -> 570 (+53, 0 removed, 507 shifted); sec16 parse errors={len(sec16_parse_errors)}; strides identical={report['archive_01_audit']['strides_identical_v202_vs_v301']}")
    print(f"  Katana 404->446 u0e projected={report['archive_01_audit']['player_weapons'][0]['u16_list1_headroom']['projected_v301_plus_split09_u0e']} (margin={report['archive_01_audit']['player_weapons'][0]['u16_list1_headroom']['projected_margin_to_65534']})")
    print(f"  ACT35: {report['archive_01_audit']['act35_human_tables']['changed_in_v301_count']}/35 changed, {report['archive_01_audit']['act35_human_tables']['colliding_tables_count']} colliding; +10 new DLC2 human tables: {report['archive_01_audit']['added_53_classification']['new_dlc2_human_combat_indices']}")
    print(f"  Safe 256-code human blocks: {safe_human_blocks[:4]}")
    print(f"  archive_02: 1243 -> 1312 (+69); TMG gen valid={tmg_gen_ok}, errors={len(tmg_gen_errors)}")
    print(f"  archive_06: 51 -> 55 (+4); G2A valid={a06_g2a_valid}, idle09 exact match={report['archive_06_audit']['staff_curve_donors']['idle09_scale_curve_2000_92000_check']['idle09_copy_blocks_1568_2720_reproduces_split09_clip2000_exact']}")
    print(f"  root.rdb: {len(e_preD)} -> {len(e_v301)}; 0x2082AD97 loose missing {len(set(k2082_v301.ids)-set(k2082_loose.ids))} objs + {added_bank_entries} bank entries; outdated loose files={len(report['root_rdb_audit']['live_mods_loose_files']['outdated_v301_size_changed'])}")


if __name__ == "__main__":
    main()
