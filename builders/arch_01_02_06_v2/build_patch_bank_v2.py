"""Master Patch Bank Exporter for Nioh 3 Steam v3.0.1.0 (DLC2) v2.0.0-beta1 archive_01, archive_02, archive_06.

Conforms 100% 1:1 to DLC2_v301/manager_v2/composer/PATCH_FORMAT.md (#70/#76):
  Emits all 21 modular patch bank files under --out-dir (default: DLC2_v301/build/arch_01_02_06_v2/patch_bank/):
    a01/ (17 files):
      weapons_a0_balanced.n3lfmb, weapons_a0_full.n3lfmb,
      weapons_a1_off.n3lfmb, weapons_a1_balanced.n3lfmb, weapons_a1_full.n3lfmb,
      katana_d12_a1_off.n3lfmb, katana_d12_a1_balanced.n3lfmb, katana_d12_a1_full.n3lfmb,
      common307_a1_y0.n3lfmb, common307_a0_y1.n3lfmb, common307_a1_y1.n3lfmb,
      yokai_84.n3lfmb, human_v5.n3lfmb, human_v4_delta.n3lfmb, splitstaff_append.n3lfmb,
      dash_tracking.json, combat_ops.json
    a02/ (3 files):
      katana_d12.n3lfmb, yokai_suite.n3lfmb, splitstaff_append.n3lfmb
    a06/ (1 file):
      splitstaff_append.n3lfmb
  Plus arch_01_02_06_v2_manifest.json with exact size_bytes & uppercase SHA-256 digests.

Strictly read-only on DLC2_v301/baseline/, DLC2_v301/build/arch_01_02_06/, Wave11_next/, dist/, and live game dir.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import zlib

_HERE = Path(__file__).resolve().parent
_ROOT = Path(r"<REPO_ROOT>")
_V1_DIR = str(_ROOT / "DLC2_v301/build/arch_01_02_06")
for _d in (str(_HERE), _V1_DIR):
    if _d not in sys.path:
        sys.path.insert(0, _d)

from common_v301 import (  # noqa: E402
    STAFF_01_REL,
    STAFF_02_REL,
    STAFF_06_REL,
    V301_BASELINE_DIR,
    LfmbArchive,
    build_lfmo_v2_to_v3_map,
    sha_file,
    verify_v301_baseline_pins,
)
import layer_katana_d12_v301 as lk1  # noqa: E402
import layer_yokai_burst_v301 as ly1  # noqa: E402
import layer_splitstaff_v301 as ls1  # noqa: E402
import dash_tracking_v301 as dt2  # noqa: E402
import humandown_v301_v2 as hd2  # noqa: E402
import layer_weapons_v301_v2 as lw2  # noqa: E402


BANK_REL_FILES = (
    "a01/weapons_a0_balanced.n3lfmb",
    "a01/weapons_a0_full.n3lfmb",
    "a01/weapons_a1_off.n3lfmb",
    "a01/weapons_a1_balanced.n3lfmb",
    "a01/weapons_a1_full.n3lfmb",
    "a01/katana_d12_a1_off.n3lfmb",
    "a01/katana_d12_a1_balanced.n3lfmb",
    "a01/katana_d12_a1_full.n3lfmb",
    "a01/common307_a1_y0.n3lfmb",
    "a01/common307_a0_y1.n3lfmb",
    "a01/common307_a1_y1.n3lfmb",
    "a01/yokai_84.n3lfmb",
    "a01/human_v5.n3lfmb",
    "a01/human_v4_delta.n3lfmb",
    "a01/splitstaff_append.n3lfmb",
    "a01/dash_tracking.json",
    "a01/combat_ops.json",
    "a02/katana_d12.n3lfmb",
    "a02/yokai_suite.n3lfmb",
    "a02/splitstaff_append.n3lfmb",
    "a06/splitstaff_append.n3lfmb",
)


def encode_n3lfmb(
    archive_vol: int,
    records: list[tuple[int, int, int, str, bytes]],
) -> bytes:
    """Encode an N3LF v1 binary pack strictly matching PATCH_FORMAT.md §3.1 (#70/#76):
      Header (24B): <4sIIIII (magic='N3LF', version=1, archive_vol, record_count, flags=0, reserved=0)
      Per-record fixed header (48B = 0x30):
        <IBBHII32s (entry_index, op, target_is_compressed, lfmo_path_len, raw_size, zlib_size, raw_sha256)
      Followed by lfmo_path (ASCII, no leading '/', no NUL) and zlib.compress(raw, 9).
    """
    assert archive_vol in (1, 2, 3, 6, 8, 17)
    out = bytearray(struct.pack("<4sIIIII", b"N3LF", 1, archive_vol, len(records), 0, 0))
    for entry_index, op, target_comp, lfmo_path, raw in sorted(records, key=lambda r: (r[1], r[0])):
        assert op in (0, 1)
        if op == 0:
            assert lfmo_path == "" and target_comp in (0, 1, 0xFF)
            path_b = b""
        else:
            assert lfmo_path and not lfmo_path.startswith("/") and target_comp in (0, 1)
            path_b = lfmo_path.encode("ascii")
        raw_sha = hashlib.sha256(raw).digest()
        z_payload = zlib.compress(raw, level=9)
        rec_hdr = struct.pack(
            "<IBBHII32s",
            entry_index,
            op,
            target_comp,
            len(path_b),
            len(raw),
            len(z_payload),
            raw_sha,
        )
        assert len(rec_hdr) == 48
        out.extend(rec_hdr)
        out.extend(path_b)
        out.extend(z_payload)
    return bytes(out)


def write_replace_pack(dst: Path, archive_vol: int, entry_map: dict[int, bytes]) -> None:
    recs = [(idx, 0, 0xFF, "", raw) for idx, raw in sorted(entry_map.items())]
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(encode_n3lfmb(archive_vol, recs))


def write_append_pack(
    dst: Path,
    archive_vol: int,
    entry_index: int,
    target_is_compressed: int,
    lfmo_rel_no_slash: str,
    raw: bytes,
) -> None:
    recs = [(entry_index, 1, target_is_compressed, lfmo_rel_no_slash, raw)]
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(encode_n3lfmb(archive_vol, recs))


def build_patch_bank(out_dir: Path, manifest_path: Path | None = None) -> dict:
    """Build all 21 modular patch bank files for archive_01, archive_02, and archive_06."""
    verify_v301_baseline_pins()

    v3_a01 = LfmbArchive(V301_BASELINE_DIR / "archive_01.bin")
    v3_a02 = LfmbArchive(V301_BASELINE_DIR / "archive_02.bin")
    v3_a06 = LfmbArchive(V301_BASELINE_DIR / "archive_06.bin")
    assert not (v3_a01.errors or v3_a02.errors or v3_a06.errors)

    m01, _, _ = build_lfmo_v2_to_v3_map("01")
    m02, _, _ = build_lfmo_v2_to_v3_map("02")
    m06, _, _ = build_lfmo_v2_to_v3_map("06")

    # 1. All 9 weapon bases + 3 common307 combos + combat_ops.json
    weapon_bases, common307, wid_to_v3_entry, w_summary = lw2.build_all_weapon_bases_and_common307(
        v3_a01, v3_a02, m01, m02
    )
    combat_ops_doc = lw2.build_combat_ops_document(weapon_bases, wid_to_v3_entry)

    # 2. Exact 64-entry dash_tracking.json (PATCH_FORMAT.md §3.2)
    dt_raw = dt2.build_dash_tracking_table(v3_a01)
    dash_tracking_doc = {
        "schema_version": "2.0.0",
        "offset_in_sec1": 304,
        "patch_size": 30,
        "entries": [
            {
                "entry_idx": e["archive_01_idx"],
                "weapon_id": e["weapon_id"],
                "state_idx": e["state_idx"],
                "action_code": e["action_code"],
                "stance": e["stance"].lower(),
                "attack_kind": e["attack_kind"],
                "strong_heavy": e["bytes_30"]["strong_heavy"].upper(),
                "low_all": e["bytes_30"]["low_all"].upper(),
                "vanilla_all": e["bytes_30"]["vanilla_all"].upper(),
            }
            for e in dt_raw["entries"]
        ],
    }

    # 3. Yokai suite (85 archive_01 entries excl. 307 + 02[1029] + 02[1071])
    l3_a01, l3_a02, l3_summary = ly1.build_layer3_yokai_burst(
        v3_a01, v3_a02, m01, m02, v3_a01.decompress_entry(m01[282])
    )
    yokai_84_map = {k: v for k, v in l3_a01.items() if k != 307}
    assert len(yokai_84_map) == 85 and 302 in yokai_84_map and 307 not in yokai_84_map
    assert sorted(l3_a02.keys()) == [1029, 1071]

    # 4. HumanDown v5 (39 entries) & HumanDown v4 delta (strictly 5 kneeling bosses {67,77,106,214,249})
    hd_v5_map, hd_v5_sum = hd2.build_humandown_45(V301_BASELINE_DIR / "archive_01.bin", variant="v5")
    hd_v4_map, hd_v4_sum = hd2.build_humandown_45(V301_BASELINE_DIR / "archive_01.bin", variant="v4")
    hd_v4_delta_keys = sorted(k for k in hd_v5_map if hd_v5_map[k] != hd_v4_map[k])
    assert hd_v4_delta_keys == [67, 77, 106, 214, 249], f"Unexpected HumanDown v4 delta keys: {hd_v4_delta_keys}"
    hd_v4_delta_map = {k: hd_v4_map[k] for k in hd_v4_delta_keys}

    # Verify strict disjointness across orthogonal archive_01 sets
    weapon_keys = set(weapon_bases["a1_full"].keys())
    assert len(weapon_keys) == 17 and 307 not in weapon_keys
    assert not (weapon_keys & set(yokai_84_map))
    assert not (weapon_keys & set(hd_v5_map))
    assert not (set(yokai_84_map) & set(hd_v5_map))
    assert 307 not in set(hd_v5_map)

    # 5. Katana D12 02[810]
    raw_810, l2_02_sum = lk1.build_katana_d12_02(v3_a02, m02[764])

    # 6. Samurai Splitstaff appended entries 01[570], 02[1312], 06[55]
    raw_570, raw_1312, raw_55, l5_sum = ls1.build_layer5_splitstaff(v3_a01, v3_a02, v3_a06, m01, m02, m06)
    comp_570 = 1 if v3_a01.entries[m01[412]].is_compressed else 0
    comp_1312 = 1 if v3_a02.entries[m02[670]].is_compressed else 0
    comp_55 = 1 if v3_a06.entries[m06[47]].is_compressed else 0
    assert (comp_570, comp_1312, comp_55) == (1, 1, 1)

    # ---- Emit all 21 patch bank files ----
    out_dir.mkdir(parents=True, exist_ok=True)

    # a01/ weapon bases (5 non-vanilla packs)
    for base_id in ("a0_balanced", "a0_full", "a1_off", "a1_balanced", "a1_full"):
        write_replace_pack(out_dir / f"a01/weapons_{base_id}.n3lfmb", 1, weapon_bases[base_id])

    # a01/ Katana D12 overrides (3 packs)
    for dash_mode in ("off", "balanced", "full"):
        kd_id = f"katana_d12_a1_{dash_mode}"
        write_replace_pack(out_dir / f"a01/{kd_id}.n3lfmb", 1, weapon_bases[kd_id])

    # a01/ common307 (3 packs)
    for ck in ("a1_y0", "a0_y1", "a1_y1"):
        write_replace_pack(out_dir / f"a01/common307_{ck}.n3lfmb", 1, {307: common307[ck]})

    # a01/ orthogonal packs
    write_replace_pack(out_dir / "a01/yokai_84.n3lfmb", 1, yokai_84_map)
    write_replace_pack(out_dir / "a01/human_v5.n3lfmb", 1, hd_v5_map)
    write_replace_pack(out_dir / "a01/human_v4_delta.n3lfmb", 1, hd_v4_delta_map)
    write_append_pack(out_dir / "a01/splitstaff_append.n3lfmb", 1, 570, comp_570, STAFF_01_REL, raw_570)

    # a01/ JSON tables
    (out_dir / "a01/dash_tracking.json").write_text(
        json.dumps(dash_tracking_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    (out_dir / "a01/combat_ops.json").write_text(
        json.dumps(combat_ops_doc, separators=(",", ":"), ensure_ascii=False) + "\n", encoding="utf-8"
    )

    # a02/ packs
    write_replace_pack(out_dir / "a02/katana_d12.n3lfmb", 2, {810: raw_810})
    write_replace_pack(out_dir / "a02/yokai_suite.n3lfmb", 2, l3_a02)
    write_append_pack(out_dir / "a02/splitstaff_append.n3lfmb", 2, 1312, comp_1312, STAFF_02_REL, raw_1312)

    # a06/ pack
    write_append_pack(out_dir / "a06/splitstaff_append.n3lfmb", 6, 55, comp_55, STAFF_06_REL, raw_55)

    packs_meta: dict[str, dict] = {}
    total_bytes = 0
    for rel in BANK_REL_FILES:
        p = out_dir / rel
        assert p.is_file(), f"Missing emitted bank file: {p}"
        sz = p.stat().st_size
        total_bytes += sz
        packs_meta[rel] = {
            "size_bytes": sz,
            "sha256": sha_file(p).upper(),
        }

    manifest = {
        "schema_version": "2.0.0",
        "target_game_version": "3.0.1.0",
        "component": "arch_01_02_06_v2",
        "patch_bank_dir": str(out_dir),
        "file_count": len(packs_meta),
        "total_bytes": total_bytes,
        "packs": packs_meta,
        "summary": {
            "weapon_bases": w_summary["weapon_bases"],
            "common307": w_summary["common307"],
            "dash_tracking": {
                "entry_count": dt_raw["entry_count"],
                "strong_heavy_counts": dt_raw["strong_heavy_counts"],
            },
            "humandown_v5": {
                "tables_covered": hd_v5_sum["total_human_tables_covered"],
                "modified_count": hd_v5_sum["modified_table_count"],
                "max_u0e": hd_v5_sum["max_u0e"],
                "max_u0e_table": hd_v5_sum["max_u0e_table"],
            },
            "humandown_v4": {
                "tables_covered": hd_v4_sum["total_human_tables_covered"],
                "modified_count": hd_v4_sum["modified_table_count"],
                "delta_keys_vs_v5": hd_v4_delta_keys,
                "max_u0e": hd_v4_sum["max_u0e"],
                "max_u0e_table": hd_v4_sum["max_u0e_table"],
            },
            "yokai_84_entry_count": len(yokai_84_map),
            "katana_d12_02_810": l2_02_sum,
            "splitstaff": l5_sum,
        },
    }

    if manifest_path is not None:
        manifest_path.parent.mkdir(parents=True, exist_ok=True)
        manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", type=Path, default=_HERE / "patch_bank")
    parser.add_argument("--manifest", type=Path, default=_HERE / "arch_01_02_06_v2_manifest.json")
    parser.add_argument(
        "--check-repro",
        action="store_true",
        help="Run a second independent build into a temp directory and assert all 21 bank files are byte-identical",
    )
    args = parser.parse_args()

    m1 = build_patch_bank(args.out_dir, args.manifest)
    print(
        f"Built arch_01_02_06_v2 patch_bank OK: {m1['file_count']} files, {m1['total_bytes']:,} B total\n"
        f"  manifest: {args.manifest}"
    )
    for rel, info in m1["packs"].items():
        print(f"    {rel:38s} {info['size_bytes']:10,d} B  {info['sha256'][:16]}...")

    if args.check_repro:
        tmp_dir = Path(tempfile.mkdtemp(prefix="arch_01_02_06_v2_repro_"))
        try:
            m2 = build_patch_bank(tmp_dir, manifest_path=None)
            assert m1["packs"] == m2["packs"], "Non-deterministic patch_bank build detected!"
            print(f"Deterministic double-build check PASS: {m1['file_count']}/{m1['file_count']} files byte-identical!")
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
