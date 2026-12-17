#!/usr/bin/env python3
"""Generate v2.0.0-beta1 Dynamic 4-Mode katana22_ids.hpp for UnrestrictedSkillSlots (uss_v2).

Reads:
  - DLC2_v301/baseline/v301_vanilla/archive/archive_03.bin (pure vanilla 03[351])
  - DLC2_v301/build/arch_03_08_17/archive/archive_03.bin (active_slots + katana + staff 03[351,559,1178])
  - Optionally cross-verifies against DLC2_v301/build/arch_03_08_17_v2/uss_v2_pairing.json if present!

Writes ONLY inside DLC2_v301/build/uss_v2/.
"""
from __future__ import annotations

import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(r"<REPO_ROOT>")
sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改" / "verify"))
from independent_parsers import LfmbArchive

VANILLA_03 = ROOT / "DLC2_v301" / "baseline" / "v301_vanilla" / "archive" / "archive_03.bin"
PAIRED_V1_03 = ROOT / "DLC2_v301" / "build" / "arch_03_08_17" / "archive" / "archive_03.bin"
PAIRING_V2_JSON = ROOT / "DLC2_v301" / "build" / "arch_03_08_17_v2" / "uss_v2_pairing.json"
OUT_SRC = ROOT / "DLC2_v301" / "build" / "uss_v2" / "project" / "src"


def sha_bytes(b: bytes) -> bytes:
    return hashlib.sha256(b).digest()


def fmt_hash(d: bytes) -> str:
    assert len(d) == 32
    return "Hash{" + ",".join(str(x) for x in d) + "}"


def fmt_bytes(b: bytes) -> str:
    return "{" + ",".join(str(x) for x in b) + "}"


