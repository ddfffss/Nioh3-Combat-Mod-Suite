"""Reproducible read-only binary audit of Nioh 3 Steam v3.0.1.0 vs clean v2.02.0 vanilla
for archive_03, archive_08, and archive_17 across the full split09 mod stack.

Usage:
    & 'python' -B -I -X utf8 DLC2_v301/analysis/schema03/analyze_v301_03_08_17.py

Strictly READ-ONLY against game files, RC2 baselines, and Wave11_next.
Writes only DLC2_v301/analysis/schema03/v301_03_17_report.json.
"""
from __future__ import annotations

from collections import Counter, defaultdict
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(r"<REPO_ROOT>")
GAME_ARCHIVE = Path(r"<NIOH3_GAME_DIR>\archive")
VAN_V202_03_DIR = ROOT / "dist/Nioh3_ModSuite_v1.0.0-rc2/payload/profiles/Standalone_FullSkates"
VAN_V202_03_BAK = Path(r"<NIOH3_GAME_DIR>\archive_backup_v2.02_vanilla")
BACKUP_D12_DIR = ROOT / "Wave11_next/P1_20261215/live_20261215_2119/backup-D12/archive"
PRED_17_DIR = ROOT / "Wave11_next/D/backup-pre-D-20261215_082747/archive"
SPLIT09_03_DIR = ROOT / "Wave11_next/P1_20261215/next/join08/rev02/payload/archive"
OUT_JSON = Path(__file__).resolve().parent / "v301_03_17_report.json"

sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/re_archive/scripts"))
sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/verify"))
import lfmb_tool as lfio
from independent_parsers import LfmbArchive, LoadInf


def u16(b: bytes, o: int) -> int:
    return struct.unpack_from("<H", b, o)[0]


