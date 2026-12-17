"""Independent exhaustive offline verification suite for v2.0.0-beta1
modular archive_03 / archive_08 / archive_17 patch bank, 4 real fixtures,
ZH-CN + EN-US archive_17 localization, and uss_v2_pairing.json.

Verifies:
1. All 14 .n3lfmb packs strictly parsed per PATCH_FORMAT.md §3.1 (24B header, 48B fixed record header,
   zlib inflate, raw_sha256, exact EOF, 1:1 patch_bank_manifest.json SHA-256).
2. Independent composer simulation across ALL 10 valid (active_slots, yokai_suite, katana_d12, samurai_splitstaff)
   combinations — zero pack collisions, exact entry counts/strides, yokai=0 preserves 03[1155] vanilla.
3. All 4 real built fixtures (00_vanilla_active, 01_katana_only, 10_staff_only, 11_both):
   - LFMB / LoadInf / LFMO structural integrity + bit-for-bit untouched packed blocks.
   - Exact 1:1 entry match between .n3lfmb composer simulation and built fixtures.
   - 11_both archive_03/load_inf_03/lfm_order_03/archive_08/load_inf_08 byte-identical to Phase 1 arch_03_08_17.
4. Skill Table 03[351] (196B) across all 4 modes: unique sorted uid0/uid1/SID, 90 DLC2 untouched,
   112 stance unlocks, fixed uid0/uid1 making 10_staff_only staff rows 100% byte-identical to 11_both,
   slot_directory._eligibility checks.
5. Weapon Skill Tree DAG learn/relearn simulation across all 16/17 weapon trees on ALL 4 modes,
   verifying BOTH ZH-CN (17[504/256/297]) AND EN-US (17[757/736/723]) skill names!
6. End-to-end Forge / Equip / Drop chains + 03[1178] byte-identity vs v2.02 staff_category.inc + 96 Soul Cores.
7. Bilingual archive_17 readback (ZH-CN 25/504/866 + EN-US 677/757/882) on ALL 4 fixtures (UTF-16LE, 0 removed keys).
8. 1:1 SHA-256 verification of uss_v2_pairing.json across all 4 fixtures & row digests.

Usage:
    & 'python' -B -I -X utf8 DLC2_v301/build/arch_03_08_17_v2/verify_03_08_17_v2.py
"""
from __future__ import annotations

from collections import deque
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
V301_BASE = ROOT / "DLC2_v301/baseline/v301_vanilla/archive"
P1_ARCH_DIR = ROOT / "DLC2_v301/build/arch_03_08_17/archive"
V202_VAN = ROOT / "dist/Nioh3_ModSuite_v1.0.0-rc2/payload/profiles/Standalone_FullSkates"
SPLIT09_DIR = ROOT / "Wave11_next/P1_20261215/next/join08/rev02/payload/archive"
UI02_CAT_INC = ROOT / "Wave11_next/P1_20261215/next/join08/ui02/project/src/staff_category.inc"

FIXTURES_DIR = HERE / "fixtures"
PATCH_BANK_DIR = HERE / "patch_bank"
BANK_MANIFEST_PATH = HERE / "patch_bank_manifest.json"
PAIRING_PATH = HERE / "uss_v2_pairing.json"
BUILD_MANIFEST_PATH = HERE / "build_v2_manifest.json"
REPORT_PATH = HERE / "verification_report_v2.json"

sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/re_archive/scripts"))
sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/verify"))
sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/re_catalog"))
import lfmb_tool as lfio
from independent_parsers import LfmbArchive, LoadInf
from slot_directory import _eligibility

STAFF_GROUND_SIDS = (
    0xF17A, 0xF190, 0xF191, 0xF192, 0xF195, 0xF196, 0xF197, 0xF198,
    0xF199, 0xF19A, 0xF19C, 0xF19B, 0xF19D, 0xF19E, 0xF19F,
)
SENSHIN_KEYS = (0x03FA4BD7, 0x03E0C22A, 0x03CDEB16)
SENSHIN_OLD = {
    k: f"^00~LIGHT_ATTACK~^05~CAPTION_PLUS~^02~PLAYER_MOVE_{s}~\0"
    for k, s in zip(SENSHIN_KEYS, ("FORWARD", "BACKWARD", "LEFT_RIGHT_WITH_SLASH"))
}
SENSHIN_NEW_ZH = {k: f"专心{s}式 ^00~HEAVY_ATTACK~\0" for k, s in zip(SENSHIN_KEYS, "一二三")}
SENSHIN_NEW_EN = {k: f"Senshin {s} ^00~HEAVY_ATTACK~\0" for k, s in zip(SENSHIN_KEYS, ("I", "II", "III"))}


