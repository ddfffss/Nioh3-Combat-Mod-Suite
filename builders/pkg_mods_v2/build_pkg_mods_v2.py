#!/usr/bin/env python3
"""Build the v2.0.0-beta1 modular pkg_mods_v2 patch bank strictly conforming to
DLC2_v301/manager_v2/composer/PATCH_FORMAT.md (§§2, 3.5, 3.6, 3.7).

Outputs (all under DLC2_v301/build/pkg_mods_v2/):
  patch_bank/
    pkg/
      assets_yokai.n3rdb
      assets_katana_d12.n3rdb
      kids_2082ad97_yokai.n3kids
      kids_2082ad97_katana.n3kids
      kids_2082ad97_staff.n3kids
      kids_6d011726_staff.n3kids
      kids_97485e9b_katana.n3kids
      kids_d14d76ef_katana.n3kids
      kids_d14d76ef_staff.n3kids
      kids_d14d76ef_yokai.n3kids
      kids_b290631c_katana.n3kids
      kipulse_audio.json
      kipulse_visual.json
    mods/
      Katana_D3/               (9 .g1a files)
      YokaiMorph_V4_N2Port/    (22 files; 0x14EF2B85.g1a strictly forbidden)
  pkg_mods_v2_manifest.json
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shutil
import struct
import zlib

from pkg_mods_core import (
    ADDED_KATANA,
    ADDED_YOKAI,
    FDATA_HASH,
    PHASE1_MODS,
    PkgModsV2Core,
    STREAM_INDEX,
    pm1,
    sha256_bytes,
)

HERE = Path(__file__).resolve().parent
RETIRED_BRUTE_LOOSE = "0x14EF2B85.g1a"

# .n3rdb binary header & record structs (PATCH_FORMAT.md §3.6)
H_N3RD = struct.Struct("<4s4I")       # magic="N3RD", version=1, asset_count, stream_index=158, fdata_hash=0xB41FDD87
H_N3RD_REC = struct.Struct("<7I32s")  # ktid, kind, nparams, count, options_len, raw_size, zlib_size, raw_sha256[32]

# .n3kids binary header & record structs (PATCH_FORMAT.md §3.5)
H_N3KD = struct.Struct("<4s5I")       # magic="N3KD", version=1, target_rid, record_count, flags, reserved=0
H_N3KD_REC = struct.Struct("<IB3sI")  # object_id, op (0=replace,1=append,2=insert_sorted), reserved[3], rec_size

OP_REPLACE = 0
OP_APPEND = 1
OP_INSERT_SORTED = 2


def pack_n3rdb(assets: list[dict]) -> bytes:
    """Serialize custom RDB/fdata assets into N3RD v1 binary pack (sorted by ktid)."""
    ordered = sorted(assets, key=lambda a: a["rid"])
    out = bytearray(H_N3RD.pack(b"N3RD", 1, len(ordered), STREAM_INDEX, FDATA_HASH))
    for a in ordered:
        raw = a["raw_bytes"]
        options = a["options"]
        z = zlib.compress(raw, level=9)
        digest = hashlib.sha256(raw).digest()
        out.extend(
            H_N3RD_REC.pack(
                a["rid"],
                a["type_id"],
                a["nparams"],
                a["count"],
                len(options),
                len(raw),
                len(z),
                digest,
            )
        )
        out.extend(options)
        out.extend(z)
    return bytes(out)


def pack_n3kids(target_rid: int, records: list[tuple[int, int, bytes]], key_sorted: bool = False) -> bytes:
    """Serialize KIDSOBJDB delta records into N3KD v1 binary pack."""
    flags = 1 if key_sorted else 0
    out = bytearray(H_N3KD.pack(b"N3KD", 1, target_rid, len(records), flags, 0))
    for oid, op, rec in records:
        assert op in (OP_REPLACE, OP_APPEND, OP_INSERT_SORTED)
        assert rec[:8] == b"IDOK0000"
        assert struct.unpack_from("<I", rec, 12)[0] == oid, f"ID mismatch: 0x{oid:08X}"
        pad = (-len(rec)) % 4
        aligned = rec + (b"\x00" * pad)
        assert len(aligned) % 4 == 0
        out.extend(H_N3KD_REC.pack(oid, op, b"\x00\x00\x00", len(aligned)))
        out.extend(aligned)
    return bytes(out)


def build_patch_bank(out_dir: Path) -> dict:
    core = PkgModsV2Core()
    d = core.kids_deltas

    bank_dir = out_dir / "patch_bank"
    pkg_dir = bank_dir / "pkg"
    mods_dir = bank_dir / "mods"
    if bank_dir.exists():
        shutil.rmtree(bank_dir)
    pkg_dir.mkdir(parents=True, exist_ok=True)
    mods_dir.mkdir(parents=True, exist_ok=True)

    packs_meta: dict[str, dict] = {}

    def write_pkg(filename: str, data: bytes) -> None:
        p = pkg_dir / filename
        p.write_bytes(data)
        packs_meta[f"pkg/{filename}"] = {
            "size_bytes": len(data),
            "sha256": sha256_bytes(data),
        }

    # 1. Added RDB/FDATA asset packs (.n3rdb)
    write_pkg("assets_yokai.n3rdb", pack_n3rdb([core.added_assets[r] for r in ADDED_YOKAI]))
    write_pkg("assets_katana_d12.n3rdb", pack_n3rdb([core.added_assets[r] for r in ADDED_KATANA]))

    # 2. KIDSOBJDB delta packs (.n3kids)
    # 2a. 0x2082AD97
    write_pkg(
        "kids_2082ad97_yokai.n3kids",
        pack_n3kids(
            pm1.RID_LIB,
            [(pm1.COMMON_BANK, OP_REPLACE, d["0x2082AD97"]["yokai_spans"][0][2])],
        ),
    )
    katana_lib_recs = [
        (pm1.KATANA_BANK, OP_REPLACE, d["0x2082AD97"]["katana_spans"][0][2]),
        *[
            (struct.unpack_from("<I", rec, 12)[0], OP_APPEND, rec)
            for rec in d["0x2082AD97"]["katana_appends"]
        ],
    ]
    write_pkg("kids_2082ad97_katana.n3kids", pack_n3kids(pm1.RID_LIB, katana_lib_recs))
    staff_lib_recs = [
        (struct.unpack_from("<I", rec, 12)[0], OP_APPEND, rec)
        for rec in d["0x2082AD97"]["staff_appends"]
    ]
    write_pkg("kids_2082ad97_staff.n3kids", pack_n3kids(pm1.RID_LIB, staff_lib_recs))

    # 2b. 0x6D011726 (staff only)
    write_pkg(
        "kids_6d011726_staff.n3kids",
        pack_n3kids(
            pm1.RID_REG,
            [(pm1.STAFF_REG_OBJ, OP_REPLACE, d["0x6D011726"]["staff_spans"][0][2])],
        ),
    )

    # 2c. 0x97485E9B (katana only, key-sorted INSERT_SORTED)
    scene_recs = [
        (struct.unpack_from("<I", rec, 12)[0], OP_INSERT_SORTED, rec)
        for _, rec in d["0x97485E9B"]["katana_insertions"]
    ]
    scene_recs.sort(key=lambda x: x[0])
    write_pkg("kids_97485e9b_katana.n3kids", pack_n3kids(pm1.RID_SCENE, scene_recs, key_sorted=True))

    # 2d. 0xD14D76EF (pure tail appends: katana 50, staff 41, yokai 2)
    write_pkg(
        "kids_d14d76ef_katana.n3kids",
        pack_n3kids(
            pm1.RID_MASTER,
            [(oid, OP_APPEND, rec) for oid, rec in zip(d["0xD14D76EF"]["katana_ids"], d["0xD14D76EF"]["katana_appends"])],
        ),
    )
    write_pkg(
        "kids_d14d76ef_staff.n3kids",
        pack_n3kids(
            pm1.RID_MASTER,
            [(oid, OP_APPEND, rec) for oid, rec in zip(d["0xD14D76EF"]["staff_ids"], d["0xD14D76EF"]["staff_appends"])],
        ),
    )
    write_pkg(
        "kids_d14d76ef_yokai.n3kids",
        pack_n3kids(
            pm1.RID_MASTER,
            [(oid, OP_APPEND, rec) for oid, rec in zip(d["0xD14D76EF"]["yokai_ids"], d["0xD14D76EF"]["yokai_appends"])],
        ),
    )

    # 2e. 0xB290631C (katana loose model bindings, 14 pure tail appends)
    b2_recs = [
        (struct.unpack_from("<I", rec, 12)[0], OP_APPEND, rec)
        for rec in d["0xB290631C"]["katana_appends"]
    ]
    write_pkg("kids_b290631c_katana.n3kids", pack_n3kids(pm1.RID_MODELS, b2_recs))

    # 3. KiPulseSound & KiPulseVisual recipes (PATCH_FORMAT.md §3.7 exact schema)
    audio_banks = []
    for b in core.audio_recipe["banks"]:
        rid = b["id"]
        van_slice = core.v301_rdb_map[rid]
        # Re-read vanilla uncompressed sha256 via core helper
        from pkg_mods_core import read_vanilla_idrk_slice

        info = read_vanilla_idrk_slice(core.vanilla_fdata_dir, core.rdx_map, core.v301_rdb_map, rid)
        audio_banks.append(
            {
                "id": rid,
                "fdata": b["fdata"],
                "offset": b["offset"],
                "stored": b["stored"],
                "size": b["size"],
                "vanilla_sha256": info["raw_sha256"],
                "result_sha256": b["expected_sha256"],
                "ops": b["ops"],
            }
        )
    audio_doc = {"version": 1, "banks": audio_banks}
    write_pkg(
        "kipulse_audio.json",
        (json.dumps(audio_doc, separators=(",", ":"), ensure_ascii=True) + "\n").encode("ascii"),
    )

    visual_files = []
    for f in core.visual_recipe["files"]:
        rid = f["id"]
        from pkg_mods_core import read_vanilla_idrk_slice

        info = read_vanilla_idrk_slice(core.vanilla_fdata_dir, core.rdx_map, core.v301_rdb_map, rid)
        visual_files.append(
            {
                "id": rid,
                "fdata": f["fdata"],
                "offset": f["offset"],
                "stored": f["stored"],
                "size": f["size"],
                "vanilla_sha256": info["raw_sha256"],
                "result_sha256": f["expected_sha256"],
                "ops": f["ops"],
            }
        )
    visual_doc = {"version": 1, "files": visual_files}
    write_pkg(
        "kipulse_visual.json",
        (json.dumps(visual_doc, separators=(",", ":"), ensure_ascii=True) + "\n").encode("ascii"),
    )

    # 4. Static managed mods/ packs (sourced from verified Phase 1 DLC2_v301/build/pkg_mods/mods/)
    managed_mods: dict[str, list[dict]] = {}
    for folder, expected_count in (("Katana_D3", 9), ("YokaiMorph_V4_N2Port", 22)):
        src_folder = PHASE1_MODS / folder
        dst_folder = mods_dir / folder
        dst_folder.mkdir(parents=True, exist_ok=True)
        files = sorted(p for p in src_folder.iterdir() if p.is_file())
        assert len(files) == expected_count, f"{folder}: expected {expected_count}, got {len(files)}"
        entries = []
        for src in files:
            assert src.name.lower() != RETIRED_BRUTE_LOOSE.lower(), f"Banned retired clip found: {src}"
            data = src.read_bytes()
            (dst_folder / src.name).write_bytes(data)
            sha = sha256_bytes(data)
            entries.append({"file": src.name, "size_bytes": len(data), "sha256": sha})
            packs_meta[f"mods/{folder}/{src.name}"] = {"size_bytes": len(data), "sha256": sha}
        managed_mods[folder] = entries

    total_pkg_bytes = sum(v["size_bytes"] for k, v in packs_meta.items() if k.startswith("pkg/"))
    total_mods_bytes = sum(v["size_bytes"] for k, v in packs_meta.items() if k.startswith("mods/"))

    manifest = {
        "schema_version": "2.0.0",
        "target_game_version": "3.0.1.0",
        "contract": "DLC2_v301/manager_v2/composer/PATCH_FORMAT.md",
        "built_at_utc": datetime.now(timezone.utc).isoformat(),
        "pkg_pack_count": sum(1 for k in packs_meta if k.startswith("pkg/")),
        "pkg_total_bytes": total_pkg_bytes,
        "mods_file_count": sum(1 for k in packs_meta if k.startswith("mods/")),
        "mods_total_bytes": total_mods_bytes,
        "banned_files_excluded": [f"mods/YokaiMorph_V4_N2Port/{RETIRED_BRUTE_LOOSE}"],
        "packs": dict(sorted(packs_meta.items())),
        "managed_mods": managed_mods,
    }
    (out_dir / "pkg_mods_v2_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", type=Path, default=HERE)
    parser.add_argument("--check-repro", action="store_true", help="Build twice and assert 100%% byte identity.")
    args = parser.parse_args()

    m1 = build_patch_bank(args.out_dir)
    if args.check_repro:
        repro_dir = args.out_dir / "_repro_check"
        try:
            m2 = build_patch_bank(repro_dir)
            assert m1["packs"] == m2["packs"], "Reproducibility mismatch in packs!"
            assert m1["managed_mods"] == m2["managed_mods"], "Reproducibility mismatch in managed_mods!"
            print("PASS deterministic double-build: 100% byte-identical across all 44 bank files!")
        finally:
            if repro_dir.exists():
                shutil.rmtree(repro_dir)

    print(
        json.dumps(
            {
                "ok": True,
                "pkg_pack_count": m1["pkg_pack_count"],
                "pkg_total_bytes": m1["pkg_total_bytes"],
                "mods_file_count": m1["mods_file_count"],
                "mods_total_bytes": m1["mods_total_bytes"],
                "total_bank_bytes": m1["pkg_total_bytes"] + m1["mods_total_bytes"],
            },
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