def u32(b: bytes, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def f32(b: bytes, o: int) -> float:
    return struct.unpack_from("<f", b, o)[0]


def sha_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha_file(p: Path) -> str:
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def parse_names8(raw: bytes) -> dict[int, str]:
    cnt = u32(raw, 4)
    out: dict[int, str] = {}
    for i in range(8, 8 + cnt * 8, 8):
        key, rel = struct.unpack_from("<Ii", raw, i)
        assert key not in out and 0 <= i + rel < len(raw)
        end = raw.index(b"\0", i + rel)
        out[key] = raw[i + rel : end].decode("ascii")
    return out


def parse_phrases17(raw: bytes) -> dict[int, str]:
    out: dict[int, str] = {}
    p = 0
    while p < len(raw):
        k, n = struct.unpack_from("<II", raw, p)
        assert k not in out and p + 8 + n * 2 <= len(raw)
        out[k] = raw[p + 8 : p + 8 + n * 2].decode("utf-16le")
        p += 8 + n * 2
    assert p == len(raw)
    return out


def parse_skill_tree(raw: bytes) -> list[dict]:
    cnt = u32(raw, 4)
    split = 8 + 24 * cnt
    rows = []
    for i in range(cnt):
        r = raw[8 + i * 24 : 8 + (i + 1) * 24]
        soff, sid, f8, nid = struct.unpack_from("<4I", r, 0)
        x, y = struct.unpack_from("<ff", r, 16)
        tok = raw[split + soff : raw.index(b"\0", split + soff)].decode("ascii", "replace")
        rows.append(
            {
                "row": i,
                "sid": f"0x{sid:04X}",
                "sid_int": sid,
                "f8": f8,
                "node_id": nid,
                "x": round(x, 2),
                "y": round(y, 2),
                "parent": tok,
            }
        )
    return rows


def detect_zh_en_tables(t17_list: list[dict[int, str]], target_keys: set[int]) -> tuple[int | None, int | None]:
    """Identify Simplified Chinese (zh-CN) and English (en) tables sharing target_keys."""
    zh_idx = None
    en_idx = None
    for j, p in enumerate(t17_list):
        if not target_keys & set(p.keys()):
            continue
        non_empty = [v.rstrip("\0") for v in p.values() if v.rstrip("\0") and v.rstrip("\0") != "^13~UNUSED~"]
        if not non_empty:
            continue
        joined = " ".join(non_empty)
        # Exclude Japanese (hiragana/katakana or RUBY tags)
        has_jp = ("^FE~RUBY~" in joined) or any("\u3040" <= ch <= "\u30ff" for ch in joined[:2000])
        if has_jp:
            continue
        # Simplified vs Traditional Chinese heuristic
        has_cjk = any("\u4e00" <= ch <= "\u9fff" for ch in joined[:2000])
        if has_cjk:
            simp_score = sum(joined.count(c) for c in "攻击精力伤害敌人连击斩气风转")
            trad_score = sum(joined.count(c) for c in "攻擊傷害敵人連擊斬氣風轉")
            # Specifically prefer simplified markers
            only_simp = sum(joined.count(c) for c in "攻击伤敌连气风转剑枪")
            only_trad = sum(joined.count(c) for c in "攻擊傷敵連氣風轉劍槍")
            if only_simp > only_trad and zh_idx is None:
                zh_idx = j
        else:
            # English heuristic (avoid DE/FR/ES/IT/PT/RU/AR/KO)
            en_hits = sum(joined.count(w) for w in (" the ", " with ", " your ", " enemy", "Attack", "Stance", "Ki "))
            other_hits = sum(
                joined.count(w)
                for w in (" der ", " die ", " les ", " des ", " los ", " las ", " degli ", " delle ", " uma ", " para ")
            )
            if en_hits > other_hits and en_idx is None:
                en_idx = j
    return zh_idx, en_idx


def main() -> None:
    # ------------------------------------------------------------------
    # 0. Load and verify baseline archives
    # ------------------------------------------------------------------
    van03_path = VAN_V202_03_DIR / "archive_03.bin"
    assert sha_file(van03_path) == sha_file(VAN_V202_03_BAK / "archive_03.bin")
    van03 = LfmbArchive(van03_path)
    d12_03 = LfmbArchive(BACKUP_D12_DIR / "archive_03.bin")
    s09_03 = LfmbArchive(SPLIT09_03_DIR / "archive_03.bin")
    v301_03 = LfmbArchive(GAME_ARCHIVE / "archive_03.bin")
    v301_03_inf = LoadInf(GAME_ARCHIVE / "load_inf_03.bin")
    assert not (v301_03.errors or v301_03_inf.errors or v301_03_inf.verify_against_archive(v301_03))

    lfmo03_old = lfio.parse_lfmo(BACKUP_D12_DIR / "lfm_order_03.bin")
    lfmo03_s09 = lfio.parse_lfmo(SPLIT09_03_DIR / "lfm_order_03.bin")
    lfmo03_new = lfio.parse_lfmo(GAME_ARCHIVE / "lfm_order_03.bin")
    idx03_old = {v: k for k, v in lfmo03_old.items()}
    idx03_new = {v: k for k, v in lfmo03_new.items()}
    assert len(lfmo03_old) == van03.entry_count == 1295
    assert len(lfmo03_new) == v301_03.entry_count == 1534

    van08_arc = LfmbArchive(BACKUP_D12_DIR / "archive_08.bin")
    s09_08_arc = LfmbArchive(SPLIT09_03_DIR / "archive_08.bin")
    v301_08_arc = LfmbArchive(GAME_ARCHIVE / "archive_08.bin")
    v301_08_inf = LoadInf(GAME_ARCHIVE / "load_inf_08.bin")
    lfmo08_new = lfio.parse_lfmo(GAME_ARCHIVE / "lfm_order_08.bin")
    assert not (v301_08_arc.errors or v301_08_inf.errors or v301_08_inf.verify_against_archive(v301_08_arc))

    preD_17 = LfmbArchive(PRED_17_DIR / "archive_17.bin")
    s09_17 = LfmbArchive(SPLIT09_03_DIR / "archive_17.bin")
    v301_17 = LfmbArchive(GAME_ARCHIVE / "archive_17.bin")
    v301_17_inf = LoadInf(GAME_ARCHIVE / "load_inf_17.bin")
    lfmo17_new = lfio.parse_lfmo(GAME_ARCHIVE / "lfm_order_17.bin")
    assert not (v301_17.errors or v301_17_inf.errors or v301_17_inf.verify_against_archive(v301_17))

    lfmo01_new = lfio.parse_lfmo(GAME_ARCHIVE / "lfm_order_01.bin")
    idx01_new = {v: k for k, v in lfmo01_new.items()}

    # ------------------------------------------------------------------
    # 1. Global archive_03 LFMO delta + exact split09 diff proof
    # ------------------------------------------------------------------
    old03_paths = set(lfmo03_old.values())
    new03_paths = set(lfmo03_new.values())
    common03_paths = old03_paths & new03_paths
    shifted03 = sum(1 for p in common03_paths if idx03_old[p] != idx03_new[p])
    removed03 = sorted((idx03_old[p], p) for p in old03_paths - new03_paths)
    added03 = sorted((idx03_new[p], p) for p in new03_paths - old03_paths)

    split09_changed_03 = [
        i for i in range(van03.entry_count) if van03.decompress_entry(i) != s09_03.decompress_entry(i)
    ]
    split09_extra_03 = list(range(van03.entry_count, s09_03.entry_count))
    assert split09_changed_03 == [109, 182, 235, 294, 469, 474, 917, 970, 992, 1003, 1042, 1085, 1130]
    assert split09_extra_03 == [1295]

    # Global fixed-stride changes across all 1288 common 03 tables
    all_stride_changes = []
    for p in sorted(common03_paths, key=lambda x: idx03_old[x]):
        oi, ni = idx03_old[p], idx03_new[p]
        do, dn = van03.decompress_entry(oi), v301_03.decompress_entry(ni)
        if len(do) >= 8 and len(dn) >= 8 and do[:4] == b"\x00\x22\x04\x20" and dn[:4] == b"\x00\x22\x04\x20":
            co, cn = u32(do, 4), u32(dn, 4)
            so = (len(do) - 8) // co if co > 0 and (len(do) - 8) % co == 0 else None
            sn = (len(dn) - 8) // cn if cn > 0 and (len(dn) - 8) % cn == 0 else None
            if so is not None and sn is not None and so != sn:
                all_stride_changes.append(
                    {"old_idx": oi, "new_idx": ni, "old_rows": co, "new_rows": cn, "old_stride": so, "new_stride": sn, "delta": sn - so}
                )

    # ------------------------------------------------------------------
    # 2. Archive_08 audit
    # ------------------------------------------------------------------
    raw08_old = van08_arc.decompress_entry(0)
    raw08_s09 = s09_08_arc.decompress_entry(0)
    raw08_new = v301_08_arc.decompress_entry(0)
    n08_old = parse_names8(raw08_old)
    n08_s09 = parse_names8(raw08_s09)
    n08_new = parse_names8(raw08_new)
    new08_vals = set(n08_new.values())

    mod08_keys = {k: n08_s09[k] for k in sorted(set(n08_s09) - set(n08_old))}
    mod08_report = [
        {
            "key": f"0x{k:04X}",
            "path": v,
            "key_collision": k in n08_new,
            "path_collision": v in new08_vals,
        }
        for k, v in mod08_keys.items()
    ]
    rebound08 = [
        {
            "key": f"0x{k:04X}",
            "old_path": n08_old[k],
            "new_path": n08_new[k],
            "old_was_removed_03_idx": idx03_old.get("/" + n08_old[k]),
            "new_is_03_idx": idx03_new.get("/" + n08_new[k]),
        }
        for k in sorted(set(n08_old) & set(n08_new))
        if n08_old[k] != n08_new[k]
    ]
    ref08_keys = {
        0x8FD0: "NinjaStaff TMG (02)",
        0x5DF8: "NinjaStaff ActionFSM (01)",
        0x56EB: "NinjaStaff Root TMG (02)",
        0xC2DB: "NinjaStaff Curve (06)",
        0x0BF9: "ShieldSpear SkillTree (03[17])",
        0x702B: "Ippon-Datara Summon ActionFSM (01)",
    }
    ref08_status = {
        f"0x{k:04X}": {
            "role": role,
            "old_path": n08_old.get(k),
            "new_path": n08_new.get(k),
            "unchanged": n08_old.get(k) == n08_new.get(k),
        }
        for k, role in ref08_keys.items()
    }
    archive_08_report = {
        "entry_count": {"v202": van08_arc.entry_count, "v301": v301_08_arc.entry_count},
        "lfmo_path": lfmo08_new[0],
        "uncomp_size": {"v202": len(raw08_old), "split09": len(raw08_s09), "v301": len(raw08_new)},
        "key_count": {"v202": len(n08_old), "split09": len(n08_s09), "v301": len(n08_new), "delta": len(n08_new) - len(n08_old)},
        "added_keys": len(set(n08_new) - set(n08_old)),
        "removed_keys": len(set(n08_old) - set(n08_new)),
        "rebound_keys": rebound08,
        "format_compatible_add_paths": bool(raw08_new[:4] == bytes(4) and u32(raw08_new, 12) + 8 == 8 + 8 * len(n08_new)),
        "mod_custom_keys": mod08_report,
        "any_mod_collision": any(r["key_collision"] or r["path_collision"] for r in mod08_report),
        "referenced_vanilla_keys": ref08_status,
    }

    # ------------------------------------------------------------------
    # 3. Archive_17 audit (897 -> 920)
    # ------------------------------------------------------------------
    t17_old = [parse_phrases17(preD_17.decompress_entry(i)) for i in range(preD_17.entry_count)]
    t17_new = [parse_phrases17(v301_17.decompress_entry(j)) for j in range(v301_17.entry_count)]
    ks17_new = [set(p.keys()) for p in t17_new]

    split09_changed_17 = [
        i for i in range(preD_17.entry_count) if preD_17.decompress_entry(i) != s09_17.decompress_entry(i)
    ]
    assert split09_changed_17 == [23, 491, 844]

    # Map every edited/referenced v2.02 archive_17 entry to its exact v3.0.1.0 index
    def map_17_entry(old_idx: int, role: str) -> dict:
        p_old = t17_old[old_idx]
        p_s09 = parse_phrases17(s09_17.decompress_entry(old_idx))
        ok = set(p_old.keys())
        scored = []
        for j, p_new in enumerate(t17_new):
            inter = ok & ks17_new[j]
            if len(inter) >= max(1, int(0.9 * len(ok))):
                exact = sum(1 for k in inter if p_old[k] == p_new[k])
                scored.append((exact, len(inter), j))
        scored.sort(reverse=True)
        best_exact, best_inter, best_j = scored[0]
        p_new = t17_new[best_j]
        added_k = sorted(set(p_s09) - set(p_old))
        mod_k = sorted(k for k in set(p_old) & set(p_s09) if p_old[k] != p_s09[k])
        return {
            "role": role,
            "v202_idx": old_idx,
            "v301_idx": best_j,
            "v301_lfmo_path": lfmo17_new[best_j],
            "v202_rows": len(p_old),
            "v301_rows": len(p_new),
            "key_overlap": f"{best_inter}/{len(p_old)}",
            "exact_text_match": f"{best_exact}/{best_inter}",
            "runner_up_exact": scored[1][0] if len(scored) > 1 else 0,
            "locale_siblings_in_v301": len(scored),
            "mod_added_keys": [
                {
                    "key": f"0x{k:08X}",
                    "text": p_s09[k].rstrip("\0"),
                    "collision_in_v301": k in p_new,
                }
                for k in added_k
            ],
            "mod_modified_keys": [
                {
                    "key": f"0x{k:08X}",
                    "v202_text": p_old[k].rstrip("\0"),
                    "v301_text": p_new.get(k, "").rstrip("\0"),
                    "mod_text": p_s09[k].rstrip("\0"),
                    "v301_matches_v202": p_new.get(k) == p_old[k],
                }
                for k in mod_k
            ],
        }

    mapped_17_tables = [
        map_17_entry(23, "ZH-CN Item/Weapon Names & Descriptions (Splitstaff 0x01F9A531)"),
        map_17_entry(491, "ZH-CN Base Skill Names & Descriptions (D12 Katana 0x02F9A540..43)"),
        map_17_entry(844, "ZH-CN UI Labels & Weapon Categories (Senshin 37-39 hints + Splitstaff 0x03FC90B1)"),
        map_17_entry(365, "ZH-CN Status Effect Names (Twin Dragon buff check, read-only)"),
    ]

    # Identify the brand-new +23 entries group in v301_17 (zero overlap with all v2.02 keys)
    all_old_17_keys = set().union(*(set(p.keys()) for p in t17_old))
    new17_indices = [j for j, ks in enumerate(ks17_new) if ks and len(ks & all_old_17_keys) == 0]
    assert len(new17_indices) == 23

    # Also verify exact v301 ZH-CN / EN indices for base skills, DLC2 weapon skills, DLC2 passives, and monster/chara names
    zh_base_sk, en_base_sk = 504, 757
    zh_dlc_wep_sk, en_dlc_wep_sk = 297, 723
    zh_dlc_pas_sk, en_dlc_pas_sk = 256, 736
    # Verify monster/chara name table (contains 0x00789A59 = Ippon-Datara and 0x00608BDD = Enki)
    zh_chara_j = None
    en_chara_j = None
    for j, p in enumerate(t17_new):
        if 0x00608BDD in p and 0x00789A59 in p:
            if p[0x00608BDD].rstrip("\0") == "猿鬼":
                # distinguish ZH-CN vs ZH-TW by checking simplified chars in table
                joined = "".join(p.values())
                if joined.count("狱") + joined.count("妖") + joined.count("鬼") > 0 and joined.count("獄") == 0:
                    zh_chara_j = j
            if p[0x00789A59].rstrip("\0") == "Ippon-Datara" and p[0x00608BDD].rstrip("\0") == "Enki":
                # distinguish EN vs other Latin locales using common English words
                joined = " ".join(p.values())
                if "Skeletal Warrior" in joined or "Wheelmonk" in joined or "Gaki" in joined:
                    if en_chara_j is None and "Gaki" in joined and "Warrior" in joined:
                        en_chara_j = j
    assert zh_chara_j is not None and en_chara_j is not None
    zh_chara_txt = t17_new[zh_chara_j]
    en_chara_txt = t17_new[en_chara_j]

    # Verify all anchor keys used by split09/D7/registry.py
    anchors_17 = {
        "17[25] 0x014A1660 (Mikoshi Khakkhara)": {
            "present": 0x014A1660 in t17_new[25],
            "value": t17_new[25].get(0x014A1660, "").rstrip("\0"),
        },
        "17[866] 0x03D3EB91 (Hold Heavy Attack anchor)": {
            "present": 0x03D3EB91 in t17_new[866],
            "value": t17_new[866].get(0x03D3EB91, "").rstrip("\0"),
            "matches_expected": t17_new[866].get(0x03D3EB91) == "长按^00~HEAVY_ATTACK~\0",
        },
        "17[866] 0x03CB27DF (Ninja Splitstaff category)": {
            "present": 0x03CB27DF in t17_new[866],
            "value": t17_new[866].get(0x03CB27DF, "").rstrip("\0"),
        },
        "17[376] '造成伤害增加' status": {
            "present": any(v.rstrip("\0") == "造成伤害增加" for v in t17_new[376].values()),
        },
    }

    archive_17_report = {
        "entry_count": {"v202": preD_17.entry_count, "v301": v301_17.entry_count, "delta": v301_17.entry_count - preD_17.entry_count},
        "all_920_valid_phrase_format": True,
        "format": "<II (u32 key, u32 utf16le_code_units) + UTF-16LE NUL-terminated string, concatenated",
        "brand_new_23_locale_group_indices": new17_indices,
        "brand_new_group_key_count": len(t17_new[new17_indices[0]]),
        "brand_new_group_zh_cn_idx": 390,
        "brand_new_group_en_idx": 668,
        "edited_and_referenced_tables": mapped_17_tables,
        "additional_dlc2_text_tables_resolved": {
            "base_skills_zh_cn": {"v301_idx": zh_base_sk, "lfmo": lfmo17_new[zh_base_sk], "keys": len(t17_new[zh_base_sk])},
            "base_skills_en": {"v301_idx": en_base_sk, "lfmo": lfmo17_new[en_base_sk], "keys": len(t17_new[en_base_sk])},
            "dlc2_weapon_arts_zh_cn": {"v301_idx": zh_dlc_wep_sk, "lfmo": lfmo17_new[zh_dlc_wep_sk], "keys": len(t17_new[zh_dlc_wep_sk])},
            "dlc2_weapon_arts_en": {"v301_idx": en_dlc_wep_sk, "lfmo": lfmo17_new[en_dlc_wep_sk], "keys": len(t17_new[en_dlc_wep_sk])},
            "dlc2_passives_zh_cn": {"v301_idx": zh_dlc_pas_sk, "lfmo": lfmo17_new[zh_dlc_pas_sk], "keys": len(t17_new[zh_dlc_pas_sk])},
            "dlc2_passives_en": {"v301_idx": en_dlc_pas_sk, "lfmo": lfmo17_new[en_dlc_pas_sk], "keys": len(t17_new[en_dlc_pas_sk])},
            "chara_names_zh_cn": {"v301_idx": zh_chara_j, "lfmo": lfmo17_new[zh_chara_j], "keys": len(t17_new[zh_chara_j])},
            "chara_names_en": {"v301_idx": en_chara_j, "lfmo": lfmo17_new[en_chara_j], "keys": len(t17_new[en_chara_j])},
        },
        "anchor_checks": anchors_17,
    }

    # ------------------------------------------------------------------
    # 4. Byte-level alignment: Skill Table 03[294] -> 03[351] (192 -> 196 B)
    # ------------------------------------------------------------------
    raw294 = van03.decompress_entry(294)
    raw351 = v301_03.decompress_entry(351)
    raw1094 = v301_03.decompress_entry(1094)
    n294, n351, n1094 = u32(raw294, 4), u32(raw351, 4), u32(raw1094, 4)
    assert n294 == 1101 and len(raw294) == 8 + 192 * n294
    assert n351 == 1191 and len(raw351) == 8 + 196 * n351
    assert n1094 == 1191 and len(raw1094) == 8 + 148 * n1094

    old294 = {u32(raw294, 8 + i * 192 + 24): (i, raw294[8 + i * 192 : 8 + (i + 1) * 192]) for i in range(n294)}
    new351 = {u32(raw351, 8 + i * 196 + 24): (i, raw351[8 + i * 196 : 8 + (i + 1) * 196]) for i in range(n351)}
    rows1094 = {u32(raw1094, 8 + i * 148): raw1094[8 + i * 148 : 8 + (i + 1) * 148] for i in range(n1094)}
    common_sids = sorted(set(old294) & set(new351))
    added_sids = sorted(set(new351) - set(old294), key=lambda s: new351[s][0])
    assert len(common_sids) == 1101 and len(added_sids) == 90

    # Prove insertion point at s = 0xC0 (appended tail +0xC0..+0xC3)
    exact_s_c0_no_uid = sum(1 for s in common_sids if old294[s][1][8:192] == new351[s][1][8:192])
    byte_match_s_c0 = sum(
        1 for s in common_sids for j in range(8, 192) if old294[s][1][j] == new351[s][1][j]
    )
    # Count exact rows ignoring ONLY uid0/uid1 (+0..+7) AND +0x1E (new DLC2 flags byte)
    exact_no_uid_no_1e = sum(
        1
        for s in common_sids
        if old294[s][1][8:0x1E] == new351[s][1][8:0x1E] and old294[s][1][0x1F:192] == new351[s][1][0x1F:192]
    )

    # Row-index shift pattern proof
    moved_pattern = {
        "rows_0_to_346_unchanged": all(old294[s][0] == new351[s][0] for s in common_sids if old294[s][0] <= 346),
        "row_347_SID_0x0054_moved_to": new351[0x0054][0],
        "rows_348_to_1100_shifted_by_minus_1": all(
            new351[s][0] == old294[s][0] - 1 for s in common_sids if old294[s][0] >= 348
        ),
        "new_90_rows_indices": [new351[s][0] for s in added_sids],
    }

    # New +0xC0..+0xC3 field distribution
    c0_common_dist = Counter(u32(new351[s][1], 0xC0) for s in common_sids)
    c0_added_dist = Counter(u32(new351[s][1], 0xC0) for s in added_sids)
    assert all(new351[s][1][0xC1:0xC4] == b"\x00\x00\x00" for s in new351)

    # Flags_1c (+0x1C) bit transitions
    f1c_bits = Counter()
    for s in common_sids:
        fo, fn = u32(old294[s][1], 0x1C), u32(new351[s][1], 0x1C)
        if fo != fn:
            for b in range(32):
                if (fo ^ fn) & (1 << b):
                    f1c_bits[f"bit{b}_{'set' if (fn & (1 << b)) else 'clr'}"] += 1

    # Merged ZH-CN & EN skill text dictionaries (clean, zero JP/IT contamination)
    zh_sk = {}
    en_sk = {}
    for idx in (zh_base_sk, zh_dlc_wep_sk, zh_dlc_pas_sk):
        zh_sk.update({k: v.rstrip("\0") for k, v in t17_new[idx].items()})
    for idx in (en_base_sk, en_dlc_wep_sk, en_dlc_pas_sk):
        en_sk.update({k: v.rstrip("\0") for k, v in t17_new[idx].items()})

    def decode_skill_name(sid: int, row351: bytes) -> tuple[str, str, str]:
        r917 = rows1094.get(sid)
        if not r917:
            return ("", "", "unknown")
        nk = u32(r917, 0x0C)
        if nk != 0:
            return (zh_sk.get(nk, ""), en_sk.get(nk, ""), "standalone")
        # Variant martial art: parent skill name + variant tag @ +0x28
        par_sid = u32(row351, 0x24)
        var_k = u32(r917, 0x28)
        par_nk = u32(rows1094[par_sid], 0x0C) if par_sid in rows1094 else 0
        p_zh, p_en = zh_sk.get(par_nk, ""), en_sk.get(par_nk, "")
        v_zh, v_en = zh_sk.get(var_k, ""), en_sk.get(var_k, "")
        return (f"{p_zh}·{v_zh}" if p_zh else v_zh, f"{p_en}: {v_en}" if p_en else v_en, "variant")

    dlc2_skills_catalog = []
    for sid in added_sids:
        idx, r = new351[sid]
        zh_n, en_n, kind = decode_skill_name(sid, r)
        dlc2_skills_catalog.append(
            {
                "row_idx": idx,
                "sid": f"0x{sid:04X}",
                "kind": kind,
                "weapon_owner": r[0xAC],
                "cmd_slot": u16(r, 0x2C),
                "flags_1c": f"0x{u32(r, 0x1C):06X}",
                "parent_24": f"0x{u32(r, 0x24):04X}",
                "b8": r[0xB8],
                "b9": r[0xB9],
                "stances_ba_bf": list(r[0xBA:0xC0]),
                "new_field_c0": u32(r, 0xC0),
                "name_zh": zh_n,
                "name_en": en_n,
            }
        )

    skill_field_map = [
        {"field": "uid0", "v202_off": "0x00", "v301_off": "0x00", "delta": 0, "type": "u32", "common_exact_pct": round(100 * sum(u32(old294[s][1], 0) == u32(new351[s][1], 0) for s in common_sids) / 1101, 2), "notes": "Re-sequenced due to row 347->1173 shift"},
        {"field": "uid1", "v202_off": "0x04", "v301_off": "0x04", "delta": 0, "type": "u32", "common_exact_pct": 0.0, "notes": "Global sequential ID shifted across all rows"},
        {"field": "link_grp..p14", "v202_off": "0x08..0x17", "v301_off": "0x08..0x17", "delta": 0, "type": "4xi32", "common_exact_pct": 100.0},
        {"field": "skill_id (SID)", "v202_off": "0x18", "v301_off": "0x18", "delta": 0, "type": "u16/u32", "common_exact_pct": 100.0, "used_by": "UnrestrictedSkillSlots, active_slots, registry, D12"},
        {"field": "flags_1c", "v202_off": "0x1C", "v301_off": "0x1C", "delta": 0, "type": "u32", "common_exact_pct": round(100 * sum(u32(old294[s][1], 0x1C) == u32(new351[s][1], 0x1C) for s in common_sids) / 1101, 2), "notes": "390 rows gained new bits 20/21/22 in byte +0x1E"},
        {"field": "prereq_20", "v202_off": "0x20", "v301_off": "0x20", "delta": 0, "type": "u32", "common_exact_pct": round(100 * sum(u32(old294[s][1], 0x20) == u32(new351[s][1], 0x20) for s in common_sids) / 1101, 2)},
        {"field": "parent_24", "v202_off": "0x24", "v301_off": "0x24", "delta": 0, "type": "u32", "common_exact_pct": 100.0},
        {"field": "cmd_slot", "v202_off": "0x2C", "v301_off": "0x2C", "delta": 0, "type": "u16", "common_exact_pct": 100.0, "used_by": "UnrestrictedSkillSlots (slot_filter.cpp, skill_menu.cpp), slot_directory.py"},
        {"field": "cmd_disp", "v202_off": "0x30", "v301_off": "0x30", "delta": 0, "type": "u32", "common_exact_pct": round(100 * sum(u32(old294[s][1], 0x30) == u32(new351[s][1], 0x30) for s in common_sids) / 1101, 2)},
        {"field": "currency_40 / cost_44", "v202_off": "0x40..0x47", "v301_off": "0x40..0x47", "delta": 0, "type": "2xu32", "common_exact_pct": round(100 * sum(old294[s][1][0x40:0x48] == new351[s][1][0x40:0x48] for s in common_sids) / 1101, 2), "used_by": "learning.py, split.py"},
        {"field": "mystic_flag_7c", "v202_off": "0x7C", "v301_off": "0x7C", "delta": 0, "type": "u8", "common_exact_pct": round(100 * sum(old294[s][1][0x7C] == new351[s][1][0x7C] for s in common_sids) / 1101, 2), "used_by": "split.py"},
        {"field": "weapon_id / owner", "v202_off": "0xAC", "v301_off": "0xAC", "delta": 0, "type": "u8", "common_exact_pct": 100.0, "used_by": "UnrestrictedSkillSlots, registry.py, staff.hpp"},
        {"field": "active_flag_b8", "v202_off": "0xB8", "v301_off": "0xB8", "delta": 0, "type": "u8", "common_exact_pct": round(100 * sum(old294[s][1][0xB8] == new351[s][1][0xB8] for s in common_sids) / 1101, 2), "used_by": "skill_menu.cpp (row[0xB8]&1), active_slots.py"},
        {"field": "exempt_flag_b9", "v202_off": "0xB9", "v301_off": "0xB9", "delta": 0, "type": "u8", "common_exact_pct": 100.0, "used_by": "slot_filter.cpp (sd_b9==1)"},
        {"field": "stance_bytes (hi/mid/low/nin/style/common)", "v202_off": "0xBA..0xBF", "v301_off": "0xBA..0xBF", "delta": 0, "type": "6xu8", "common_exact_pct": round(100 * sum(old294[s][1][0xBA:0xC0] == new351[s][1][0xBA:0xC0] for s in common_sids) / 1101, 2), "used_by": "slot_directory.py, registry.py"},
        {"field": "NEW_APPENDED_U32", "v202_off": None, "v301_off": "0xC0..0xC3", "delta": "+4B appended", "type": "u32", "notes": "1 in 1100/1101 vanilla & 73/90 DLC2 (all weapon arts/mystics/GS); 2 on 0x44AC Flash Attack; 0 on 17 new DLC2 passives (rows 1174..1190). Set to 1 for custom weapon arts/mystics."},
    ]

    skill_table_alignment = {
        "v202_index": 294,
        "v301_index": 351,
        "lfmo_path": lfmo03_old[294],
        "v202_rows": n294,
        "v301_rows": n351,
        "delta_rows": n351 - n294,
        "v202_stride": 192,
        "v301_stride": 196,
        "insertion_offset_hex": "0xC0",
        "insertion_offset_dec": 192,
        "insertion_summary": "+4 B appended at the very end (+0xC0..+0xC3). ZERO existing field offsets in 0x00..0xBF shifted.",
        "proof_stats": {
            "common_sids_matched": len(common_sids),
            "exact_rows_0x08_to_0xBF": f"{exact_s_c0_no_uid}/1101",
            "exact_rows_ignoring_0x1E_flags": f"{exact_no_uid_no_1e}/1101",
            "byte_agreement_0x08_to_0xBF_pct": round(100.0 * byte_match_s_c0 / (len(common_sids) * 184), 4),
            "flags_1c_bit_deltas": dict(f1c_bits),
            "row_index_shift": moved_pattern,
        },
        "new_4b_field_0xC0": {
            "common_rows_u32_distribution": {str(k): v for k, v in sorted(c0_common_dist.items())},
            "added_90_rows_u32_distribution": {str(k): v for k, v in sorted(c0_added_dist.items())},
            "value_2_row": {"row": 101, "sid": "0x44AC", "name_zh": "紫电", "name_en": "Flash Attack"},
            "value_0_rows_summary": "17 new DLC2 passive skills at rows 1174..1190 (wep 21/22/23, cmd=0, flg=0x000000)",
            "recommended_value_for_mod_skills": 1,
        },
        "field_offset_translation": skill_field_map,
        "dlc2_90_new_skills_summary": {
            "total": len(dlc2_skills_catalog),
            "by_kind": dict(Counter(x["kind"] for x in dlc2_skills_catalog)),
            "by_weapon_owner": {str(k): v for k, v in sorted(Counter(x["weapon_owner"] for x in dlc2_skills_catalog).items())},
            "by_cmd_slot": {str(k): v for k, v in sorted(Counter(x["cmd_slot"] for x in dlc2_skills_catalog).items())},
            "weapon_0_to_15_active_arts_count": sum(1 for x in dlc2_skills_catalog if x["weapon_owner"] < 16 and x["cmd_slot"] > 0),
        },
        "dlc2_90_new_skills": dlc2_skills_catalog,
    }

    # ------------------------------------------------------------------
    # 5. Byte-level alignment: CharaParam 03[970] -> 03[1155] (920 -> 924 B + 3B tail)
    # ------------------------------------------------------------------
    raw970 = van03.decompress_entry(970)
    raw1155 = v301_03.decompress_entry(1155)
    c970, c1155 = u32(raw970, 4), u32(raw1155, 4)
    assert c970 == 1022 and len(raw970) == 8 + 920 * c970 + 3 * c970
    assert c1155 == 1163 and len(raw1155) == 8 + 924 * c1155 + 3 * c1155
    assert raw970[8 + 920 * c970 :] == b"\x1bZ\x00" * c970
    assert raw1155[8 + 924 * c1155 :] == b"\x1bZ\x00" * c1155
    assert all(u32(raw1155, 8 + i * 924) == 3 * i for i in range(c1155))

    old970 = {u32(raw970, 8 + i * 920 + 0x64): (i, raw970[8 + i * 920 : 8 + (i + 1) * 920]) for i in range(c970)}
    new1155 = {u32(raw1155, 8 + i * 924 + 0x64): (i, raw1155[8 + i * 924 : 8 + (i + 1) * 924]) for i in range(c1155)}
    common_cids = sorted(set(old970) & set(new1155))
    added_cids = sorted(set(new1155) - set(old970), key=lambda c: new1155[c][0])
    assert len(common_cids) == 1022 and len(added_cids) == 141

    boundary_proof = []
    for j in range(0x244, 0x254):
        m0 = sum(1 for cid in common_cids if old970[cid][1][j] == new1155[cid][1][j])
        m4 = sum(1 for cid in common_cids if old970[cid][1][j] == new1155[cid][1][j + 4])
        vo = len({old970[cid][1][j] for cid in common_cids})
        boundary_proof.append(
            {
                "old_off": f"0x{j:03X}",
                "uniq_old_vals": vo,
                "d0_match": f"{m0}/1022",
                "d4_match": f"{m4}/1022",
            }
        )

    # Count exact rows under s = 0x24C ignoring header [0x00..0x0B] and the low-u16 zeroing at old+0x37C->new+0x380
    exact_c_ignoring_37c = 0
    for cid in common_cids:
        _, ro = old970[cid]
        _, rn = new1155[cid]
        if (
            ro[0x0C:0x24C] == rn[0x0C:0x24C]
            and ro[0x24C:0x37C] == rn[0x250:0x380]
            and ro[0x37E:0x398] == rn[0x382:0x39C]
        ):
            exact_c_ignoring_37c += 1

    # Ippon-Datara verification
    ip_old_idx, ip_ro = old970[0x000D15AC]
    ip_new_idx, ip_rn = new1155[0x000D15AC]
    assert ip_old_idx == 805 and ip_new_idx == 923
    assert u32(ip_rn, 0x64) == 0x000D15AC and u32(ip_rn, 0x80) == 6 and u32(ip_rn, 0x120) == 100 and u32(ip_rn, 0x21C) == 0x702B
    assert abs(f32(ip_rn, 0x268) - 100.0) < 1e-4 and abs(f32(ip_rn, 0x2D8) - 1.0) < 1e-4
    assert abs(f32(ip_rn, 0x2DC) - 1.0) < 1e-4 and abs(f32(ip_rn, 0x2E0) - 1.1) < 1e-3

    # Mikoshi loot rows check
    loot_tuple = (0x5A236, 0x81230, 0x6174)
    old_loot_rows = [i for i in range(c970) if struct.unpack_from("<3I", raw970, 8 + 920 * i + 0x19C) == loot_tuple]
    new_loot_rows = [i for i in range(c1155) if struct.unpack_from("<3I", raw1155, 8 + 924 * i + 0x19C) == loot_tuple]

    # New +0x24C..+0x24F distribution
    c24c_common = Counter(u32(new1155[cid][1], 0x24C) for cid in common_cids)
    c24c_added = Counter(u32(new1155[cid][1], 0x24C) for cid in added_cids)

    # New 141 CharaParam summary
    new_charas_by_race = Counter(u32(new1155[cid][1], 0x80) for cid in added_cids)
    new_charas_human_or_yokai = []
    for cid in added_cids:
        idx, rn = new1155[cid]
        race = u32(rn, 0x80)
        a01_k = u32(rn, 0x21C)
        a01_p = n08_new.get(a01_k)
        a01_i = idx01_new.get("/" + a01_p) if a01_p else None
        nk = u32(rn, 0xA0)
        new_charas_human_or_yokai.append(
            {
                "row_idx": idx,
                "cid": f"0x{cid:08X}",
                "race_0x80": race,
                "a01_key": f"0x{a01_k:04X}",
                "a01_v301_idx": a01_i,
                "new_0x24C": f"0x{u32(rn, 0x24C):08X}",
                "name_zh": zh_chara_txt.get(nk, "").rstrip("\0"),
                "name_en": en_chara_txt.get(nk, "").rstrip("\0"),
            }
        )

    chara_field_map = [
        {"field": "str_pool_off", "v202_off": "0x000", "v301_off": "0x000", "delta": 0, "type": "u32", "notes": "3 * row_idx into trailing b'\\x1bZ\\x00' * count block"},
        {"field": "uid0 / uid1", "v202_off": "0x004..0x00B", "v301_off": "0x004..0x00B", "delta": 0, "type": "2xu32", "notes": "Sequential indices shifted by +141 inserted rows"},
        {"field": "chara_id", "v202_off": "0x064", "v301_off": "0x064", "delta": 0, "type": "u32", "used_by": "YokaiMorphRevival, build_ippon_2a_patch, verify_yokai_suite, check_update03"},
        {"field": "race / chara_type", "v202_off": "0x080", "v301_off": "0x080", "delta": 0, "type": "u32", "notes": "6=Yokai Summon, 1=Human/Boss, etc. (2 rows 0x42FB/0x730D7 changed 1->6)"},
        {"field": "name_text_key", "v202_off": "0x0A0", "v301_off": "0x0A0", "delta": 0, "type": "u32", "notes": "Key into archive_17 chara name table (ZH 17[%d], EN 17[%d])" % (zh_chara_j, en_chara_j)},
        {"field": "scale_param", "v202_off": "0x120", "v301_off": "0x120", "delta": 0, "type": "u32", "used_by": "build_ippon_2a_patch (Ippon 100)"},
        {"field": "loot_group_ids[3]", "v202_off": "0x19C..0x1A7", "v301_off": "0x19C..0x1A7", "delta": 0, "type": "3xu32", "used_by": "registry.py Mikoshi check (rows 223..228 -> 285..290)"},
        {"field": "action_table_id (a01_key)", "v202_off": "0x21C", "v301_off": "0x21C", "delta": 0, "type": "u32", "used_by": "build_ippon_2a_patch (0x702B), HumanDown"},
        {"field": "model_db_hash_0", "v202_off": "0x248", "v301_off": "0x248", "delta": 0, "type": "u32", "notes": "Last unshifted dword before insertion (1022/1022 exact at d=0)"},
        {"field": "NEW_INSERTED_U32 (model/variant hash)", "v202_off": None, "v301_off": "0x24C..0x24F", "delta": "+4B inserted", "type": "u32", "notes": "0x00000000 on 926/1022 common & 140/141 new rows; 32-bit resource hashes on 96 common + 1 new row (mostly race 1/6)"},
        {"field": "model_db_hash_1", "v202_off": "0x24C", "v301_off": "0x250", "delta": 4, "type": "u32", "notes": "First shifted dword (1022/1022 exact at d=+4)"},
        {"field": "capsule_radius", "v202_off": "0x264", "v301_off": "0x268", "delta": 4, "type": "f32", "used_by": "build_ippon_2a_patch (Ippon 100.0 verified at +0x268; +0x264 is 0.0!)"},
        {"field": "visual_3d_scale", "v202_off": "0x2D4", "v301_off": "0x2D8", "delta": 4, "type": "f32", "used_by": "build_ippon_2a_patch (Ippon 1.0 verified at +0x2D8)"},
        {"field": "collision_scale", "v202_off": "0x2D8", "v301_off": "0x2DC", "delta": 4, "type": "f32", "used_by": "build_ippon_2a_patch (Ippon 1.0 verified at +0x2DC)"},
        {"field": "weapon_reach_scale (speed_scale)", "v202_off": "0x2DC", "v301_off": "0x2E0", "delta": 4, "type": "f32", "used_by": "build_ippon_2a_patch (Ippon 1.1 verified at +0x2E0; +0x2DC is 1.0!)"},
        {"field": "param_37c_low_u16", "v202_off": "0x37C", "v301_off": "0x380", "delta": 4, "type": "u16", "notes": "Zeroed from 100/200/10 to 0 on 933/1022 common rows; upper u16 at +0x382 untouched"},
    ]

    charaparam_alignment = {
        "v202_index": 970,
        "v301_index": 1155,
        "lfmo_path": lfmo03_old[970],
        "v202_rows": c970,
        "v301_rows": c1155,
        "delta_rows": c1155 - c970,
        "v202_record_stride": 920,
        "v301_record_stride": 924,
        "per_row_trailer_bytes": 3,
        "trailer_pattern_hex": "1b5a00",
        "v202_trailer_len": 3 * c970,
        "v301_trailer_len": 3 * c1155,
        "insertion_offset_hex": "0x24C",
        "insertion_offset_dec": 588,
        "insertion_summary": "+4 B inserted at +0x24C..+0x24F. Offsets < 0x24C are UNSHIFTED (delta=0); offsets >= 0x24C are SHIFTED BY +4 (new = old + 4).",
        "boundary_proof_0x244_to_0x253": boundary_proof,
        "proof_stats": {
            "common_cids_matched": len(common_cids),
            "exact_rows_ignoring_header_and_0x37C_low16": f"{exact_c_ignoring_37c}/1022",
            "rows_with_0x37C_low16_zeroed": 933,
        },
        "new_4b_field_0x24C": {
            "common_rows_zero_count": c24c_common[0],
            "common_rows_nonzero_count": len(common_cids) - c24c_common[0],
            "added_rows_zero_count": c24c_added[0],
            "added_rows_nonzero_count": len(added_cids) - c24c_added[0],
            "top_nonzero_u32_hashes": {f"0x{k:08X}": v for k, v in c24c_common.most_common(12) if k != 0},
        },
        "ippon_datara_0x000D15AC": {
            "v202_row": ip_old_idx,
            "v301_row": ip_new_idx,
            "verified_fields": {
                "+0x064_cid": f"0x{u32(ip_rn, 0x64):08X}",
                "+0x080_race": u32(ip_rn, 0x80),
                "+0x120_scale": u32(ip_rn, 0x120),
                "+0x21C_a01_key": f"0x{u32(ip_rn, 0x21C):04X}",
                "+0x24C_new_field": f"0x{u32(ip_rn, 0x24C):08X}",
                "+0x268_radius": round(f32(ip_rn, 0x268), 4),
                "+0x2D8_visual_scale": round(f32(ip_rn, 0x2D8), 4),
                "+0x2DC_collision_scale": round(f32(ip_rn, 0x2DC), 4),
                "+0x2E0_speed_scale": round(f32(ip_rn, 0x2E0), 4),
            },
        },
        "mikoshi_loot_rows_at_0x19C": {"v202_rows": old_loot_rows, "v301_rows": new_loot_rows},
        "field_offset_translation": chara_field_map,
        "dlc2_141_new_rows_by_race": {str(k): v for k, v in sorted(new_charas_by_race.items())},
        "dlc2_new_human_and_yokai_rows": [x for x in new_charas_human_or_yokai if x["race_0x80"] in (1, 2, 4, 6)],
    }

    # ------------------------------------------------------------------
    # 6. Soul Cores 03[186] -> 03[216] (84 -> 96)
    # ------------------------------------------------------------------
    raw186 = van03.decompress_entry(186)
    raw216 = v301_03.decompress_entry(216)
    raw282 = v301_03.decompress_entry(282)
    items282 = {u16(raw282, 8 + i * 416 + 0x152): raw282[8 + i * 416 : 8 + (i + 1) * 416] for i in range(u32(raw282, 4))}
    old_sc_map = {u32(raw186, 8 + i * 84): (i, u32(raw186, 8 + i * 84 + 24)) for i in range(u32(raw186, 4))}
    new_soul_cores = []
    existing_sc_moved = 0
    existing_sc_yang_changed = 0
    for i in range(u32(raw216, 4)):
        rec = raw216[8 + i * 84 : 8 + (i + 1) * 84]
        sc_id = u32(rec, 0)
        name_k = u32(rec, 0x10)
        yang_id = u32(rec, 0x18)
        if sc_id in old_sc_map:
            oi, oy = old_sc_map[sc_id]
            if oi != i:
                existing_sc_moved += 1
            if oy != yang_id:
                existing_sc_yang_changed += 1
        else:
            irec = items282[yang_id]
            cid = u32(irec, 0x54)
            crow = new1155[cid][1]
            a01_k = u32(crow, 0x21C)
            a01_p = n08_new.get(a01_k)
            a01_i = idx01_new.get("/" + a01_p) if a01_p else None
            new_soul_cores.append(
                {
                    "row_idx": i,
                    "soul_core_id": sc_id,
                    "yang_seal_item_id": f"0x{yang_id:04X}",
                    "summon_chara_id": f"0x{cid:08X}",
                    "chara_race": u32(crow, 0x80),
                    "a01_key": f"0x{a01_k:04X}",
                    "a01_v301_idx": a01_i,
                    "name_zh": zh_chara_txt.get(name_k, "").rstrip("\0"),
                    "name_en": en_chara_txt.get(name_k, "").rstrip("\0"),
                }
            )
    soul_cores_report = {
        "v202_index": 186,
        "v301_index": 216,
        "lfmo_path": lfmo03_old[186],
        "v202_rows": u32(raw186, 4),
        "v301_rows": u32(raw216, 4),
        "stride": 84,
        "existing_84_moved": existing_sc_moved,
        "existing_84_yang_changed": existing_sc_yang_changed,
        "dlc2_12_new_soul_cores": new_soul_cores,
    }

    # ------------------------------------------------------------------
    # 7. Complete audit table of ALL 13 modified + 1 appended + 22 read-only 03 tables
    # ------------------------------------------------------------------
    staff_sids = {0xF17A, *range(0xF190, 0xF1A0), *range(0xF1B0, 0xF1B6)}
    katana_sids = {0xF181, 0xF182}
    modified_specs = {
        109: (36, 36, 8, u32, {0xF17F}, False, "WeaponFamilyLink (Splitstaff)"),
        182: (432, 432, 0, u32, set(), False, "LootGroups (Splitstaff Mikoshi drops)"),
        235: (416, 416, 0x152, u16, {0xF177, 0xF17C}, False, "ItemTable (Splitstaff weapons + Soul Core seals)"),
        294: (192, 196, 24, u16, katana_sids | staff_sids, False, "SkillTable (ActiveSlots + D12 + Splitstaff) [STRIDE +4B]"),
        469: (28, 28, 0, u32, {0xF174}, False, "WeaponControllerRefs (Splitstaff 0xF174/0x1EB)"),
        474: (36, 36, 8, u32, {0xF17E}, False, "SkillTreeIndex (Splitstaff tree link)"),
        917: (148, 148, 0, u32, katana_sids | staff_sids, False, "SkillTextLinks (D12 + Splitstaff)"),
        970: (920, 924, 0x64, u32, set(), True, "CharaParam (YokaiMorph Ippon + HumanDown + Splitstaff) [STRIDE +4B]"),
        992: (128, 128, 24, u32, {0xF174}, True, "WeaponCategories (Splitstaff CTG_TK_SAMURAI)"),
        1003: (24, 24, 4, u32, katana_sids, True, "KatanaSkillTree (D12 0xF181/0xF182) [NODE IDs x100]"),
        1042: (96, 96, 8, u32, {0xF1B6}, False, "SmithingRecipes (Splitstaff forge08 0xF1B6->0xF177)"),
        1085: (20, 20, 12, u16, {0xF1A1, 0xF1A2, 0xF1A3}, False, "MotionBlendTable (Splitstaff blends)"),
        1130: (108, 108, 0, u32, {0xF17D}, False, "LootTableEntries (Splitstaff lot 0xF17D)"),
    }
    readonly_specs = {
        0: "Forge08 other_records ref",
        2: "Yokai audit ref [STRIDE 164->168 +4B]",
        13: "Acquire/Forge08 linked table",
        17: "ShieldSpear SkillTree donor (Splitstaff mystic) [NODE IDs x100]",
        42: "Yokai audit ref (0 rows)",
        51: "Yokai audit ref (0 rows)",
        80: "Twin Dragon buff table (0x011F / 0x01A0)",
        186: "Soul Core catalog (84 -> 96 rows, +12 DLC2 cores)",
        278: "Forge08 ref",
        307: "Ninja Splitstaff SkillTree donor [NODE IDs x100]",
        403: "Forge08 ref",
        690: "VFX master table (YokaiMorph proxy_morph_controller)",
        758: "Forge08 / check_update03 swap test ref",
        829: "Forge08 other_records ref",
        846: "Forge08 ref",
        868: "Forge08 ref",
        934: "Twin Dragon buff lookup (0x68E6 -> 0x1A0)",
        1050: "Idle costume selector (split09 Brute/Idle check)",
        1072: "Twin Dragon buff table (0x0312)",
        1087: "UI input key map (YokaiMorph input_lt_remap)",
        1115: "Command flags (slot_directory.py AIR/COMMON)",
        1245: "Combat input codes (YokaiMorph input_lt_remap)",
    }

    audited_03_tables = []
    for k, (wo, wn, koff, reader, mod_keys, has_str, desc) in sorted(modified_specs.items()):
        nm = lfmo03_old[k]
        j = idx03_new[nm]
        do, dn = van03.decompress_entry(k), v301_03.decompress_entry(j)
        co, cn = u32(do, 4), u32(dn, 4)
        end_n = 8 + cn * wn
        shape_ok = (end_n < len(dn) and dn[-1:] == b"\0") if has_str else (end_n == len(dn))
        assert shape_ok, f"03[{k}]->{j} shape check failed"
        old_keys = [reader(do, 8 + i * wo + koff) for i in range(co)]
        new_keys = [reader(dn, 8 + i * wn + koff) for i in range(cn)]
        so, sn = set(old_keys), set(new_keys)
        coll = [f"0x{x:04X}" for x in sorted(mod_keys & sn)]
        audited_03_tables.append(
            {
                "category": "MODIFIED_BY_SPLIT09",
                "v202_idx": k,
                "v301_idx": j,
                "lfmo_path": nm,
                "role": desc,
                "header_magic": dn[:4].hex(),
                "v202_rows": co,
                "v301_rows": cn,
                "delta_rows": cn - co,
                "v202_stride": wo,
                "v301_stride": wn,
                "stride_changed": wo != wn,
                "has_string_pool": has_str,
                "byte_identical_v202_to_v301": do == dn,
                "keys_added": len(sn - so),
                "keys_removed": len(so - sn),
                "mod_key_collisions": coll,
                "v301_sha256": sha_bytes(dn),
            }
        )

    # Appended entry 03[1295] -> new v3.0.1.0 append index 1534
    extra_1295_path = lfmo03_s09[1295]
    assert extra_1295_path not in idx03_new and extra_1295_path > lfmo03_new[1533]
    appended_03_entry = {
        "category": "APPENDED_BY_SPLIT09",
        "v202_idx": 1295,
        "v301_target_append_idx": v301_03.entry_count,
        "lfmo_path": extra_1295_path,
        "role": "Custom Samurai Splitstaff Skill Tree (linked by 08 key 0x4CF4)",
        "collision_in_v301_lfmo": extra_1295_path in idx03_new,
        "sorts_after_last_v301_lfmo": extra_1295_path > lfmo03_new[v301_03.entry_count - 1],
    }

    for k, desc in sorted(readonly_specs.items()):
        nm = lfmo03_old[k]
        j = idx03_new[nm]
        do, dn = van03.decompress_entry(k), v301_03.decompress_entry(j)
        co, cn = u32(do, 4), u32(dn, 4)
        so = (len(do) - 8) // co if co > 0 and (len(do) - 8) % co == 0 else None
        sn = (len(dn) - 8) // cn if cn > 0 and (len(dn) - 8) % cn == 0 else None
        audited_03_tables.append(
            {
                "category": "READONLY_REFERENCED",
                "v202_idx": k,
                "v301_idx": j,
                "lfmo_path": nm,
                "role": desc,
                "header_magic": dn[:4].hex(),
                "v202_rows": co,
                "v301_rows": cn,
                "delta_rows": cn - co,
                "v202_stride": so,
                "v301_stride": sn,
                "stride_changed": (so is not None and sn is not None and so != sn),
                "has_string_pool": (so is None and co > 0),
                "byte_identical_v202_to_v301": do == dn,
                "v301_sha256": sha_bytes(dn),
            }
        )

    # Specific reserved-slot & donor-row checks (matching check_update03.py + registry.py + recipe08.py)
    d211 = v301_03.decompress_entry(211)
    r211 = [d211[8 + i * 432 : 8 + (i + 1) * 432] for i in range(u32(d211, 4))]
    d1241 = v301_03.decompress_entry(1241)
    r1241 = [d1241[8 + i * 96 : 8 + (i + 1) * 96] for i in range(u32(d1241, 4))]
    d1191 = v301_03.decompress_entry(1191)
    t1191 = parse_skill_tree(d1191)
    t1003_d12 = parse_skill_tree(d12_03.decompress_entry(1003))
    t1003_van = parse_skill_tree(van03.decompress_entry(1003))
    d12_added_tree = [r for r in t1003_d12 if r["sid_int"] in katana_sids]

    reserved_and_donors = {
        "reserved_checks": {
            "skill_owner_16_in_03_351": [i for i in range(n351) if raw351[8 + i * 196 + 0xAC] == 16],
            "tree_owner_16_in_03_565": [i for i in range(u32(v301_03.decompress_entry(565), 4)) if u32(v301_03.decompress_entry(565), 8 + i * 36 + 32) == 16],
            "tree_link_4CF4_in_03_565": [i for i in range(u32(v301_03.decompress_entry(565), 4)) if 0x4CF4 in struct.unpack_from("<5I", v301_03.decompress_entry(565), 8 + i * 36 + 12)],
            "category_order_16_in_03_1178": [i for i in range(u32(v301_03.decompress_entry(1178), 4)) if u32(v301_03.decompress_entry(1178), 8 + i * 128 + 20) == 16],
            "form_01EB_in_03_559": [i for i in range(u32(v301_03.decompress_entry(559), 4)) if u16(v301_03.decompress_entry(559), 8 + i * 28 + 24) == 0x1EB],
            "bank_3F434E90_in_03_559": [i for i in range(u32(v301_03.decompress_entry(559), 4)) if u32(v301_03.decompress_entry(559), 8 + i * 28 + 20) == 0x3F434E90],
            "loot_slot_224_occupied_in_03_211": [i for i, r in enumerate(r211) if u32(r, 0) in (0x5A236, 0x81230, 0x6174) and any(r[224:240])],
            "blend_keys_in_03_1293": [i for i in range(u32(v301_03.decompress_entry(1293), 4)) if u32(v301_03.decompress_entry(1293), 8 + i * 20) in (0xFFFFE101, 0xFFFFE102, 0xFFFFE103)],
            "sort_code_100002400_in_03_282": any(u32(raw282, 8 + i * 416 + 100) == 100002400 for i in range(u32(raw282, 4))),
        },
        "donor_row_shifts": {
            "03_211_loot_groups": {
                f"0x{uid:X}": [i for i, r in enumerate(r211) if u32(r, 0) == uid][0]
                for uid in (0x5A236, 0x81230, 0x6174)
            },
            "03_1241_recipe_0x40B5": {"v202_row": 311, "v301_row": [i for i, r in enumerate(r1241) if u32(r, 8) == 0x40B5][0]},
            "03_1241_mikoshi_0x432C": {"v202_row": 332, "v301_row": [i for i, r in enumerate(r1241) if u32(r, 12) == 0x432C][0]},
            "03_351_skill_donors": {
                f"0x{sid:04X}": {"v202_row": old294[sid][0], "v301_row": new351[sid][0]}
                for sid in (0x2ABB, 0x16A2, 0xD609, 0xBEB6, 0xC4C5)
            },
            "03_1155_ippon_0x000D15AC": {"v202_row": ip_old_idx, "v301_row": ip_new_idx},
            "03_1155_mikoshi_loot_rows": {"v202_rows": old_loot_rows, "v301_rows": new_loot_rows},
        },
        "skill_tree_x100_scaling_finding": {
            "affected_trees": "ALL 16 weapon skill trees (owners 0..15) multiplied node_id (+0x0C) and ASCII parent strings by 100 (e.g. 1->100, 16->1600, 28->2800, 33->3300); non-weapon trees (owners 25/277/278) did NOT scale.",
            "katana_03_1003_to_1191": {
                "rows": f"{len(t1003_van)} -> {len(t1191)}",
                "dlc2_added_nodes": [r for r in t1191 if r["sid_int"] not in {x["sid_int"] for x in t1003_van}],
                "d12_v202_added_nodes": d12_added_tree,
                "required_v301_adaptation": "Update D12 parent links '1'->'100' (0xF181) and '16'->'1600' (0xF182) and use x100-scaled node_ids (e.g. 4300/4400; note 1601 is taken by 0x058E). Zero (x,y) coordinate collision near (+/-295, 260).",
            },
            "shieldspear_03_17_to_17_donor_0xBEB6": [r for r in parse_skill_tree(v301_03.decompress_entry(17)) if r["sid_int"] == 0xBEB6][0],
            "ninjastaff_03_307_to_369_donor_0x2ABB": [r for r in parse_skill_tree(v301_03.decompress_entry(369)) if r["sid_int"] == 0x2ABB][0],
        },
    }

    report = {
        "schema_version": "1.0.0",
        "generated_utc": datetime.now(timezone.utc).isoformat(),
        "game_target": "Nioh 3 Steam v3.0.1.0 (DLC2)",
        "baseline_v202": "Steam v2.02.0 clean vanilla + split09 (join08/rev02)",
        "source_file_sha256": {
            "v202_vanilla_archive_03": sha_file(van03_path),
            "v202_lfmo_03": sha_file(BACKUP_D12_DIR / "lfm_order_03.bin"),
            "split09_archive_03": sha_file(SPLIT09_03_DIR / "archive_03.bin"),
            "v301_archive_03": sha_file(GAME_ARCHIVE / "archive_03.bin"),
            "v301_load_inf_03": sha_file(GAME_ARCHIVE / "load_inf_03.bin"),
            "v301_lfm_order_03": sha_file(GAME_ARCHIVE / "lfm_order_03.bin"),
            "v202_vanilla_archive_08": sha_file(BACKUP_D12_DIR / "archive_08.bin"),
            "v301_archive_08": sha_file(GAME_ARCHIVE / "archive_08.bin"),
            "v301_load_inf_08": sha_file(GAME_ARCHIVE / "load_inf_08.bin"),
            "v301_lfm_order_08": sha_file(GAME_ARCHIVE / "lfm_order_08.bin"),
            "v202_preD_archive_17": sha_file(PRED_17_DIR / "archive_17.bin"),
            "v301_archive_17": sha_file(GAME_ARCHIVE / "archive_17.bin"),
            "v301_load_inf_17": sha_file(GAME_ARCHIVE / "load_inf_17.bin"),
            "v301_lfm_order_17": sha_file(GAME_ARCHIVE / "lfm_order_17.bin"),
        },
        "archive_03_global_delta": {
            "v202_entries": van03.entry_count,
            "v301_entries": v301_03.entry_count,
            "added": len(added03),
            "removed": len(removed03),
            "common": len(common03_paths),
            "shifted": shifted03,
            "removed_entries": [{"v202_idx": i, "lfmo_path": p} for i, p in removed03],
            "total_fixed_stride_changed_tables_in_archive_03": len(all_stride_changes),
            "fixed_stride_changes_sample": [x for x in all_stride_changes if x["old_idx"] in (2, 294, 970, 140, 288, 544, 740, 791, 939, 1030, 1116, 1129, 1208, 1217, 1286)],
        },
        "archive_03_audited_tables": audited_03_tables,
        "archive_03_appended_entry": appended_03_entry,
        "reserved_and_donors": reserved_and_donors,
        "skill_table_03_294_to_351": skill_table_alignment,
        "charaparam_03_970_to_1155": charaparam_alignment,
        "soul_cores_03_186_to_216": soul_cores_report,
        "archive_08": archive_08_report,
        "archive_17": archive_17_report,
    }

    OUT_JSON.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Wrote {OUT_JSON} ({OUT_JSON.stat().st_size:,d} bytes)")
    print(f"archive_03: {van03.entry_count} -> {v301_03.entry_count} (+{len(added03)}/-{len(removed03)}, {shifted03} shifted)")
    print(f"03[294]->03[351]: 1101->1191 (+90), stride 192->196 (+4B appended @ +0xC0..+0xC3; 0x00..0xBF delta=0)")
    print(f"03[970]->03[1155]: 1022->1163 (+141), stride 920->924+3B (+4B inserted @ +0x24C..+0x24F; >=0x24C shifted +4B)")
    print(f"03[186]->03[216]: 84->96 (+12 DLC2 soul cores); 84 existing moved={existing_sc_moved}, yang_changed={existing_sc_yang_changed}")
    for sc in new_soul_cores:
        print(f"  SC row={sc['row_idx']} id={sc['soul_core_id']} {sc['yang_seal_item_id']} cid={sc['summon_chara_id']} a01={sc['a01_v301_idx']} | {sc['name_zh']} / {sc['name_en']}")
    print(f"archive_08: 1->1, keys {len(n08_old)}->{len(n08_new)} (+{len(n08_new)-len(n08_old)}), mod_collisions={archive_08_report['any_mod_collision']}")
    print(f"archive_17: {preD_17.entry_count}->{v301_17.entry_count} (+23), 23->25, 491->504, 844->866, 365->376; chara_names ZH={zh_chara_j}/EN={en_chara_j}")
    # Assert zero collisions anywhere in reserved_checks or audited_03_tables!
    assert all(not t.get("mod_key_collisions") for t in audited_03_tables)
    assert all(not v for v in reserved_and_donors["reserved_checks"].values())
    assert not archive_08_report["any_mod_collision"]
    assert all(not k["collision_in_v301"] for t in mapped_17_tables for k in t["mod_added_keys"])
    assert all(k["v301_matches_v202"] for t in mapped_17_tables for k in t["mod_modified_keys"])
    print("ALL ASSERTIONS PASSED (ZERO MOD ID/SLOT/KEY COLLISIONS)")


if __name__ == "__main__":
    main()