def u16(b: bytes, o: int) -> int:
    return struct.unpack_from("<H", b, o)[0]


def u32(b: bytes, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def f32(b: bytes, o: int) -> float:
    return struct.unpack_from("<f", b, o)[0]


def sha_file(p: Path) -> str:
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def parse_names8(raw: bytes) -> dict[int, str]:
    cnt = u32(raw, 4)
    out: dict[int, str] = {}
    for i in range(8, 8 + cnt * 8, 8):
        key, rel = struct.unpack_from("<Ii", raw, i)
        assert key not in out and 0 <= i + rel < len(raw)
        out[key] = raw[i + rel : raw.index(b"\0", i + rel)].decode("ascii")
    return out


def parse_phrases17(raw: bytes) -> dict[int, str]:
    out: dict[int, str] = {}
    p = 0
    while p < len(raw):
        k, n = struct.unpack_from("<II", raw, p)
        assert k not in out and p + 8 + n * 2 <= len(raw) and n >= 1
        s = raw[p + 8 : p + 8 + n * 2].decode("utf-16le")
        assert s.endswith("\0")
        out[k] = s
        p += 8 + n * 2
    assert p == len(raw)
    return out


def parse_tree(raw: bytes) -> list[dict]:
    assert raw[:4] == b"\x00\x22\x04\x20"
    cnt = u32(raw, 4)
    split = 8 + 24 * cnt
    assert split < len(raw) and raw[-1:] == b"\0"
    rows = []
    for i in range(cnt):
        r = raw[8 + i * 24 : 8 + (i + 1) * 24]
        soff, sid, f8, nid = struct.unpack_from("<4I", r, 0)
        x, y = struct.unpack_from("<ff", r, 16)
        tok = raw[split + soff : raw.index(b"\0", split + soff)].decode("ascii")
        rows.append({"idx": i, "sid": sid, "f8": f8, "nid": nid, "x": x, "y": y, "parent": tok})
    return rows


def parse_n3lfmb(path: Path) -> tuple[int, list[dict]]:
    """Independent strict parser per PATCH_FORMAT.md §3.1 (24B header, 48B fixed record header)."""
    data = path.read_bytes()
    assert len(data) >= 24
    magic, version, vol, count, flags, reserved = struct.unpack_from("<4s5I", data, 0)
    assert magic == b"N3LF" and version == 1 and vol in (1, 2, 3, 6, 8, 17)
    assert flags == 0 and reserved == 0 and count >= 1
    pos = 24
    recs = []
    for _ in range(count):
        assert pos + 48 <= len(data)
        entry_idx, op, target_comp, path_len, raw_size, zlib_size, raw_sha = struct.unpack_from("<IBBHII32s", data, pos)
        pos += 48
        assert op in (0, 1)
        assert pos + path_len <= len(data)
        lfmo_path = data[pos : pos + path_len].decode("ascii")
        pos += path_len
        if op == 0:
            assert path_len == 0 and target_comp in (0, 1, 0xFF)
        else:
            assert path_len > 0 and not lfmo_path.startswith("/") and target_comp in (0, 1)
        payload_len = zlib_size if zlib_size > 0 else raw_size
        assert pos + payload_len <= len(data)
        payload = data[pos : pos + payload_len]
        pos += payload_len
        raw = zlib.decompress(payload) if zlib_size > 0 else payload
        assert len(raw) == raw_size
        assert hashlib.sha256(raw).digest() == raw_sha
        recs.append({
            "entry_index": entry_idx,
            "op": op,
            "target_is_compressed": target_comp,
            "lfmo_path": lfmo_path,
            "raw": raw,
            "raw_sha256": raw_sha.hex().upper(),
        })
    assert pos == len(data), f"{path.name}: trailing bytes {len(data) - pos}"
    return vol, recs


def simulate_tree_dag(
    nodes: list[dict],
    expected_owner: int,
    skills_by_sid: dict[int, bytes],
    texts_by_sid: dict[int, bytes],
    p_zh: dict[int, str],
    p_en: dict[int, str],
    label: str,
) -> dict:
    nids = [n["nid"] for n in nodes]
    sids = [n["sid"] for n in nodes]
    assert len(set(nids)) == len(nids), f"{label}: duplicate nid"
    assert len(set(sids)) == len(sids), f"{label}: duplicate sid"
    by_nid = {n["nid"]: n for n in nodes}
    children: dict[int, list[int]] = {nid: [] for nid in nids}
    parents_of: dict[int, list[int]] = {nid: [] for nid in nids}
    roots = []
    for n in nodes:
        sid = n["sid"]
        assert sid in skills_by_sid and sid in texts_by_sid
        srow = skills_by_sid[sid]
        assert srow[0xAC] == expected_owner and u32(srow, 0xC0) == 1
        nk = u32(texts_by_sid[sid], 0x0C)
        if nk != 0:
            assert nk in p_zh and len(p_zh[nk].rstrip("\0")) > 0, f"{label}: SID 0x{sid:04X} missing ZH name 0x{nk:08X}"
            assert nk in p_en and len(p_en[nk].rstrip("\0")) > 0, f"{label}: SID 0x{sid:04X} missing EN name 0x{nk:08X}"
        if n["parent"] in ("\x1bZ", "0"):
            roots.append(n["nid"])
        else:
            for p_str in n["parent"].split(":"):
                p_nid = int(p_str)
                assert p_nid in by_nid, f"{label}: dangling parent {p_nid}"
                children[p_nid].append(n["nid"])
                parents_of[n["nid"]].append(p_nid)
    in_deg = {nid: len(parents_of[nid]) for nid in nids}
    q = deque(nid for nid in nids if in_deg[nid] == 0)
    assert set(q) == set(roots) and len(roots) >= 1
    learned = []
    while q:
        cur = q.popleft()
        learned.append(cur)
        for ch in children[cur]:
            in_deg[ch] -= 1
            if in_deg[ch] == 0:
                q.append(ch)
    assert len(learned) == len(nodes)
    reset_set = set(learned)
    for nid in reversed(learned):
        assert all(ch not in reset_set for ch in children[nid])
        reset_set.remove(nid)
    assert not reset_set
    return {"nodes": len(nodes), "roots": len(roots), "all_x100": all(nid >= 100 for nid in nids)}


def composer_select_packs(active: bool, yokai: bool, katana: bool, staff: bool) -> list[str]:
    """Exact pack selection rule matching PATCH_FORMAT.md §2."""
    if katana or staff:
        assert active, "dependency rule violation"
    packs: list[str] = []
    if active:
        packs.append(f"a03/skill351_a1_k{int(katana)}_s{int(staff)}.n3lfmb")
    if katana or staff:
        packs.append(f"a03/textlinks1094_k{int(katana)}_s{int(staff)}.n3lfmb")
        packs.append(f"a17/loc_k{int(katana)}_s{int(staff)}.n3lfmb")
    if yokai:
        packs.append("a03/charaparam1155_yokai.n3lfmb")
    if katana:
        packs.append("a03/katana_d12_tree.n3lfmb")
    if staff:
        packs.append("a03/splitstaff_entries.n3lfmb")
        packs.append("a08/splitstaff.n3lfmb")
    return packs


def main() -> None:
    bank_manifest = json.loads(BANK_MANIFEST_PATH.read_bytes())
    pairing = json.loads(PAIRING_PATH.read_bytes())
    build_manifest = json.loads(BUILD_MANIFEST_PATH.read_bytes())

    # 1. Verify all 14 .n3lfmb packs strictly per PATCH_FORMAT.md §3.1
    expected_packs = {
        "a03/skill351_a1_k0_s0.n3lfmb": 3,
        "a03/skill351_a1_k1_s0.n3lfmb": 3,
        "a03/skill351_a1_k0_s1.n3lfmb": 3,
        "a03/skill351_a1_k1_s1.n3lfmb": 3,
        "a03/textlinks1094_k1_s0.n3lfmb": 3,
        "a03/textlinks1094_k0_s1.n3lfmb": 3,
        "a03/textlinks1094_k1_s1.n3lfmb": 3,
        "a03/charaparam1155_yokai.n3lfmb": 3,
        "a03/katana_d12_tree.n3lfmb": 3,
        "a03/splitstaff_entries.n3lfmb": 3,
        "a08/splitstaff.n3lfmb": 8,
        "a17/loc_k1_s0.n3lfmb": 17,
        "a17/loc_k0_s1.n3lfmb": 17,
        "a17/loc_k1_s1.n3lfmb": 17,
    }
    assert set(bank_manifest["packs"].keys()) == set(expected_packs.keys())
    parsed_packs: dict[str, tuple[int, list[dict]]] = {}
    for rel, exp_vol in expected_packs.items():
        p = PATCH_BANK_DIR / rel
        assert p.is_file(), f"missing pack {rel}"
        info = bank_manifest["packs"][rel]
        assert p.stat().st_size == info["size_bytes"]
        assert sha_file(p).upper() == info["sha256"]
        vol, recs = parse_n3lfmb(p)
        assert vol == exp_vol
        parsed_packs[rel] = (vol, recs)

    # Check splitstaff_entries append record specifically
    _, staff_recs = parsed_packs["a03/splitstaff_entries.n3lfmb"]
    app_recs = [r for r in staff_recs if r["op"] == 1]
    assert len(app_recs) == 1
    assert app_recs[0]["entry_index"] == 1534 and app_recs[0]["target_is_compressed"] == 0
    assert app_recs[0]["lfmo_path"] == "FF/FF82B8DD398AD4C282D5AE7E7F872F66A599808DF6911CE762F8A70CB788B3"

    # Load clean v3.0.1.0 vanilla references
    base03 = LfmbArchive(V301_BASE / "archive_03.bin")
    base08 = LfmbArchive(V301_BASE / "archive_08.bin")
    base17 = LfmbArchive(V301_BASE / "archive_17.bin")
    lfmo03_base = lfio.parse_lfmo(V301_BASE / "lfm_order_03.bin")
    van202_03 = LfmbArchive(V202_VAN / "archive_03.bin")
    s09_03 = LfmbArchive(SPLIT09_DIR / "archive_03.bin")
    old294_sids = {u32(van202_03.decompress_entry(294), 8 + i * 192 + 24) for i in range(1101)}
    raw294_s09 = s09_03.decompress_entry(294)
    raw917_s09 = s09_03.decompress_entry(917)

    # Load v2.02 staff_category.inc reference bytes
    cold_match = re.search(r"cold\{([^}]+)\}", UI02_CAT_INC.read_text(encoding="utf-8"))
    assert cold_match is not None
    v202_cold_bytes = bytes(int(x.strip(), 16) for x in cold_match.group(1).split(","))

    # Preload vanilla base archive_17 tables for ZH + EN readback
    p25_base = parse_phrases17(base17.decompress_entry(25))
    p504_base = parse_phrases17(base17.decompress_entry(504))
    p866_base = parse_phrases17(base17.decompress_entry(866))
    p677_base = parse_phrases17(base17.decompress_entry(677))
    p757_base = parse_phrases17(base17.decompress_entry(757))
    p882_base = parse_phrases17(base17.decompress_entry(882))
    p_zh_dlc = parse_phrases17(base17.decompress_entry(256)) | parse_phrases17(base17.decompress_entry(297))
    p_en_dlc = parse_phrases17(base17.decompress_entry(736)) | parse_phrases17(base17.decompress_entry(723))
    n08_base = parse_names8(base08.decompress_entry(0))

    raw351_base = base03.decompress_entry(351)
    rows351_base = [raw351_base[8 + i * 196 : 8 + (i + 1) * 196] for i in range(1191)]
    raw1094_base = base03.decompress_entry(1094)
    rows1094_base = [raw1094_base[8 + i * 148 : 8 + (i + 1) * 148] for i in range(1191)]
    raw1155_base = base03.decompress_entry(1155)

    # 2. Simulate composer across ALL 10 valid (active, yokai, katana, staff) combinations!
    valid_combos = [
        (False, False, False, False),
        (False, True,  False, False),
        (True,  False, False, False),
        (True,  True,  False, False),  # 00_vanilla_active
        (True,  False, True,  False),
        (True,  True,  True,  False),  # 01_katana_only
        (True,  False, False, True),
        (True,  True,  False, True),   # 10_staff_only
        (True,  False, True,  True),
        (True,  True,  True,  True),   # 11_both
    ]
    combo_summaries = {}
    for act_on, yok_on, k_on, s_on in valid_combos:
        sel_packs = composer_select_packs(act_on, yok_on, k_on, s_on)
        by_vol: dict[int, dict[int, bytes]] = {3: {}, 8: {}, 17: {}}
        for rel in sel_packs:
            vol, recs = parsed_packs[rel]
            for r in recs:
                ei = r["entry_index"]
                assert ei not in by_vol[vol], f"pack collision on vol {vol} entry {ei} in combo {(act_on, yok_on, k_on, s_on)}"
                by_vol[vol][ei] = r["raw"]

        # Verify expected entry sets for each combo
        exp03 = set()
        if act_on:
            exp03.add(351)
        if k_on or s_on:
            exp03.add(1094)
        if yok_on:
            exp03.add(1155)
        if k_on:
            exp03.add(1191)
        if s_on:
            exp03 |= {123, 211, 282, 559, 565, 1178, 1241, 1293, 1347, 1534}
        assert set(by_vol[3].keys()) == exp03
        assert set(by_vol[8].keys()) == ({0} if s_on else set())
        exp17 = set()
        if k_on:
            exp17 |= {504, 757, 866, 882}
        if s_on:
            exp17 |= {25, 677, 866, 882}
        assert set(by_vol[17].keys()) == exp17

        # Verify 03[1155] is untouched vanilla whenever yokai_suite=False
        raw1155 = by_vol[3].get(1155, raw1155_base)
        if not yok_on:
            assert raw1155 == raw1155_base
        else:
            ip = 8 + 923 * 924
            assert u32(raw1155, ip + 0x120) == 135 and abs(f32(raw1155, ip + 0x2E0) - 1.25) < 1e-4

        label = f"a{int(act_on)}_y{int(yok_on)}_k{int(k_on)}_s{int(s_on)}"
        combo_summaries[label] = {
            "packs": sel_packs,
            "03_touched": sorted(by_vol[3].keys()),
            "08_touched": sorted(by_vol[8].keys()),
            "17_touched": sorted(by_vol[17].keys()),
        }

    # 3. Exhaustive verification of ALL 4 real built fixtures
    fixture_specs = [
        ("00_vanilla_active", True, True, False, False, 1191),
        ("01_katana_only",    True, True, True,  False, 1193),
        ("10_staff_only",     True, True, False, True,  1214),
        ("11_both",           True, True, True,  True,  1216),
    ]
    rows351_by_fixture: dict[str, list[bytes]] = {}
    fixture_reports = {}

    for fname, act_on, yok_on, k_on, s_on, exp_rows in fixture_specs:
        fdir = FIXTURES_DIR / fname / "archive"
        a03 = LfmbArchive(fdir / "archive_03.bin")
        i03 = LoadInf(fdir / "load_inf_03.bin")
        l03 = lfio.parse_lfmo(fdir / "lfm_order_03.bin")
        a08 = LfmbArchive(fdir / "archive_08.bin")
        i08 = LoadInf(fdir / "load_inf_08.bin")
        a17 = LfmbArchive(fdir / "archive_17.bin")
        i17 = LoadInf(fdir / "load_inf_17.bin")

        assert not (a03.errors or i03.errors or i03.verify_against_archive(a03))
        assert not (a08.errors or i08.errors or i08.verify_against_archive(a08))
        assert not (a17.errors or i17.errors or i17.verify_against_archive(a17))

        exp_03_count = 1535 if s_on else 1534
        assert a03.entry_count == len(l03) == exp_03_count
        assert all(l03[i] == lfmo03_base[i] for i in range(1534))
        assert sorted(l03.values()) == list(l03.values())

        # Cross-verify fixture entries 1:1 against .n3lfmb composer simulation!
        sel_packs = composer_select_packs(act_on, yok_on, k_on, s_on)
        sim: dict[int, dict[int, bytes]] = {3: {}, 8: {}, 17: {}}
        for rel in sel_packs:
            vol, recs = parsed_packs[rel]
            for r in recs:
                sim[vol][r["entry_index"]] = r["raw"]

        # Verify untouched packed blocks bit-for-bit on 03 and 17
        for idx in range(1534):
            if idx in sim[3]:
                assert a03.decompress_entry(idx) == sim[3][idx], f"{fname} 03[{idx}] drift vs .n3lfmb"
            else:
                eo, en = base03.entries[idx], a03.entries[idx]
                assert (eo.uncomp_size, eo.comp_size, eo.is_compressed) == (en.uncomp_size, en.comp_size, en.is_compressed)
                assert base03.data[eo.offset : eo.offset + eo.comp_size] == a03.data[en.offset : en.offset + en.comp_size]
        if s_on:
            assert a03.decompress_entry(1534) == sim[3][1534]
            assert a03.entries[1534].is_compressed == 0

        if s_on:
            assert a08.decompress_entry(0) == sim[8][0]
        else:
            assert (fdir / "archive_08.bin").read_bytes() == (V301_BASE / "archive_08.bin").read_bytes()

        for idx in range(920):
            if idx in sim[17]:
                assert a17.decompress_entry(idx) == sim[17][idx], f"{fname} 17[{idx}] drift vs .n3lfmb"
            else:
                eo, en = base17.entries[idx], a17.entries[idx]
                assert (eo.uncomp_size, eo.comp_size, eo.is_compressed) == (en.uncomp_size, en.comp_size, en.is_compressed)
                assert base17.data[eo.offset : eo.offset + eo.comp_size] == a17.data[en.offset : en.offset + en.comp_size]

        # Verify 03[351] SkillTable
        raw351 = a03.decompress_entry(351)
        assert u32(raw351, 4) == exp_rows and len(raw351) == 8 + exp_rows * 196
        rows351 = [raw351[8 + i * 196 : 8 + (i + 1) * 196] for i in range(exp_rows)]
        rows351_by_fixture[fname] = rows351
        u0s = [u32(r, 0) for r in rows351]
        u1s = [u32(r, 4) for r in rows351]
        sids = [u32(r, 24) for r in rows351]
        assert len(set(u0s)) == exp_rows and u0s == sorted(u0s) and max(u0s) <= 20962
        assert len(set(u1s)) == exp_rows and u1s == sorted(u1s) and min(u1s) == 20963 and max(u1s) <= 45612
        assert len(set(sids)) == exp_rows

        dlc2_untouched = stance_changed = 0
        for i in range(1191):
            rb, rn = rows351_base[i], rows351[i]
            sid = u32(rb, 24)
            if sid not in old294_sids:
                assert rb == rn
                dlc2_untouched += 1
            elif rb != rn:
                diffs = [j for j in range(196) if rb[j] != rn[j]]
                assert set(diffs) <= {0xBA, 0xBB, 0xBC} and rn[0xBA:0xBD] == b"\x01\x01\x01"
                assert rb[0xAC] != 10 and not (rb[0xAC] == 12 and u16(rb, 0x2C) == 7)
                stance_changed += 1
        assert dlc2_untouched == 90 and stance_changed == 112

        skills_by_sid = {u32(r, 24): r for r in rows351}
        if k_on:
            assert rows351[1191][8:192] == raw294_s09[8 + 1101 * 192 + 8 : 8 + 1102 * 192] and u32(rows351[1191], 0xC0) == 1
            assert rows351[1192][8:192] == raw294_s09[8 + 1102 * 192 + 8 : 8 + 1103 * 192] and u32(rows351[1192], 0xC0) == 1
            assert all(all(_eligibility(skills_by_sid[0xF181], 0, g)) for g in (2, 3, 4))
        if s_on:
            sb = 1193 if k_on else 1191
            for k in range(23):
                assert rows351[sb + k][8:192] == raw294_s09[8 + (1103 + k) * 192 + 8 : 8 + (1104 + k) * 192]
                assert u32(rows351[sb + k], 0xC0) == 1
            for sid in STAFF_GROUND_SIDS:
                assert all(all(_eligibility(skills_by_sid[sid], 16, g)) for g in (2, 3, 4))
                assert not any(_eligibility(skills_by_sid[sid], 11, 9))

        # Verify 03[1094] SkillTextLinks
        raw1094 = a03.decompress_entry(1094)
        assert u32(raw1094, 4) == exp_rows and len(raw1094) == 8 + exp_rows * 148
        rows1094 = [raw1094[8 + i * 148 : 8 + (i + 1) * 148] for i in range(exp_rows)]
        assert rows1094[:1191] == rows1094_base
        sids_1094 = [u32(r, 0) for r in rows1094]
        assert len(set(sids_1094)) == exp_rows and set(sids_1094) == set(sids)
        assert sids[1191:] == sids_1094[1191:]
        texts_by_sid = {u32(r, 0): r for r in rows1094}

        # Verify archive_17 BOTH ZH-CN (25, 504, 866) AND EN-US (677, 757, 882)!
        p25 = parse_phrases17(a17.decompress_entry(25))
        p504 = parse_phrases17(a17.decompress_entry(504))
        p866 = parse_phrases17(a17.decompress_entry(866))
        p677 = parse_phrases17(a17.decompress_entry(677))
        p757 = parse_phrases17(a17.decompress_entry(757))
        p882 = parse_phrases17(a17.decompress_entry(882))

        if s_on:
            assert p25 == (p25_base | {0x01F9A531: "见越锡杖（武士）\0"})
            assert p677 == (p677_base | {0x01F9A531: "Mikoshi's Khakkhara (Samurai)\0"})
        else:
            assert p25 == p25_base and p677 == p677_base

        if k_on:
            assert len(p504) == len(p504_base) + 4 and p504[0x02F9A540] == "斩铁剑\0" and p504[0x02F9A542] == "专心\0"
            assert len(p757) == len(p757_base) + 4 and p757[0x02F9A540] == "Zantetsuken\0" and p757[0x02F9A542] == "Senshin\0"
            assert all(p504[k] == v for k, v in p504_base.items())
            assert all(p757[k] == v for k, v in p757_base.items())
        else:
            assert p504 == p504_base and p757 == p757_base

        exp_866 = dict(p866_base)
        exp_882 = dict(p882_base)
        if k_on:
            exp_866.update(SENSHIN_NEW_ZH)
            exp_882.update(SENSHIN_NEW_EN)
        if s_on:
            exp_866[0x03FC90B1] = "武士机关棍\0"
            exp_882[0x03FC90B1] = "SAMURAI SPLITSTAVES\0"
        assert p866 == exp_866, f"{fname}: 17[866] mismatch"
        assert p882 == exp_882, f"{fname}: 17[882] mismatch"

        # Verify ALL 16/17 Weapon Skill Tree DAGs with BOTH ZH-CN & EN-US name lookup!
        n08 = parse_names8(a08.decompress_entry(0))
        assert len(n08) == (9518 if s_on else 9514)
        idx03_by_name = {v: k for k, v in l03.items()}
        raw565 = a03.decompress_entry(565)
        cnt565 = u32(raw565, 4)
        assert cnt565 == (21 if s_on else 20)
        p_zh_all = p504 | p_zh_dlc
        p_en_all = p757 | p_en_dlc
        tree_checks = {}
        for i in range(cnt565):
            r = raw565[8 + i * 36 : 8 + (i + 1) * 36]
            owner = u32(r, 32)
            tkey = u32(r, 12)
            if owner in range(17):
                t_idx = idx03_by_name["/" + n08[tkey]]
                nodes = parse_tree(a03.decompress_entry(t_idx))
                tree_checks[f"owner_{owner}_03_{t_idx}"] = simulate_tree_dag(
                    nodes, owner, skills_by_sid, texts_by_sid, p_zh_all, p_en_all, f"{fname}:owner{owner}"
                )
        assert len(tree_checks) == (17 if s_on else 16)
        assert tree_checks["owner_0_03_1191"]["nodes"] == (49 if k_on else 47)
        if s_on:
            assert tree_checks["owner_16_03_1534"]["nodes"] == 23

        # Verify Forge / Equip / Drop chains when s_on + Soul Cores
        raw282 = a03.decompress_entry(282)
        items_by_id = {u16(raw282, 8 + i * 416 + 0x152): raw282[8 + i * 416 : 8 + (i + 1) * 416] for i in range(u32(raw282, 4))}
        if s_on:
            assert len(items_by_id) == 3787
            assert u32(items_by_id[0xF177], 0x68) == 0x01F9A531 and 0x01F9A531 in p25 and 0x01F9A531 in p677
            assert u32(items_by_id[0xF177], 0x6C) == 0x01663193 and 0x01663193 in p677
            raw1178 = a03.decompress_entry(1178)
            assert u32(raw1178, 4) == 24
            cold_row = raw1178[8 + 23 * 128 : 8 + 24 * 128]
            assert cold_row == v202_cold_bytes
            raw1241 = a03.decompress_entry(1241)
            assert u32(raw1241, 4) == 1064
            f1b6 = raw1241[8 + 1063 * 96 : 8 + 1064 * 96]
            assert (u32(f1b6, 8), u32(f1b6, 12), u32(f1b6, 88), u32(f1b6, 92)) == (0xF1B6, 0xF177, 0, 0)
            raw1347 = a03.decompress_entry(1347)
            lots = {u32(raw1347, 8 + i * 108): raw1347[8 + i * 108 : 8 + (i + 1) * 108] for i in range(u32(raw1347, 4))}
            assert u32(lots[0xF17D], 40) == 0xF177
        else:
            assert len(items_by_id) == 3785

        # Soul Cores 96 (95 usable) + CharaParam Ippon row 923
        raw1155 = a03.decompress_entry(1155)
        assert len(raw1155) == 8 + 1163 * 924 + 3489 and raw1155[8 + 1163 * 924 :] == b"\x1bZ\x00" * 1163
        charas_race = {u32(raw1155, 8 + i * 924 + 0x64): u32(raw1155, 8 + i * 924 + 0x80) for i in range(1163)}
        raw216 = a03.decompress_entry(216)
        usable = sum(1 for i in range(96) if (y := u32(raw216, 8 + i * 84 + 24)) != 0 and charas_race[u32(items_by_id[y], 0x54)] == 6)
        assert usable == 95

        fixture_reports[fname] = {
            "archive_03_entries": a03.entry_count,
            "skill_rows": exp_rows,
            "trees_verified_zh_and_en": len(tree_checks),
            "archive_17_changed": sorted(sim[17].keys()),
            "soul_cores_usable": usable,
            "status": "PASS",
        }

    # 4. Prove 10_staff_only staff rows [1191..1213] == 11_both staff rows [1193..1215] byte-for-byte!
    assert rows351_by_fixture["10_staff_only"][1191:1214] == rows351_by_fixture["11_both"][1193:1216]

    # 5. Prove 11_both archive_03/load_inf_03/lfm_order_03/archive_08/load_inf_08 == Phase 1 byte-for-byte!
    for fn in ("archive_03.bin", "load_inf_03.bin", "lfm_order_03.bin", "archive_08.bin", "load_inf_08.bin"):
        assert sha_file(FIXTURES_DIR / "11_both/archive" / fn) == sha_file(P1_ARCH_DIR / fn)

    # 6. Cross-verify uss_v2_pairing.json 1:1 against real built fixtures & row digests!
    assert pairing["stride"] == 196 and pairing["original_count"] == 1191
    assert len(pairing["original_active_hashes_bytes"]) == 1191
    assert len(pairing["original_vanilla_hashes_bytes"]) == 1191
    assert len(pairing["original_vanilla_112"]) == 112
    for i in range(1191):
        ha = hashlib.sha256(rows351_by_fixture["00_vanilla_active"][i]).digest()
        hv = hashlib.sha256(rows351_base[i]).digest()
        assert bytes(pairing["original_active_hashes_bytes"][i]) == ha and pairing["original_active_hashes_hex"][i] == ha.hex()
        assert bytes(pairing["original_vanilla_hashes_bytes"][i]) == hv and pairing["original_vanilla_hashes_hex"][i] == hv.hex()
    for rec in pairing["original_vanilla_112"]:
        ri = rec["row_idx"]
        assert bytes(rec["vanilla_bytes"]) == hashlib.sha256(rows351_base[ri]).digest()
        assert bytes(rec["active_bytes"]) == hashlib.sha256(rows351_by_fixture["00_vanilla_active"][ri]).digest()
        assert rec["vanilla_sha256"] != rec["active_sha256"]
    for kg in pairing["katana_ground"]:
        for mname in ("01_katana_only", "11_both"):
            h = hashlib.sha256(rows351_by_fixture[mname][kg["row_idx"]]).digest()
            assert bytes(kg["bytes"]) == h and u32(rows351_by_fixture[mname][kg["row_idx"]], 24) == int(kg["sid"], 16)
    for sg10, sg11 in zip(pairing["staff_ground_10_staff_only"], pairing["staff_ground_11_both"], strict=True):
        h10 = hashlib.sha256(rows351_by_fixture["10_staff_only"][sg10["row_idx"]]).digest()
        h11 = hashlib.sha256(rows351_by_fixture["11_both"][sg11["row_idx"]]).digest()
        assert bytes(sg10["bytes"]) == h10 == h11 == bytes(sg11["bytes"])
        assert sg10["row_idx"] + 2 == sg11["row_idx"]
    for fname in ("00_vanilla_active", "01_katana_only", "10_staff_only", "11_both"):
        fm = pairing["fixtures"][fname]
        assert sha_file(ROOT / fm["archive_03_rel"]) == fm["archive_03_sha256"]
        assert sha_file(ROOT / fm["load_inf_03_rel"]) == fm["load_inf_03_sha256"]
        assert sha_file(ROOT / fm["lfm_order_03_rel"]) == fm["lfm_order_03_sha256"]
    assert bytes(pairing["staff_category_03_1178"]["cold_bytes"]) == v202_cold_bytes
    assert sha_file(PAIRING_PATH).upper() == build_manifest["uss_v2_pairing_sha256"]
    assert sha_file(BANK_MANIFEST_PATH).upper() == build_manifest["patch_bank_manifest_sha256"]

    report = {
        "status": "PASS",
        "offline": True,
        "packs_verified": len(parsed_packs),
        "patch_bank_total_bytes": bank_manifest["total_size_bytes"],
        "valid_combinations_simulated": len(combo_summaries),
        "combinations": combo_summaries,
        "fixtures_verified": fixture_reports,
        "staff_10_vs_11_row_bytes_identical": True,
        "phase1_11_both_03_08_byte_identical": True,
        "en_us_and_zh_cn_archive_17_verified": True,
        "uss_v2_pairing_verified": True,
    }
    REPORT_PATH.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print("PASS ALL v2.0.0-beta1 OFFLINE VERIFICATION CHECKS (arch_03_08_17_v2):")
    print(f"  14/14 .n3lfmb packs strictly parsed & SHA-256 verified ({bank_manifest['total_size_bytes']:,d} B total)")
    print(f"  10/10 valid (active, yokai, katana, staff) composer combinations simulated with 0 collisions")
    print("  4/4 real fixtures (00/01/10/11) verified 1:1 against .n3lfmb + Phase 1 11_both byte-identical")
    print("  All 16/17 weapon skill tree DAGs verified in BOTH ZH-CN (504/256/297) & EN-US (757/736/723)")
    print("  Bilingual archive_17 (ZH 25/504/866 + EN 677/757/882), Forge/Equip/Drop, 96 Soul Cores & uss_v2_pairing.json PASSED")


if __name__ == "__main__":
    main()