def main() -> None:
    a_van = LfmbArchive(VANILLA_03)
    a_mod = LfmbArchive(PAIRED_V1_03)
    assert not a_van.errors and not a_mod.errors
    assert a_van.entry_count == 1534 and a_mod.entry_count == 1535

    raw_van_351 = a_van.decompress_entry(351)
    raw_mod_351 = a_mod.decompress_entry(351)
    stride = 196
    n_orig = 1191
    assert struct.unpack_from("<II", raw_van_351, 0) == (0x20042200, n_orig)
    assert struct.unpack_from("<II", raw_mod_351, 0) == (0x20042200, 1216)
    assert len(raw_van_351) == 8 + n_orig * stride
    assert len(raw_mod_351) == 8 + 1216 * stride

    orig_active_hashes: list[bytes] = []
    orig_vanilla_112: list[tuple[int, bytes]] = []
    for i in range(n_orig):
        rv = raw_van_351[8 + i * stride : 8 + (i + 1) * stride]
        rm = raw_mod_351[8 + i * stride : 8 + (i + 1) * stride]
        orig_active_hashes.append(sha_bytes(rm))
        if rv != rm:
            diffs = [j for j in range(stride) if rv[j] != rm[j]]
            assert set(diffs) <= {0xBA, 0xBB, 0xBC}, f"Unexpected diff at row {i}: {diffs}"
            orig_vanilla_112.append((i, sha_bytes(rv)))
    assert len(orig_vanilla_112) == 112, f"Expected 112 ActiveSlots stance diffs, got {len(orig_vanilla_112)}"

    katana_rows = [raw_mod_351[8 + (1191 + k) * stride : 8 + (1192 + k) * stride] for k in range(2)]
    assert struct.unpack_from("<H", katana_rows[0], 0x18)[0] == 0xF181
    assert struct.unpack_from("<H", katana_rows[1], 0x18)[0] == 0xF182
    katana_hashes = [sha_bytes(r) for r in katana_rows]

    staff_rows = [raw_mod_351[8 + (1193 + k) * stride : 8 + (1194 + k) * stride] for k in range(23)]
    staff_hashes = [sha_bytes(r) for r in staff_rows]
    # Verify expected 15 ground active staff skill IDs at relative indices
    rel_rows = [0, 1, 2, 3, 6, 7, 8, 9, 10, 11, 12, 16, 17, 18, 19]
    expected_sids = [
        0xF17A, 0xF190, 0xF191, 0xF192, 0xF195, 0xF196, 0xF197, 0xF198,
        0xF199, 0xF19A, 0xF19C, 0xF19B, 0xF19D, 0xF19E, 0xF19F,
    ]
    for rel, sid in zip(rel_rows, expected_sids, strict=True):
        got_sid = struct.unpack_from("<H", staff_rows[rel], 0x18)[0]
        assert got_sid == sid, f"Staff rel {rel}: got 0x{got_sid:04X} != 0x{sid:04X}"

    # Extract exact 03[559] row[19] (28B) and 03[1178] row[23] (128B)
    raw_559 = a_mod.decompress_entry(559)
    assert struct.unpack_from("<II", raw_559, 0) == (0x20042200, 20) and len(raw_559) == 8 + 20 * 28
    ctrl_row_28 = raw_559[8 + 19 * 28 : 8 + 20 * 28]
    assert struct.unpack("<7I", ctrl_row_28) == (0xF174, 0x9BA1, 0x9BA0, 0x56EB, 0x9BA2, 0x3F434E90, 0x800001EB)

    raw_1178 = a_mod.decompress_entry(1178)
    assert struct.unpack_from("<II", raw_1178, 0) == (0x20042200, 24)
    cat_row_128 = raw_1178[8 + 23 * 128 : 8 + 24 * 128]
    str_off = struct.unpack_from("<I", cat_row_128, 0)[0]
    assert str_off == 0xB1
    assert raw_1178[8 + 24 * 128 + str_off : 8 + 24 * 128 + str_off + 15] == b"CTG_TK_SAMURAI\0"

    # Mandatory strict cross-check against @schema03's uss_v2_pairing.json
    assert PAIRING_V2_JSON.is_file(), f"Missing {PAIRING_V2_JSON}"
    pv2 = json.loads(PAIRING_V2_JSON.read_text(encoding="utf-8"))
    print(f"Cross-checking against {PAIRING_V2_JSON} ...")
    assert pv2["schema_version"] == "2.0.0"
    assert pv2["game_version"] == "3.0.1.0"
    assert pv2["skill_table_entry_index"] == 351
    assert pv2["stride"] == 196
    assert pv2["original_count"] == 1191
    assert pv2["fixed_uid_policy"]["staff_hashes_identical_in_mode_10_and_11"] is True

    got_active = [bytes.fromhex(h) for h in pv2["original_active_hashes_hex"]]
    assert got_active == orig_active_hashes, "original_active_hashes_hex mismatch!"
    assert [bytes(x) for x in pv2["original_active_hashes_bytes"]] == orig_active_hashes

    got_112 = sorted((int(x["row_idx"]), bytes.fromhex(x["vanilla_sha256"])) for x in pv2["original_vanilla_112"])
    assert got_112 == orig_vanilla_112, "original_vanilla_112 mismatch!"

    got_katana = [bytes.fromhex(x["sha256"]) for x in pv2["katana_ground"]]
    assert got_katana == katana_hashes, "katana_ground mismatch!"

    # Verify all 15 staff_ground + 8 staff_other hashes in BOTH mode 10 and mode 11 match our StaffAll[0..22]
    for mode_key, base in [("10_staff_only", 1191), ("11_both", 1193)]:
        by_rel: dict[int, bytes] = {}
        for x in pv2[f"staff_ground_{mode_key}"]:
            by_rel[int(x["row_idx"]) - base] = bytes.fromhex(x["sha256"])
        for x in pv2[f"staff_other_{mode_key}"]:
            by_rel[int(x["row_idx"]) - base] = bytes.fromhex(x["sha256"])
        assert len(by_rel) == 23, f"{mode_key}: expected 23 staff rows, got {len(by_rel)}"
        for rel in range(23):
            assert by_rel[rel] == staff_hashes[rel], f"{mode_key} rel {rel} hash mismatch!"

    assert bytes(pv2["staff_category_03_1178"]["cold_bytes"]) == cat_row_128, "staff_category_03_1178 cold_bytes mismatch!"

    # Also verify all 4 real built fixture archive_03.bin files match SHA-256 and entry counts
    for fkey, want_rows, want_entries in [
        ("00_vanilla_active", 1191, 1534),
        ("01_katana_only",    1193, 1534),
        ("10_staff_only",     1214, 1535),
        ("11_both",           1216, 1535),
    ]:
        fmeta = pv2["fixtures"][fkey]
        assert fmeta["skill_rows"] == want_rows and fmeta["archive_03_entry_count"] == want_entries
        fa03 = ROOT / fmeta["archive_03_rel"]
        fli03 = ROOT / fmeta["load_inf_03_rel"]
        assert hashlib.sha256(fa03.read_bytes()).hexdigest() == fmeta["archive_03_sha256"], f"{fkey} archive_03 SHA mismatch!"
        assert hashlib.sha256(fli03.read_bytes()).hexdigest() == fmeta["load_inf_03_sha256"], f"{fkey} load_inf_03 SHA mismatch!"
    cross_checked = True
    print("  100% parity with uss_v2_pairing.json + all 4 real built archive_03 fixtures!")

    # Emit src/katana22_ids.hpp
    lines = [
        "#pragma once",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "// Auto-generated by scripts/gen_v2_tables.py for Nioh 3 Steam v3.0.1.0 (v2.0.0-beta1 4-mode pairing).",
        "// Strict row-level SHA-256 verification across all 4 valid archive_03 configurations:",
        "//   Mode 00 (vanilla_only): 1191 rows (vanilla OR 112 ActiveSlots stance unlocks), 1534 entries",
        "//   Mode 01 (katana_only):  1193 rows (+F181/F182), 1534 entries",
        "//   Mode 10 (staff_only):   1214 rows (+23 Samurai Splitstaff rows, fixed uid0/uid1), 1535 entries",
        "//   Mode 11 (both):         1216 rows (+F181/F182 + 23 Samurai Splitstaff rows), 1535 entries",
        "namespace uss::katana22 {",
        "using Hash = std::array<uint8_t, 32>;",
        "inline constexpr size_t Stride = 196;",
        "inline constexpr size_t OriginalCount = 1191;",
        "inline constexpr size_t KatanaRows = 1193;",
        "inline constexpr size_t StaffOnlyRows = 1214;",
        "inline constexpr size_t BothRows = 1216;",
        "inline constexpr size_t PairRows = BothRows;",
        "inline constexpr uint32_t SkillTableEntry = 351;",
        "inline constexpr uint32_t ControllerRefsEntry = 559;",
        "inline constexpr uint32_t WeaponCategoriesEntry = 1178;",
        "inline constexpr size_t BaseArchiveEntryCount = 1534;",
        "inline constexpr size_t StaffArchiveEntryCount = 1535;",
        "",
        "struct VanillaRowHash {",
        "    uint16_t index;",
        "    Hash sha;",
        "};",
        "",
        "inline constexpr std::array<Hash, 2> KatanaGround{",
        "    " + fmt_hash(katana_hashes[0]) + ",",
        "    " + fmt_hash(katana_hashes[1]),
        "};",
        "",
        "inline constexpr std::array<Hash, 23> StaffAll{",
    ]
    for i, h in enumerate(staff_hashes):
        comma = "," if i + 1 < len(staff_hashes) else ""
        lines.append(f"    {fmt_hash(h)}{comma}")
    lines += [
        "};",
        "",
        "inline constexpr std::array<uint8_t, 28> StaffControllerRow" + fmt_bytes(ctrl_row_28) + ";",
        "inline constexpr std::array<uint8_t, 128> StaffCategoryColdRow" + fmt_bytes(cat_row_128) + ";",
        "",
        "inline constexpr std::array<VanillaRowHash, 112> OriginalVanilla112{",
    ]
    for i, (row_idx, h) in enumerate(orig_vanilla_112):
        comma = "," if i + 1 < len(orig_vanilla_112) else ""
        lines.append(f"    VanillaRowHash{{{row_idx}u, {fmt_hash(h)}}}{comma}")
    lines += [
        "};",
        "",
        "inline constexpr std::array<Hash, OriginalCount> Original{",
    ]
    for i, h in enumerate(orig_active_hashes):
        comma = "," if i + 1 < len(orig_active_hashes) else ""
        lines.append(f"    {fmt_hash(h)}{comma}")
    lines += [
        "};",
        "} // namespace uss::katana22",
        "",
    ]

    out_path = OUT_SRC / "katana22_ids.hpp"
    out_path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"Wrote {out_path} ({out_path.stat().st_size:,} B, cross_checked_v2_json={cross_checked})")


if __name__ == "__main__":
    main()
