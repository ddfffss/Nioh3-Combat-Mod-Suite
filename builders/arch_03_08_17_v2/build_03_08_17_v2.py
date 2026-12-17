"""Reproducible, LFMO-name-driven modular v2.0.0-beta1 builder for Nioh 3 Steam v3.0.1.0 (DLC2)
archive_03, archive_08, and archive_17 with full ZH-CN + EN-US localization and 4 extension modes.

Usage:
    & 'python' -B -I -X utf8 DLC2_v301/build/arch_03_08_17_v2/build_03_08_17_v2.py

Strictly READ-ONLY against DLC2_v301/baseline/v301_vanilla/, DLC2_v301/build/arch_03_08_17/,
dist/, and Wave11_next/. Writes ONLY inside DLC2_v301/build/arch_03_08_17_v2/.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
V301_BASELINE_DIR = ROOT / "DLC2_v301/baseline/v301_vanilla/archive"
V301_MANIFEST_PATH = ROOT / "DLC2_v301/baseline/v301_manifest.json"
V202_VANILLA_03_DIR = ROOT / "dist/Nioh3_ModSuite_v1.0.0-rc2/payload/profiles/Standalone_FullSkates"
SPLIT09_03_DIR = ROOT / "Wave11_next/P1_20261215/next/join08/rev02/payload/archive"

FIXTURES_DIR = HERE / "fixtures"
PATCH_BANK_DIR = HERE / "patch_bank"
OUT_PAIRING = HERE / "uss_v2_pairing.json"
OUT_MANIFEST = HERE / "build_v2_manifest.json"
OUT_BANK_MANIFEST = HERE / "patch_bank_manifest.json"

sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/re_archive/scripts"))
sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改/verify"))
import lfmb_tool as lfio
from independent_parsers import LfmbArchive, LoadInf

# ==============================================================================
# Deterministic v3.0.1.0 namespaces & constants (verified collision-free)
# ==============================================================================
GROUP, OWNER, ITEM, AUX, SKILL_ROOT = 0xF174, 16, 0xF177, 0xF17C, 0xF17A
SOURCE_ITEM, SOURCE_AUX, NINJA = 0x432C, 0x093E, 0x17D6
LOT, TREE_ID, FAM_ID, RECIPE_KEY = 0xF17D, 0xF17E, 0xF17F, 0xF1B6
ACT_KEY, TREE_KEY, TMG_KEY, GEAR_KEY = 0x9BA0, 0x4CF4, 0x9BA1, 0x9BA2
BANK_ALIAS = 0x3F434E90  # CP_HUMAN_STAFF_S
FORM_KEY = 0x1EB
COLD_FLAGS, ACTIVE_FLAGS = 0x220, 0x223
ITEM_TEXT_KEY, CLASS_TEXT_KEY = 0x01F9A531, 0x03FC90B1

KATANA_SIDS = (0xF181, 0xF182)
STAFF_GROUND_SIDS = (
    0xF17A, 0xF190, 0xF191, 0xF192, 0xF195, 0xF196, 0xF197, 0xF198,
    0xF199, 0xF19A, 0xF19C, 0xF19B, 0xF19D, 0xF19E, 0xF19F,
)
STAFF_ALL_SIDS = {0xF17A, *range(0xF190, 0xF1A0), *range(0xF1B0, 0xF1B6)}

# Fixed UID allocations in 03[351] (vanilla max uid0=20937, min uid1=20963, max uid1=45587).
# Keeping fixed uid0/uid1 per skill guarantees every Splitstaff row is 100% byte-identical
# between mode 10 (staff_only) and mode 11 (both), while keeping uid0/uid1 strictly sorted,
# unique, and disjoint (20937 < 20938..20962 < 20963 <= vanilla uid1 <= 45587 < 45588..45612).
KATANA_UID0_BASE, KATANA_UID1_BASE = 20938, 45588
STAFF_UID0_BASE, STAFF_UID1_BASE = 20940, 45590

# Exact appended LFMO paths (no leading '/' in archive_08[0]; leading '/' in lfm_order_*.bin)
ACT_PATH = "FF/FF" + hashlib.sha256(b"P1.Samurai.TK.action").hexdigest()[:60].upper()
TREE_PATH = "FF/FF" + hashlib.sha256(b"P1.Samurai.TK.tree").hexdigest()[:60].upper()
TMG_PATH = "FF/FF" + hashlib.sha256(b"P1.Samurai.TK.tmg").hexdigest()[:60].upper()
GEAR_PATH = "FF/FF" + hashlib.sha256(b"P1.Samurai.TK.weapon").hexdigest()[:60].upper()
MOD_08_PATHS = {
    ACT_KEY: ACT_PATH,
    TREE_KEY: TREE_PATH,
    TMG_KEY: TMG_PATH,
    GEAR_KEY: GEAR_PATH,
}

# Verified LFMO resource paths for all 13 modified archive_03 tables (v2.02 -> v3.0.1.0)
LFMO_03_TARGETS = {
    "weapon_family_link": (109, 123, "/15/2C67FFA8BDBFF5645D6BEE938B9E1D7B8799804B36E09F5EA3CE1F0142B87E"),
    "loot_groups":        (182, 211, "/23/5B761F23D263081C964209B5914CC6E3E8421698B18B8D70CE8358DAEECE72"),
    "item_table":         (235, 282, "/2E/D4E1DB3B337317531B772F2D5F1017CA47C8D556D94855532421522EE24A79"),
    "skill_table":        (294, 351, "/3B/9BC04AB226139487A96348E641B4CA15C06F80D9B429D4E8DE92C40E826FFD"),
    "controller_refs":    (469, 559, "/5F/FA7D6BB01549B687317D13237EE5380F8170007F5CE371B9FACD9129EAAA50"),
    "skill_tree_index":   (474, 565, "/60/89605C13F205DD1B7EE772A3E6B495F2F9AD080CED0690E440087C8477A654"),
    "skill_text_links":   (917, 1094, "/BD/055B6636B5A9B1B9DF76E2AE024BE0B0FF0108831B09DB37AC85008CBBB7D3"),
    "chara_param":        (970, 1155, "/C4/E1CBAE0841F7ECE87BD581BA0998F242FE69C4449DB57A473D072E0EB85FAC"),
    "weapon_categories":  (992, 1178, "/C8/5ED4A72503B203AC7DE24D726D035C0B4B10A9F940A81CE43D46D13651C562"),
    "katana_skill_tree":  (1003, 1191, "/CA/430DC870E783D23443B7D24861095EC489D0DE972DC26256A5CAEBEBB00B59"),
    "smithing_recipes":   (1042, 1241, "/D0/D8B53841A1C83C794686717ADD3F10C9A11C390AE7D8CBDF84B71434E54501"),
    "motion_blends":      (1085, 1293, "/DA/E8F354DA048BCD14CABE61E1A3F7357C2C92267AADD6D2BDB3B50C0FD9A934"),
    "loot_entries":       (1130, 1347, "/E5/7C12BAA5BB2C8C276050771B057B72A0D95AC015B728A255304CE999367A07"),
}

# Verified LFMO resource paths for archive_17 edited tables (ZH-CN + EN-US active Steam locales)
LFMO_17_TARGETS = {
    "items_zh":  (25,  "/04/184B92C8C6F56214C918FA8CCF935C0D2F04E33CFF37346E431C843654EE02"),
    "skills_zh": (504, "/86/C47059DA62D54851570B1E35C3370190D7EA82FB41A7DB4D5B6D3B5134951B"),
    "ui_zh":     (866, "/F1/1C68C111997B8FCD03AD092005F92DC28747C18C190E80E28F1A348F196F62"),
    "status_zh": (376, "/67/16E8A9323F67CAE3B12FA2F130BAE16660B4D7C45EAF291974F2D5BA3919CA"),
    "items_en":  (677, "/B7/5498A4F68AC38ECCCBE2569DAD2AD7E0B2F5DF3AC29080E45D4B2F83B38429"),
    "skills_en": (757, "/D1/61A2CBA125D5F444C03215BD1B81ACF0EAB7B58FE914CAAF623EA08BA86760"),
    "ui_en":     (882, "/F5/35248114116399FA7A794097446FF734D0ED92EC78AD255E8F42770F11DFBA"),
}

# Ippon-Datara Summon CharaParam Track 2A parameters (split09 / YokaiV41)
IPPON_CID = 0x000D15AC
IPPON_A01_KEY = 0x702B
IPPON_SCALE = 135
IPPON_RADIUS = 130.0
IPPON_VSCALE = 1.2
IPPON_CSCALE = 1.2
IPPON_SPEED = 1.25

# D12 Katana texts (ZH-CN 17[504] & EN-US 17[757])
D12_SKILL_TEXTS_ZH = {
    0x02F9A540: "斩铁剑",
    0x02F9A541: "持续按住发动时的按键蓄力，松开横斩。蓄力分三档，蓄满后可保持。可闪避或收刀取消。",
    0x02F9A542: "专心",
    0x02F9A543: "松开按键仍维持专心。强攻击依次发动本段的专心一至三式。速攻击可中断连击并重置顺序。移动或闪避退出。",
}
D12_SKILL_TEXTS_EN = {
    0x02F9A540: "Zantetsuken",
    0x02F9A541: (
        "Hold the activation input to charge across three stages, then release to unleash a horizontal slash. "
        "Full charge can be held, and the stance can be canceled by dodging or sheathing."
    ),
    0x02F9A542: "Senshin",
    0x02F9A543: (
        "Remains in the Senshin stance even after releasing the input. Press Strong Attack to cycle through "
        "this stance's Senshin Forms I to III. Quick Attack interrupts and resets the sequence; move or dodge to exit."
    ),
}

# D7 Senshin input hints (ZH-CN 17[866] & EN-US 17[882])
SENSHIN_KEYS = (0x03FA4BD7, 0x03E0C22A, 0x03CDEB16)
SENSHIN_OLD = {
    k: f"^00~LIGHT_ATTACK~^05~CAPTION_PLUS~^02~PLAYER_MOVE_{s}~\0"
    for k, s in zip(SENSHIN_KEYS, ("FORWARD", "BACKWARD", "LEFT_RIGHT_WITH_SLASH"))
}
SENSHIN_NEW_ZH = {k: f"专心{s}式 ^00~HEAVY_ATTACK~\0" for k, s in zip(SENSHIN_KEYS, "一二三")}
SENSHIN_NEW_EN = {k: f"Senshin {s} ^00~HEAVY_ATTACK~\0" for k, s in zip(SENSHIN_KEYS, ("I", "II", "III"))}

# Samurai Splitstaff weapon & category names (ZH-CN & EN-US)
ITEM_NAME_ZH = "见越锡杖（武士）\0"
ITEM_NAME_EN = "Mikoshi's Khakkhara (Samurai)\0"
# Matches 17[882] official ALL-CAPS plural category convention (SWORDS, SPLITSTAVES, NINJA SWORDS, HOKO & SHIELDS)
CLASS_NAME_ZH = "武士机关棍\0"
CLASS_NAME_EN = "SAMURAI SPLITSTAVES\0"


def u16(b: bytes | bytearray, o: int) -> int:
    return struct.unpack_from("<H", b, o)[0]


def u32(b: bytes | bytearray, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def f32(b: bytes | bytearray, o: int) -> float:
    return struct.unpack_from("<f", b, o)[0]


def put(buf: bytearray, o: int, val: int | float, fmt: str = "<I") -> None:
    struct.pack_into(fmt, buf, o, val)


def sha_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha_file(p: Path) -> str:
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def parse_fixed_rows(raw: bytes, stride: int) -> list[bytes]:
    assert raw[:4] == b"\x00\x22\x04\x20", f"bad magic {raw[:4]!r}"
    cnt = u32(raw, 4)
    assert len(raw) == 8 + cnt * stride, f"len {len(raw)} != 8 + {cnt} * {stride}"
    return [raw[8 + i * stride : 8 + (i + 1) * stride] for i in range(cnt)]


def pack_fixed_rows(rows: list[bytes] | list[bytearray], stride: int) -> bytes:
    assert all(len(r) == stride for r in rows)
    return b"\x00\x22\x04\x20" + struct.pack("<I", len(rows)) + b"".join(rows)


def parse_phrases17(raw: bytes) -> dict[int, str]:
    pos = 0
    out: dict[int, str] = {}
    n = len(raw)
    while pos < n:
        key, count = struct.unpack_from("<II", raw, pos)
        pos += 8
        end = pos + count * 2
        assert end <= n and count >= 1
        text = raw[pos:end].decode("utf-16le")
        assert text.endswith("\0")
        assert key not in out, f"duplicate key 0x{key:08X}"
        out[key] = text
        pos = end
    assert pos == n
    return out


def encode_phrase17(key: int, text: str) -> bytes:
    assert text.endswith("\0")
    enc = text.encode("utf-16le")
    return struct.pack("<II", key, len(enc) // 2) + enc


def parse_names8(raw: bytes) -> dict[int, str]:
    cnt = u32(raw, 4)
    out: dict[int, str] = {}
    for i in range(8, 8 + cnt * 8, 8):
        key, rel = struct.unpack_from("<Ii", raw, i)
        assert key not in out and 0 <= i + rel < len(raw)
        out[key] = raw[i + rel : raw.index(b"\0", i + rel)].decode("ascii")
    return out


def append_names8(raw: bytes, additions: dict[int, str]) -> bytes:
    before = parse_names8(raw)
    assert not (additions.keys() & before.keys()), "archive_08 key collision"
    assert set(additions.values()).isdisjoint(before.values()), "archive_08 path collision"
    start = 8 + 8 * len(before)
    assert raw[:4] == bytes(4) and u32(raw, 12) + 8 == start
    rows = bytearray(raw[:start])
    struct.pack_into("<I", rows, 4, len(before) + len(additions))
    for p in range(12, start, 8):
        struct.pack_into("<I", rows, p, u32(raw, p) + 8 * len(additions))
    pool = bytearray(raw[start:])
    for key, name in additions.items():
        assert not name.startswith("/")
        rows.extend(struct.pack("<Ii", key, start + 8 * len(additions) + len(pool) - len(rows)))
        pool.extend(name.encode("ascii") + b"\0")
    out = bytes(rows + pool)
    assert parse_names8(out) == (before | additions)
    return out


def append_lfmo_entry(src_lfmo: Path, rel_name: str, dst_lfmo: Path) -> None:
    rel_no_slash = rel_name.lstrip("/")
    before = lfio.parse_lfmo(src_lfmo)
    d = bytearray(src_lfmo.read_bytes())
    count = len(before)
    table_end = 40 + 12 * count
    assert struct.unpack_from("<4s9I", d) == (
        b"LFMO", 1, count, 32, 40, table_end, table_end + 8, 0, 0, table_end
    ), "unexpected LFMO header layout"
    assert sorted(before.values()) == list(before.values())
    full_path = "/" + rel_no_slash
    assert max(before.values()) < full_path, f"appended path {full_path} does not sort after max"
    for p in (20, 24, 36, *range(48, table_end, 12)):
        struct.pack_into("<I", d, p, u32(d, p) + 12)
    struct.pack_into("<I", d, 8, count + 1)
    d[table_end:table_end] = struct.pack("<III", 0, count, len(d) + 12)
    d += full_path.encode("ascii") + b"\0"
    dst_lfmo.write_bytes(bytes(d))
    assert lfio.parse_lfmo(dst_lfmo) == (before | {count: full_path})


def rebuild_archive_preserve_untouched(
    src_arc_path: Path,
    src_inf_path: Path,
    changes: dict[int, bytes],
    dst_arc_path: Path,
    dst_inf_path: Path,
    append_entry: tuple[str, bytes, int, Path, Path] | None = None,
) -> dict:
    """Rebuild LFMB preserving untouched packed blocks bit-for-bit."""
    old = LfmbArchive(src_arc_path)
    assert not old.errors, f"source archive errors: {old.errors}"
    dst_arc_path.parent.mkdir(parents=True, exist_ok=True)
    if changes:
        assert all(0 <= idx < old.entry_count and data != old.decompress_entry(idx) for idx, data in changes.items())
        lfio.patch_archive_entries(src_arc_path, changes, dst_arc_path, dst_inf_path, zlib_level=9)
    else:
        dst_arc_path.write_bytes(src_arc_path.read_bytes())
        dst_inf_path.write_bytes(src_inf_path.read_bytes())

    final_changes = dict(changes)
    if append_entry is not None:
        rel_name, raw, template_idx, src_lfmo_path, dst_lfmo_path = append_entry
        count, align = old.entry_count, old.alignment
        flag = old.entries[template_idx].is_compressed
        toc_slot = 32 + 32 * count
        assert toc_slot + 32 <= old.entries[0].offset, (
            f"TOC overflow: need {toc_slot + 32}, entries[0].offset={old.entries[0].offset}"
        )
        packed = lfio.compress_lfmb_payload(raw, level=9) if flag else raw
        offset = dst_arc_path.stat().st_size
        assert offset % align == 0
        total_size = lfio.align_up(offset + len(packed), align)
        with dst_arc_path.open("r+b") as f:
            f.seek(toc_slot)
            assert f.read(32) == bytes(32), "TOC append slot not zeroed"
            f.seek(toc_slot)
            f.write(struct.pack("<4Q", offset, len(raw), len(packed), flag))
            f.seek(8)
            f.write(struct.pack("<QQ", count + 1, total_size))
            f.seek(offset)
            f.write(packed)
            f.truncate(total_size)
        li_recs = lfio.parse_load_inf(dst_inf_path) + [(count, len(raw), flag)]
        dst_inf_path.write_bytes(lfio.build_load_inf(li_recs))
        append_lfmo_entry(src_lfmo_path, rel_name, dst_lfmo_path)
        final_changes[count] = raw

    new = LfmbArchive(dst_arc_path)
    new_inf = LoadInf(dst_inf_path)
    assert not (new.errors or new_inf.errors or new_inf.verify_against_archive(new))
    assert new.entry_count == old.entry_count + (1 if append_entry else 0)
    for i in range(old.entry_count):
        if i in final_changes:
            assert new.decompress_entry(i) == final_changes[i], f"entry {i} mismatch"
        else:
            eo, en = old.entries[i], new.entries[i]
            assert (eo.uncomp_size, eo.comp_size, eo.is_compressed) == (en.uncomp_size, en.comp_size, en.is_compressed)
            assert old.data[eo.offset : eo.offset + eo.comp_size] == new.data[en.offset : en.offset + en.comp_size]
    if append_entry is not None:
        assert new.decompress_entry(old.entry_count) == append_entry[1]
    return {
        "old_entry_count": old.entry_count,
        "new_entry_count": new.entry_count,
        "changed_indices": sorted(final_changes.keys()),
        "archive_size": dst_arc_path.stat().st_size,
        "archive_sha256": sha_file(dst_arc_path),
        "load_inf_size": dst_inf_path.stat().st_size,
        "load_inf_sha256": sha_file(dst_inf_path),
    }


def verify_v301_baseline_pins() -> None:
    manifest = json.loads(V301_MANIFEST_PATH.read_bytes())
    by_rel = {f["rel_path"]: f["sha256"].lower() for f in manifest["files"]}
    for name in (
        "archive/archive_03.bin", "archive/load_inf_03.bin", "archive/lfm_order_03.bin",
        "archive/archive_08.bin", "archive/load_inf_08.bin", "archive/lfm_order_08.bin",
        "archive/archive_17.bin", "archive/load_inf_17.bin", "archive/lfm_order_17.bin",
    ):
        p = V301_BASELINE_DIR.parent / name
        assert sha_file(p) == by_rel[name], f"baseline pin mismatch on {name}"


def build_modular_components(
    v301_03: LfmbArchive,
    idx03_by_name: dict[str, int],
    v301_08: LfmbArchive,
    v301_17: LfmbArchive,
    idx17_by_name: dict[str, int],
    van202_03: LfmbArchive,
    s09_03: LfmbArchive,
) -> dict:
    """Build every orthogonal modular entry payload across 03, 08, and 17 (ZH-CN + EN-US)."""
    r03: dict[str, int] = {}
    for key, (_old_i, exp_new_i, lfmo_path) in LFMO_03_TARGETS.items():
        actual = idx03_by_name[lfmo_path]
        assert actual == exp_new_i, f"03 {key}: LFMO resolved {actual} != {exp_new_i}"
        r03[key] = actual

    r17: dict[str, int] = {}
    for key, (exp_i, lfmo_path) in LFMO_17_TARGETS.items():
        actual = idx17_by_name[lfmo_path]
        assert actual == exp_i, f"17 {key}: LFMO resolved {actual} != {exp_i}"
        r17[key] = actual

    # ==========================================================================
    # A. archive_03 — Yokai Suite (ONLY 03[1155] CharaParam Ippon row 923)
    # ==========================================================================
    raw1155 = v301_03.decompress_entry(r03["chara_param"])
    assert raw1155[:4] == b"\x00\x22\x04\x20"
    cnt1155 = u32(raw1155, 4)
    stride1155 = 924
    assert cnt1155 == 1163 and len(raw1155) == 8 + cnt1155 * stride1155 + 3 * cnt1155
    assert raw1155[8 + cnt1155 * stride1155 :] == b"\x1bZ\x00" * cnt1155
    ippon_matches = [i for i in range(cnt1155) if u32(raw1155, 8 + i * stride1155 + 0x64) == IPPON_CID]
    assert ippon_matches == [923]
    base = 8 + 923 * stride1155
    buf1155 = bytearray(raw1155)
    assert u32(buf1155, base + 0x080) == 6 and u32(buf1155, base + 0x120) == 100 and u32(buf1155, base + 0x21C) == IPPON_A01_KEY
    put(buf1155, base + 0x120, IPPON_SCALE, "<I")
    put(buf1155, base + 0x268, IPPON_RADIUS, "<f")
    put(buf1155, base + 0x2D8, IPPON_VSCALE, "<f")
    put(buf1155, base + 0x2DC, IPPON_CSCALE, "<f")
    put(buf1155, base + 0x2E0, IPPON_SPEED, "<f")
    entry_03_1155_yokai = bytes(buf1155)

    # ==========================================================================
    # B. archive_03 — Katana D12 Tree (ONLY 03[1191], x100 node IDs)
    # ==========================================================================
    raw1191 = v301_03.decompress_entry(r03["katana_skill_tree"])
    assert raw1191[:4] == b"\x00\x22\x04\x20"
    cnt1191 = u32(raw1191, 4)
    assert cnt1191 == 47
    split1191 = 8 + 24 * cnt1191
    rows1191 = [raw1191[8 + i * 24 : 8 + (i + 1) * 24] for i in range(cnt1191)]
    pool1191 = bytearray(raw1191[split1191:])
    assert not (set(KATANA_SIDS) & {u32(r, 4) for r in rows1191})
    existing_nids = {u32(r, 12) for r in rows1191}
    assert 100 in existing_nids and 1600 in existing_nids and 4300 not in existing_nids and 4400 not in existing_nids
    for sid, nid, x, y, parent_str in [
        (0xF181, 4300, 295.0, 260.0, b"100\0"),
        (0xF182, 4400, -295.0, 260.0, b"1600\0"),
    ]:
        soff = len(pool1191)
        pool1191.extend(parent_str)
        rows1191.append(struct.pack("<4Iff", soff, sid, 1, nid, x, y))
    entry_03_1191_katana = raw1191[:4] + struct.pack("<I", len(rows1191)) + b"".join(rows1191) + bytes(pool1191)

    # ==========================================================================
    # C. archive_03 — Samurai Splitstaff Orthogonal Entries (9 modified + 1 appended [1534])
    # ==========================================================================
    staff_03_entries: dict[int, bytes] = {}

    # C1. 03[123] WeaponFamilyLink
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["weapon_family_link"]), 36)
    donor = [r for r in rows if u32(r, 16) == NINJA][0]
    nr = bytearray(donor)
    put(nr, 0, max(u32(r, 0) for r in rows) + 1)
    put(nr, 4, max(u32(r, 4) for r in rows) + 1)
    put(nr, 8, FAM_ID)
    put(nr, 16, GROUP)
    rows.append(bytes(nr))
    staff_03_entries[r03["weapon_family_link"]] = pack_fixed_rows(rows, 36)

    # C2. 03[211] LootGroups
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["loot_groups"]), 432)
    for uid in (0x5A236, 0x81230, 0x6174):
        matches = [i for i, r in enumerate(rows) if u32(r, 0) == uid]
        assert len(matches) == 1
        ri = matches[0]
        row = bytearray(rows[ri])
        assert struct.unpack_from("<4I", row, 208) == (1000, 0, 0, 0x7D17) and row[224:240] == bytes(16)
        row[224:240] = row[208:224]
        put(row, 236, LOT)
        rows[ri] = bytes(row)
    staff_03_entries[r03["loot_groups"]] = pack_fixed_rows(rows, 432)

    # C3. 03[1178] WeaponCategories
    raw992 = v301_03.decompress_entry(r03["weapon_categories"])
    n992 = u32(raw992, 4)
    assert n992 == 23
    prefix992 = 8 + 128 * n992
    parts992 = [raw992[i : i + 128] for i in range(8, prefix992, 128)]
    tk = bytearray([r for r in parts992 if u32(r, 24) == NINJA][0])
    assert raw992[prefix992 + u32(tk, 0) :].startswith(b"CTG_TK\0")
    put(tk, 0, len(raw992) - prefix992)
    put(tk, 4, max(u32(r, 4) for r in parts992) + 1)
    put(tk, 20, OWNER)
    put(tk, 24, GROUP)
    put(tk, 28, CLASS_TEXT_KEY)
    put(tk, 32, COLD_FLAGS)
    cold_row_128 = bytes(tk)
    active_row_128 = bytearray(cold_row_128)
    put(active_row_128, 32, ACTIVE_FLAGS)
    staff_03_entries[r03["weapon_categories"]] = (
        raw992[:4] + struct.pack("<I", n992 + 1) + raw992[8:prefix992] + cold_row_128 + raw992[prefix992:] + b"CTG_TK_SAMURAI\0"
    )
    staff_cat_meta = {
        "entry_index": r03["weapon_categories"],
        "form_key": FORM_KEY,
        "disk_string_offset": len(raw992) - prefix992,
        "loaded_string_offset": len(raw992) - prefix992 + 128,
        "cold_bytes": list(cold_row_128),
        "active_bytes": list(active_row_128),
        "token": "CTG_TK_SAMURAI",
    }

    # C4. 03[282] ItemTable
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["item_table"]), 416)
    sort_code = 100000100 + 100 * n992
    donor_main = [r for r in rows if u16(r, 0x152) == SOURCE_ITEM][0]
    donor_sub = [r for r in rows if u16(r, 0x152) == SOURCE_AUX][0]
    for donor_row, key, aux_id in [(donor_sub, AUX, 0), (donor_main, ITEM, AUX)]:
        row = bytearray(donor_row)
        put(row, 0, max(u32(r, 0) for r in rows) + 1)
        put(row, 4, max(u32(r, 4) for r in rows) + 1)
        put(row, 0x58, GROUP)
        put(row, 0x64, sort_code)
        row[0xB1] = (row[0xB1] & ~0x18) | 8
        put(row, 0x152, key, "<H")
        put(row, 0x160, aux_id, "<H")
        if key == ITEM:
            assert u32(row, 0x68) == 0x014A1660
            put(row, 0x68, ITEM_TEXT_KEY)
        rows.append(bytes(row))
    staff_03_entries[r03["item_table"]] = pack_fixed_rows(rows, 416)

    # C5. 03[559] WeaponControllerRefs
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["controller_refs"]), 28)
    donor = [r for r in rows if u32(r, 0) == NINJA][0]
    nc = bytearray(donor)
    struct.pack_into("<3I", nc, 0, GROUP, TMG_KEY, ACT_KEY)
    put(nc, 16, GEAR_KEY)
    put(nc, 20, BANK_ALIAS)
    put(nc, 24, 0x80000000 | FORM_KEY)
    rows.append(bytes(nc))
    staff_03_entries[r03["controller_refs"]] = pack_fixed_rows(rows, 28)

    # C6. 03[565] SkillTreeIndex
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["skill_tree_index"]), 36)
    donor = [r for r in rows if u32(r, 32) == 14][0]
    link = bytearray(donor)
    put(link, 0, max(u32(r, 0) for r in rows) + 1)
    put(link, 4, max(u32(r, 4) for r in rows) + 1)
    put(link, 8, TREE_ID)
    struct.pack_into("<5I", link, 12, *([TREE_KEY] * 5))
    put(link, 32, OWNER)
    rows.append(bytes(link))
    staff_03_entries[r03["skill_tree_index"]] = pack_fixed_rows(rows, 36)

    # C7. 03[1241] SmithingRecipes (direct unlock recipe08b)
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["smithing_recipes"]), 96)
    donor = [r for r in rows if u32(r, 8) == 0x40B5][0]
    recipe_row = (
        struct.pack("<4I", max(u32(r, 0) for r in rows) + 1, max(u32(r, 4) for r in rows) + 1, RECIPE_KEY, ITEM)
        + donor[16:88]
        + bytes(8)
    )
    rows.append(recipe_row)
    staff_03_entries[r03["smithing_recipes"]] = pack_fixed_rows(rows, 96)

    # C8. 03[1293] MotionBlendTable
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["motion_blends"]), 20)
    s09_1085 = parse_fixed_rows(s09_03.decompress_entry(1085), 20)
    rows.extend(s09_1085[52:])
    staff_03_entries[r03["motion_blends"]] = pack_fixed_rows(rows, 20)

    # C9. 03[1347] LootTableEntries
    rows = parse_fixed_rows(v301_03.decompress_entry(r03["loot_entries"]), 108)
    donor = [r for r in rows if u32(r, 0) == 0x7D17][0]
    choice = bytearray(donor)
    put(choice, 0, LOT)
    put(choice, 40, ITEM)
    rows.append(bytes(choice))
    staff_03_entries[r03["loot_entries"]] = pack_fixed_rows(rows, 108)

    # C10. Appended 03[1534] Samurai Splitstaff Skill Tree (23 nodes, x100 scaled)
    raw1295 = s09_03.decompress_entry(1295)
    cnt1295 = u32(raw1295, 4)
    assert cnt1295 == 23
    sp1295 = 8 + 24 * cnt1295
    scaled_rows: list[bytes] = []
    scaled_pool = bytearray()
    for i in range(cnt1295):
        r = raw1295[8 + i * 24 : 8 + (i + 1) * 24]
        soff, sid, f8, nid = struct.unpack_from("<4I", r, 0)
        x, y = struct.unpack_from("<ff", r, 16)
        tok = raw1295[sp1295 + soff : raw1295.index(b"\0", sp1295 + soff)]
        new_tok = b"\x1bZ\0" if tok == b"\x1bZ" else f"{int(tok.decode('ascii')) * 100}\0".encode("ascii")
        new_soff = len(scaled_pool)
        scaled_pool.extend(new_tok)
        scaled_rows.append(struct.pack("<4Iff", new_soff, sid, f8, nid * 100, x, y))
    appended_03_1534 = b"\x00\x22\x04\x20" + struct.pack("<I", cnt1295) + b"".join(scaled_rows) + bytes(scaled_pool)

    # ==========================================================================
    # D. archive_03[351] SkillTable (196B) & archive_03[1094] SkillTextLinks (148B)
    # ==========================================================================
    van351_rows = parse_fixed_rows(v301_03.decompress_entry(r03["skill_table"]), 196)
    assert len(van351_rows) == 1191
    van294 = parse_fixed_rows(van202_03.decompress_entry(294), 192)
    s09_294 = parse_fixed_rows(s09_03.decompress_entry(294), 192)
    assert len(van294) == 1101 and len(s09_294) == 1126

    stance_edits_by_sid: dict[int, tuple[bytes, bytes]] = {}
    for a, b in zip(van294, s09_294[:1101], strict=True):
        if a != b:
            assert set(j for j in range(192) if a[j] != b[j]) <= {0xBA, 0xBB, 0xBC}
            stance_edits_by_sid[u32(a, 24)] = (a[0xBA:0xBD], b[0xBA:0xBD])
    assert len(stance_edits_by_sid) == 112

    active351_base_rows: list[bytes] = []
    vanilla_112_records: list[dict] = []
    for idx_r, r in enumerate(van351_rows):
        sid = u32(r, 24)
        if sid in stance_edits_by_sid:
            exp_old, new_st = stance_edits_by_sid[sid]
            assert r[0xBA:0xBD] == exp_old
            rb = bytearray(r)
            rb[0xBA:0xBD] = new_st
            act_r = bytes(rb)
            active351_base_rows.append(act_r)
            vh = hashlib.sha256(r).digest()
            ah = hashlib.sha256(act_r).digest()
            vanilla_112_records.append({
                "row_idx": idx_r,
                "sid": f"0x{sid:04X}",
                "vanilla_sha256": vh.hex(),
                "vanilla_bytes": list(vh),
                "active_sha256": ah.hex(),
                "active_bytes": list(ah),
            })
        else:
            active351_base_rows.append(r)
    assert len(vanilla_112_records) == 112

    # Build the 2 Katana D12 rows and 23 Splitstaff rows with FIXED uid0/uid1!
    katana_rows_196: list[bytes] = []
    for k, src_192 in enumerate(s09_294[1101:1103]):
        rb = bytearray(src_192) + struct.pack("<I", 1)
        put(rb, 0, KATANA_UID0_BASE + k)
        put(rb, 4, KATANA_UID1_BASE + k)
        assert u32(rb, 24) == KATANA_SIDS[k]
        katana_rows_196.append(bytes(rb))

    staff_rows_196: list[bytes] = []
    for k, src_192 in enumerate(s09_294[1103:1126]):
        rb = bytearray(src_192) + struct.pack("<I", 1)
        put(rb, 0, STAFF_UID0_BASE + k)
        put(rb, 4, STAFF_UID1_BASE + k)
        assert u32(rb, 24) in STAFF_ALL_SIDS
        staff_rows_196.append(bytes(rb))
    assert len(katana_rows_196) == 2 and len(staff_rows_196) == 23

    # Build 03[351] for all 4 active_slots=True modes (00, 01, 10, 11) + active_slots=False combos if ever needed
    skill_table_rows_by_mode: dict[str, list[bytes]] = {}
    skill_table_raw_by_mode: dict[str, bytes] = {}
    for active_on in (True, False):
        base_rows = active351_base_rows if active_on else van351_rows
        prefix = "act1" if active_on else "act0"
        for k_on in (False, True):
            for s_on in (False, True):
                if not active_on and not k_on and not s_on:
                    continue  # pure vanilla
                rows_m = list(base_rows)
                if k_on:
                    rows_m.extend(katana_rows_196)
                if s_on:
                    rows_m.extend(staff_rows_196)
                key_name = f"{prefix}_k{int(k_on)}_s{int(s_on)}"
                skill_table_rows_by_mode[key_name] = rows_m
                skill_table_raw_by_mode[key_name] = pack_fixed_rows(rows_m, 196)

    # Build 03[1094] SkillTextLinks for 3 non-vanilla (katana, staff) combos: 01, 10, 11
    van1094 = parse_fixed_rows(v301_03.decompress_entry(r03["skill_text_links"]), 148)
    s09_917 = parse_fixed_rows(s09_03.decompress_entry(917), 148)
    assert len(van1094) == 1191 and len(s09_917) == 1126
    katana_1094 = s09_917[1101:1103]
    staff_1094 = s09_917[1103:1126]
    text_links_raw_by_ks = {
        "k1_s0": pack_fixed_rows(van1094 + katana_1094, 148),
        "k0_s1": pack_fixed_rows(van1094 + staff_1094, 148),
        "k1_s1": pack_fixed_rows(van1094 + katana_1094 + staff_1094, 148),
    }

    # ==========================================================================
    # E. archive_08[0] — Samurai Splitstaff (+4 keys)
    # ==========================================================================
    entry_08_0_staff = append_names8(v301_08.decompress_entry(0), MOD_08_PATHS)

    # ==========================================================================
    # F. archive_17 — BOTH ZH-CN (25, 504, 866) AND EN-US (677, 757, 882)
    # ==========================================================================
    # F1. Items (samurai_splitstaff only): 17[25] ZH + 17[677] EN
    raw17_25 = v301_17.decompress_entry(r17["items_zh"])
    p25 = parse_phrases17(raw17_25)
    assert 0x014A1660 in p25 and ITEM_TEXT_KEY not in p25
    entry_17_25_staff = raw17_25 + encode_phrase17(ITEM_TEXT_KEY, ITEM_NAME_ZH)
    assert parse_phrases17(entry_17_25_staff) == (p25 | {ITEM_TEXT_KEY: ITEM_NAME_ZH})

    raw17_677 = v301_17.decompress_entry(r17["items_en"])
    p677 = parse_phrases17(raw17_677)
    assert p677[0x014A1660] == "Mikoshi's Khakkhara\0" and ITEM_TEXT_KEY not in p677
    assert 0x01663193 in p677 and len(p677[0x01663193]) > 20  # vanilla EN lore description intact
    entry_17_677_staff = raw17_677 + encode_phrase17(ITEM_TEXT_KEY, ITEM_NAME_EN)
    assert parse_phrases17(entry_17_677_staff) == (p677 | {ITEM_TEXT_KEY: ITEM_NAME_EN})

    # F2. Skills (katana_d12 only): 17[504] ZH + 17[757] EN
    raw17_504 = v301_17.decompress_entry(r17["skills_zh"])
    p504 = parse_phrases17(raw17_504)
    assert not (set(D12_SKILL_TEXTS_ZH) & set(p504))
    entry_17_504_katana = raw17_504 + b"".join(encode_phrase17(k, v + "\0") for k, v in D12_SKILL_TEXTS_ZH.items())
    assert parse_phrases17(entry_17_504_katana) == (p504 | {k: v + "\0" for k, v in D12_SKILL_TEXTS_ZH.items()})

    raw17_757 = v301_17.decompress_entry(r17["skills_en"])
    p757 = parse_phrases17(raw17_757)
    assert not (set(D12_SKILL_TEXTS_EN) & set(p757))
    # Verify all 23 Splitstaff skills already have non-empty vanilla EN names & descriptions in 17[757]
    for r in staff_1094:
        nk, dk = u32(r, 0x0C), u32(r, 0x18)
        assert nk in p757 and len(p757[nk].rstrip("\0")) > 0
        assert dk in p757 and len(p757[dk].rstrip("\0")) > 0
    entry_17_757_katana = raw17_757 + b"".join(encode_phrase17(k, v + "\0") for k, v in D12_SKILL_TEXTS_EN.items())
    assert parse_phrases17(entry_17_757_katana) == (p757 | {k: v + "\0" for k, v in D12_SKILL_TEXTS_EN.items()})

    # F3. UI Labels & Senshin Hints (katana_d12 x samurai_splitstaff): 17[866] ZH + 17[882] EN
    def build_ui_entry(raw_ui: bytes, senshin_new: dict[int, str], class_name: str, k_on: bool, s_on: bool) -> bytes:
        parsed_base = parse_phrases17(raw_ui)
        assert all(parsed_base[k] == SENSHIN_OLD[k] for k in SENSHIN_KEYS)
        assert CLASS_TEXT_KEY not in parsed_base
        out = raw_ui
        expected = dict(parsed_base)
        if k_on:
            for k in SENSHIN_KEYS:
                old_rec = encode_phrase17(k, SENSHIN_OLD[k])
                new_rec = encode_phrase17(k, senshin_new[k])
                assert out.count(old_rec) == 1
                out = out.replace(old_rec, new_rec, 1)
                expected[k] = senshin_new[k]
        if s_on:
            out += encode_phrase17(CLASS_TEXT_KEY, class_name)
            expected[CLASS_TEXT_KEY] = class_name
        assert parse_phrases17(out) == expected
        return out

    raw17_866 = v301_17.decompress_entry(r17["ui_zh"])
    raw17_882 = v301_17.decompress_entry(r17["ui_en"])
    assert parse_phrases17(raw17_866)[0x03D3EB91] == "长按^00~HEAVY_ATTACK~\0"
    assert parse_phrases17(raw17_882)[0x03D3EB91] == "Hold ^00~HEAVY_ATTACK~\0"
    assert parse_phrases17(raw17_882)[0x03CB27DF] == "SPLITSTAVES\0"

    ui_17_by_ks: dict[str, dict[int, bytes]] = {}
    for k_on, s_on, label in [(True, False, "k1_s0"), (False, True, "k0_s1"), (True, True, "k1_s1")]:
        ui_17_by_ks[label] = {
            r17["ui_zh"]: build_ui_entry(raw17_866, SENSHIN_NEW_ZH, CLASS_NAME_ZH, k_on, s_on),
            r17["ui_en"]: build_ui_entry(raw17_882, SENSHIN_NEW_EN, CLASS_NAME_EN, k_on, s_on),
        }

    # Read-only status_zh check
    p376 = parse_phrases17(v301_17.decompress_entry(r17["status_zh"]))
    assert any(v == "造成伤害增加\0" for v in p376.values())

    return {
        "r03": r03,
        "r17": r17,
        "entry_03_1155_yokai": entry_03_1155_yokai,
        "entry_03_1191_katana": entry_03_1191_katana,
        "staff_03_entries": staff_03_entries,
        "appended_03_1534": appended_03_1534,
        "van351_rows": van351_rows,
        "active351_base_rows": active351_base_rows,
        "vanilla_112_records": vanilla_112_records,
        "katana_rows_196": katana_rows_196,
        "staff_rows_196": staff_rows_196,
        "skill_table_rows_by_mode": skill_table_rows_by_mode,
        "skill_table_raw_by_mode": skill_table_raw_by_mode,
        "text_links_raw_by_ks": text_links_raw_by_ks,
        "entry_08_0_staff": entry_08_0_staff,
        "entry_17_25_staff": entry_17_25_staff,
        "entry_17_677_staff": entry_17_677_staff,
        "entry_17_504_katana": entry_17_504_katana,
        "entry_17_757_katana": entry_17_757_katana,
        "ui_17_by_ks": ui_17_by_ks,
        "staff_cat_meta": staff_cat_meta,
    }


def assemble_mode_changes(comp: dict, active_slots: bool, yokai_suite: bool, katana_d12: bool, samurai_splitstaff: bool) -> tuple[dict[int, bytes], tuple[str, bytes, Path, Path] | None, dict[int, bytes], dict[int, bytes]]:
    r03 = comp["r03"]
    r17 = comp["r17"]
    c03: dict[int, bytes] = {}
    c08: dict[int, bytes] = {}
    c17: dict[int, bytes] = {}
    append03 = None

    if yokai_suite:
        c03[r03["chara_param"]] = comp["entry_03_1155_yokai"]
    if katana_d12:
        c03[r03["katana_skill_tree"]] = comp["entry_03_1191_katana"]
        c17[r17["skills_zh"]] = comp["entry_17_504_katana"]
        c17[r17["skills_en"]] = comp["entry_17_757_katana"]
    if samurai_splitstaff:
        c03.update(comp["staff_03_entries"])
        append03 = ("/" + TREE_PATH, comp["appended_03_1534"])
        c08[0] = comp["entry_08_0_staff"]
        c17[r17["items_zh"]] = comp["entry_17_25_staff"]
        c17[r17["items_en"]] = comp["entry_17_677_staff"]

    if active_slots or katana_d12 or samurai_splitstaff:
        st_key = f"act{int(active_slots)}_k{int(katana_d12)}_s{int(samurai_splitstaff)}"
        c03[r03["skill_table"]] = comp["skill_table_raw_by_mode"][st_key]

    if katana_d12 or samurai_splitstaff:
        ks_key = f"k{int(katana_d12)}_s{int(samurai_splitstaff)}"
        c03[r03["skill_text_links"]] = comp["text_links_raw_by_ks"][ks_key]
        c17.update(comp["ui_17_by_ks"][ks_key])

    return c03, append03, c08, c17


def build_four_fixtures_and_pairing(comp: dict) -> tuple[dict, dict]:
    modes = [
        ("00_vanilla_active", True, True, False, False),
        ("01_katana_only",    True, True, True,  False),
        ("10_staff_only",     True, True, False, True),
        ("11_both",           True, True, True,  True),
    ]
    fixtures_meta: dict[str, dict] = {}
    for name, act_on, yok_on, k_on, s_on in modes:
        mdir = FIXTURES_DIR / name / "archive"
        mdir.mkdir(parents=True, exist_ok=True)
        c03, append_spec, c08, c17 = assemble_mode_changes(comp, act_on, yok_on, k_on, s_on)

        append_arg = None
        if append_spec is not None:
            append_arg = (
                append_spec[0],
                append_spec[1],
                comp["r03"]["katana_skill_tree"],
                V301_BASELINE_DIR / "lfm_order_03.bin",
                mdir / "lfm_order_03.bin",
            )
        else:
            # Copy unchanged vanilla lfm_order_03.bin into fixture dir for completeness
            (mdir / "lfm_order_03.bin").write_bytes((V301_BASELINE_DIR / "lfm_order_03.bin").read_bytes())

        res03 = rebuild_archive_preserve_untouched(
            V301_BASELINE_DIR / "archive_03.bin",
            V301_BASELINE_DIR / "load_inf_03.bin",
            c03,
            mdir / "archive_03.bin",
            mdir / "load_inf_03.bin",
            append_entry=append_arg,
        )
        res08 = rebuild_archive_preserve_untouched(
            V301_BASELINE_DIR / "archive_08.bin",
            V301_BASELINE_DIR / "load_inf_08.bin",
            c08,
            mdir / "archive_08.bin",
            mdir / "load_inf_08.bin",
        )
        res17 = rebuild_archive_preserve_untouched(
            V301_BASELINE_DIR / "archive_17.bin",
            V301_BASELINE_DIR / "load_inf_17.bin",
            c17,
            mdir / "archive_17.bin",
            mdir / "load_inf_17.bin",
        )

        st_key = f"act1_k{int(k_on)}_s{int(s_on)}"
        rows351 = comp["skill_table_rows_by_mode"][st_key]
        fixtures_meta[name] = {
            "mode_bits": {"active_slots": act_on, "yokai_suite": yok_on, "katana_d12": k_on, "samurai_splitstaff": s_on},
            "skill_rows": len(rows351),
            "skill_table_sha256": sha_bytes(comp["skill_table_raw_by_mode"][st_key]),
            "archive_03_rel": f"DLC2_v301/build/arch_03_08_17_v2/fixtures/{name}/archive/archive_03.bin",
            "load_inf_03_rel": f"DLC2_v301/build/arch_03_08_17_v2/fixtures/{name}/archive/load_inf_03.bin",
            "lfm_order_03_rel": f"DLC2_v301/build/arch_03_08_17_v2/fixtures/{name}/archive/lfm_order_03.bin",
            "archive_08_rel": f"DLC2_v301/build/arch_03_08_17_v2/fixtures/{name}/archive/archive_08.bin",
            "archive_17_rel": f"DLC2_v301/build/arch_03_08_17_v2/fixtures/{name}/archive/archive_17.bin",
            "archive_03_entry_count": res03["new_entry_count"],
            "archive_03_size": res03["archive_size"],
            "archive_03_sha256": res03["archive_sha256"],
            "archive_03_sha256_bytes": list(bytes.fromhex(res03["archive_sha256"])),
            "load_inf_03_size": res03["load_inf_size"],
            "load_inf_03_sha256": res03["load_inf_sha256"],
            "load_inf_03_sha256_bytes": list(bytes.fromhex(res03["load_inf_sha256"])),
            "lfm_order_03_size": (mdir / "lfm_order_03.bin").stat().st_size,
            "lfm_order_03_sha256": sha_file(mdir / "lfm_order_03.bin"),
            "archive_08_sha256": res08["archive_sha256"],
            "archive_17_sha256": res17["archive_sha256"],
            "archive_17_changed_indices": res17["changed_indices"],
        }

    # Build uss_v2_pairing.json with ALL fields requested by @uss_port (#66)
    def digest_obj(b: bytes) -> dict:
        h = hashlib.sha256(b).digest()
        return {"sha256": h.hex(), "bytes": list(h)}

    def build_staff_ground(rows351: list[bytes], start_idx: int) -> tuple[list[dict], list[dict]]:
        by_sid = {u32(r, 24): (i, r) for i, r in enumerate(rows351) if i >= start_idx}
        ground = []
        for slot_i, sid in enumerate(STAFF_GROUND_SIDS):
            ridx, raw = by_sid[sid]
            ground.append({"slot_idx": slot_i, "row_idx": ridx, "sid": f"0x{sid:04X}", **digest_obj(raw)})
        g_idxs = {x["row_idx"] for x in ground}
        other = [
            {"row_idx": i, "sid": f"0x{u32(rows351[i], 24):04X}", "cmd_slot": u16(rows351[i], 0x2C), **digest_obj(rows351[i])}
            for i in range(start_idx, len(rows351))
            if i not in g_idxs
        ]
        assert len(ground) == 15 and len(other) == 8
        return ground, other

    rows_10 = comp["skill_table_rows_by_mode"]["act1_k0_s1"]
    rows_11 = comp["skill_table_rows_by_mode"]["act1_k1_s1"]
    staff_ground_10, staff_other_10 = build_staff_ground(rows_10, 1191)
    staff_ground_11, staff_other_11 = build_staff_ground(rows_11, 1193)
    # Prove 100% hash identity across mode 10 and mode 11 (fixed uid0/uid1)
    assert [x["sha256"] for x in staff_ground_10] == [x["sha256"] for x in staff_ground_11]
    assert [x["sha256"] for x in staff_other_10] == [x["sha256"] for x in staff_other_11]

    katana_ground = [
        {"slot_idx": 0, "row_idx": 1191, "sid": "0xF181", **digest_obj(comp["katana_rows_196"][0])},
        {"slot_idx": 1, "row_idx": 1192, "sid": "0xF182", **digest_obj(comp["katana_rows_196"][1])},
    ]

    orig_active = comp["active351_base_rows"]
    orig_vanilla = comp["van351_rows"]
    pairing = {
        "schema_version": "2.0.0",
        "game_version": "3.0.1.0",
        "skill_table_entry_index": 351,
        "stride": 196,
        "original_count": 1191,
        "fixed_uid_policy": {
            "katana_uid0_range": [KATANA_UID0_BASE, KATANA_UID0_BASE + 1],
            "katana_uid1_range": [KATANA_UID1_BASE, KATANA_UID1_BASE + 1],
            "staff_uid0_range": [STAFF_UID0_BASE, STAFF_UID0_BASE + 22],
            "staff_uid1_range": [STAFF_UID1_BASE, STAFF_UID1_BASE + 22],
            "staff_hashes_identical_in_mode_10_and_11": True,
        },
        "mode_row_counts": {
            "00_vanilla_active": 1191,
            "01_katana_only": 1193,
            "10_staff_only": 1214,
            "11_both": 1216,
        },
        "original_active_hashes_hex": [hashlib.sha256(r).hexdigest() for r in orig_active],
        "original_active_hashes_bytes": [list(hashlib.sha256(r).digest()) for r in orig_active],
        "original_vanilla_hashes_hex": [hashlib.sha256(r).hexdigest() for r in orig_vanilla],
        "original_vanilla_hashes_bytes": [list(hashlib.sha256(r).digest()) for r in orig_vanilla],
        "original_vanilla_112": comp["vanilla_112_records"],
        "katana_ground": katana_ground,
        "staff_ground_10_staff_only": staff_ground_10,
        "staff_rows_array_10_staff_only": [x["row_idx"] for x in staff_ground_10],
        "staff_other_10_staff_only": staff_other_10,
        "staff_ground_11_both": staff_ground_11,
        "staff_rows_array_11_both": [x["row_idx"] for x in staff_ground_11],
        "staff_other_11_both": staff_other_11,
        "staff_category_03_1178": comp["staff_cat_meta"],
        "fixtures": fixtures_meta,
    }
    return fixtures_meta, pairing


def write_n3lfmb(
    out_path: Path,
    archive_vol: int,
    records: list[tuple[int, int, int, str, bytes]],
) -> dict:
    """Write a PATCH_FORMAT.md §3.1 .n3lfmb ('N3LF' v1) pack.

    Each record tuple: (entry_index, op, target_is_compressed, lfmo_path_no_slash, raw_bytes).
    Fixed per-record header is exactly 48 bytes (0x30):
      <I B B H I I 32s> = entry_index, op, target_is_compressed, lfmo_path_len, raw_size, zlib_size, raw_sha256
    """
    assert archive_vol in (1, 2, 3, 6, 8, 17)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    buf = bytearray(struct.pack("<4s5I", b"N3LF", 1, archive_vol, len(records), 0, 0))
    assert len(buf) == 24
    rec_meta = []
    for entry_index, op, target_is_compressed, lfmo_path, raw in records:
        assert op in (0, 1)
        if op == 0:
            assert lfmo_path == "" and target_is_compressed in (0, 1, 0xFF)
        else:
            assert lfmo_path != "" and not lfmo_path.startswith("/") and target_is_compressed in (0, 1)
        path_b = lfmo_path.encode("ascii")
        raw_sha = hashlib.sha256(raw).digest()
        zdata = zlib.compress(raw, 9)
        if len(zdata) < len(raw):
            zlib_size = len(zdata)
            payload = zdata
        else:
            zlib_size = 0
            payload = raw
        hdr = struct.pack(
            "<IBBHII32s",
            entry_index,
            op,
            target_is_compressed,
            len(path_b),
            len(raw),
            zlib_size,
            raw_sha,
        )
        assert len(hdr) == 48
        buf.extend(hdr)
        buf.extend(path_b)
        buf.extend(payload)
        rec_meta.append({
            "entry_index": entry_index,
            "op": op,
            "target_is_compressed": target_is_compressed,
            "lfmo_path": lfmo_path,
            "raw_size": len(raw),
            "zlib_size": zlib_size,
            "raw_sha256": raw_sha.hex().upper(),
        })
    data = bytes(buf)
    out_path.write_bytes(data)
    return {
        "size_bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest().upper(),
        "archive_vol": archive_vol,
        "record_count": len(records),
        "records": rec_meta,
    }


def export_patch_bank(comp: dict) -> dict:
    """Export all 14 orthogonal .n3lfmb packs matching PATCH_FORMAT.md §2 & §3.1 1:1."""
    r03 = comp["r03"]
    r17 = comp["r17"]
    packs_spec: list[tuple[str, int, list[tuple[int, int, int, str, bytes]]]] = [
        # archive_03 (10 packs)
        ("a03/skill351_a1_k0_s0.n3lfmb", 3, [(r03["skill_table"], 0, 0xFF, "", comp["skill_table_raw_by_mode"]["act1_k0_s0"])]),
        ("a03/skill351_a1_k1_s0.n3lfmb", 3, [(r03["skill_table"], 0, 0xFF, "", comp["skill_table_raw_by_mode"]["act1_k1_s0"])]),
        ("a03/skill351_a1_k0_s1.n3lfmb", 3, [(r03["skill_table"], 0, 0xFF, "", comp["skill_table_raw_by_mode"]["act1_k0_s1"])]),
        ("a03/skill351_a1_k1_s1.n3lfmb", 3, [(r03["skill_table"], 0, 0xFF, "", comp["skill_table_raw_by_mode"]["act1_k1_s1"])]),
        ("a03/textlinks1094_k1_s0.n3lfmb", 3, [(r03["skill_text_links"], 0, 0xFF, "", comp["text_links_raw_by_ks"]["k1_s0"])]),
        ("a03/textlinks1094_k0_s1.n3lfmb", 3, [(r03["skill_text_links"], 0, 0xFF, "", comp["text_links_raw_by_ks"]["k0_s1"])]),
        ("a03/textlinks1094_k1_s1.n3lfmb", 3, [(r03["skill_text_links"], 0, 0xFF, "", comp["text_links_raw_by_ks"]["k1_s1"])]),
        ("a03/charaparam1155_yokai.n3lfmb", 3, [(r03["chara_param"], 0, 0xFF, "", comp["entry_03_1155_yokai"])]),
        ("a03/katana_d12_tree.n3lfmb", 3, [(r03["katana_skill_tree"], 0, 0xFF, "", comp["entry_03_1191_katana"])]),
        (
            "a03/splitstaff_entries.n3lfmb",
            3,
            [
                *((idx, 0, 0xFF, "", raw) for idx, raw in sorted(comp["staff_03_entries"].items())),
                (1534, 1, 0, TREE_PATH, comp["appended_03_1534"]),
            ],
        ),
        # archive_08 (1 pack)
        ("a08/splitstaff.n3lfmb", 8, [(0, 0, 0xFF, "", comp["entry_08_0_staff"])]),
        # archive_17 (3 packs — BOTH ZH-CN & EN-US)
        (
            "a17/loc_k1_s0.n3lfmb",
            17,
            sorted(
                [
                    (r17["skills_zh"], 0, 0xFF, "", comp["entry_17_504_katana"]),
                    (r17["skills_en"], 0, 0xFF, "", comp["entry_17_757_katana"]),
                    (r17["ui_zh"], 0, 0xFF, "", comp["ui_17_by_ks"]["k1_s0"][r17["ui_zh"]]),
                    (r17["ui_en"], 0, 0xFF, "", comp["ui_17_by_ks"]["k1_s0"][r17["ui_en"]]),
                ],
                key=lambda x: x[0],
            ),
        ),
        (
            "a17/loc_k0_s1.n3lfmb",
            17,
            sorted(
                [
                    (r17["items_zh"], 0, 0xFF, "", comp["entry_17_25_staff"]),
                    (r17["items_en"], 0, 0xFF, "", comp["entry_17_677_staff"]),
                    (r17["ui_zh"], 0, 0xFF, "", comp["ui_17_by_ks"]["k0_s1"][r17["ui_zh"]]),
                    (r17["ui_en"], 0, 0xFF, "", comp["ui_17_by_ks"]["k0_s1"][r17["ui_en"]]),
                ],
                key=lambda x: x[0],
            ),
        ),
        (
            "a17/loc_k1_s1.n3lfmb",
            17,
            sorted(
                [
                    (r17["items_zh"], 0, 0xFF, "", comp["entry_17_25_staff"]),
                    (r17["skills_zh"], 0, 0xFF, "", comp["entry_17_504_katana"]),
                    (r17["items_en"], 0, 0xFF, "", comp["entry_17_677_staff"]),
                    (r17["skills_en"], 0, 0xFF, "", comp["entry_17_757_katana"]),
                    (r17["ui_zh"], 0, 0xFF, "", comp["ui_17_by_ks"]["k1_s1"][r17["ui_zh"]]),
                    (r17["ui_en"], 0, 0xFF, "", comp["ui_17_by_ks"]["k1_s1"][r17["ui_en"]]),
                ],
                key=lambda x: x[0],
            ),
        ),
    ]
    packs_info: dict[str, dict] = {}
    total_bytes = 0
    for rel, vol, recs in packs_spec:
        info = write_n3lfmb(PATCH_BANK_DIR / rel, vol, recs)
        packs_info[rel] = info
        total_bytes += info["size_bytes"]
    bank_manifest = {
        "schema_version": "2.0.0",
        "game_version": "3.0.1.0",
        "pack_count": len(packs_info),
        "total_size_bytes": total_bytes,
        "packs": {k: {"size_bytes": v["size_bytes"], "sha256": v["sha256"]} for k, v in packs_info.items()},
        "pack_details": packs_info,
    }
    OUT_BANK_MANIFEST.write_text(json.dumps(bank_manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return bank_manifest


def main() -> None:
    verify_v301_baseline_pins()
    v301_03 = LfmbArchive(V301_BASELINE_DIR / "archive_03.bin")
    v301_08 = LfmbArchive(V301_BASELINE_DIR / "archive_08.bin")
    v301_17 = LfmbArchive(V301_BASELINE_DIR / "archive_17.bin")
    van202_03 = LfmbArchive(V202_VANILLA_03_DIR / "archive_03.bin")
    s09_03 = LfmbArchive(SPLIT09_03_DIR / "archive_03.bin")

    lfmo03 = lfio.parse_lfmo(V301_BASELINE_DIR / "lfm_order_03.bin")
    lfmo17 = lfio.parse_lfmo(V301_BASELINE_DIR / "lfm_order_17.bin")
    idx03_by_name = {v: k for k, v in lfmo03.items()}
    idx17_by_name = {v: k for k, v in lfmo17.items()}

    comp = build_modular_components(v301_03, idx03_by_name, v301_08, v301_17, idx17_by_name, van202_03, s09_03)
    bank_manifest = export_patch_bank(comp)
    fixtures_meta, pairing = build_four_fixtures_and_pairing(comp)

    OUT_PAIRING.write_text(json.dumps(pairing, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    # Cross-check mode 11_both archive_03 & archive_08 byte-identity against Phase 1 verified arch_03_08_17!
    p1_dir = ROOT / "DLC2_v301/build/arch_03_08_17/archive"
    for fname in ("archive_03.bin", "load_inf_03.bin", "lfm_order_03.bin", "archive_08.bin", "load_inf_08.bin"):
        assert sha_file(FIXTURES_DIR / "11_both/archive" / fname) == sha_file(p1_dir / fname), f"11_both drifted vs Phase 1 on {fname}"

    manifest = {
        "schema_version": "2.0.0",
        "game_version": "3.0.1.0",
        "offline": True,
        "patch_bank_manifest_sha256": sha_file(OUT_BANK_MANIFEST).upper(),
        "patch_bank_count": bank_manifest["pack_count"],
        "patch_bank_total_bytes": bank_manifest["total_size_bytes"],
        "uss_v2_pairing_sha256": sha_file(OUT_PAIRING).upper(),
        "uss_v2_pairing_size": OUT_PAIRING.stat().st_size,
        "phase1_11_both_03_08_byte_identical": True,
        "en_us_archive_17_tables": {"items_en": 677, "skills_en": 757, "ui_en": 882},
        "zh_cn_archive_17_tables": {"items_zh": 25, "skills_zh": 504, "ui_zh": 866},
        "fixtures": {
            k: {fk: fv for fk, fv in v.items() if not fk.endswith("_bytes")}
            for k, v in fixtures_meta.items()
        },
    }
    OUT_MANIFEST.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print(f"OK: Built {bank_manifest['pack_count']} .n3lfmb packs ({bank_manifest['total_size_bytes']:,} B total) + 4 fixtures + uss_v2_pairing.json!")
    for rel, info in bank_manifest["packs"].items():
        print(f"  pack {rel:34s}: {info['size_bytes']:9,d} B  {info['sha256'][:16]}...")
    for name, fm in fixtures_meta.items():
        print(f"  fix  {name:18s}: 03_entries={fm['archive_03_entry_count']} skill_rows={fm['skill_rows']} 03_sha={fm['archive_03_sha256'][:16]}... 17_changed={fm['archive_17_changed_indices']}")
    print(f"  uss_v2_pairing.json: {OUT_PAIRING.stat().st_size:,d} B, sha={sha_file(OUT_PAIRING)}")
    print("  11_both archive_03/load_inf_03/lfm_order_03/archive_08/load_inf_08 == Phase 1: 100% BYTE-IDENTICAL!")


if __name__ == "__main__":
    main()
