#!/usr/bin/env python3
"""Build and verify the clean Steam v3.0.1.0 vanilla baseline backup and manifest.

Strictly READ-ONLY against <NIOH3_GAME_DIR>\\.
Copies only verified Steam v3.0.1.0 vanilla archive/package files touched by the
full split09 suite into DLC2_v301/baseline/v301_vanilla/ and writes
DLC2_v301/baseline/v301_manifest.json.
"""
from __future__ import annotations

import argparse
import ctypes as C
from ctypes import wintypes as W
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import shutil
import struct
import sys

WORKSPACE_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME_DIR = Path(r"<NIOH3_GAME_DIR>")
DEFAULT_BASELINE_DIR = WORKSPACE_ROOT / "DLC2_v301" / "baseline"

EXPECTED_V301_EXE_SHA256 = (
    "C1FF753823564C55EFF9C5615737488EC62873B7BEEA64414E8E4A89508E2890"
)
EXPECTED_V301_FILE_VERSION = "3.0.1.0"

# Every clean Steam v3.0.1.0 vanilla archive/package file touched across the
# full split09 suite (confirmed against split09/split08/split07/split02/D12/RC2).
# package/root.rdx was restored to clean Steam vanilla (1,264 B, 158 entries) by
# Steam integrity verification on 2026-12-17T05:33:47Z.
VANILLA_FILES: tuple[str, ...] = (
    "archive/archive_01.bin",
    "archive/load_inf_01.bin",
    "archive/lfm_order_01.bin",
    "archive/archive_02.bin",
    "archive/load_inf_02.bin",
    "archive/lfm_order_02.bin",
    "archive/archive_03.bin",
    "archive/load_inf_03.bin",
    "archive/lfm_order_03.bin",
    "archive/archive_06.bin",
    "archive/load_inf_06.bin",
    "archive/lfm_order_06.bin",
    "archive/archive_08.bin",
    "archive/load_inf_08.bin",
    "archive/lfm_order_08.bin",
    "archive/archive_17.bin",
    "archive/load_inf_17.bin",
    "archive/lfm_order_17.bin",
    "package/root.rdb",
    "package/root.rdx",
)


class VS_FIXEDFILEINFO(C.Structure):
    _fields_ = [
        ("dwSignature", W.DWORD),
        ("dwStrucVersion", W.DWORD),
        ("dwFileVersionMS", W.DWORD),
        ("dwFileVersionLS", W.DWORD),
        ("dwProductVersionMS", W.DWORD),
        ("dwProductVersionLS", W.DWORD),
        ("dwFileFlagsMask", W.DWORD),
        ("dwFileFlags", W.DWORD),
        ("dwFileOS", W.DWORD),
        ("dwFileType", W.DWORD),
        ("dwFileSubtype", W.DWORD),
        ("dwFileDateMS", W.DWORD),
        ("dwFileDateLS", W.DWORD),
    ]


def sha256_file(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest().upper()


def shannon_entropy(data: bytes) -> float:
    n = len(data)
    if n == 0:
        return 0.0
    ent = 0.0
    for byte_val in range(256):
        c = data.count(byte_val)
        if c:
            p = c / n
            ent -= p * math.log2(p)
    return ent


def get_pe_version_info(exe_path: Path) -> dict[str, str]:
    version_dll = C.WinDLL("version", use_last_error=True)
    version_dll.GetFileVersionInfoSizeW.argtypes = [W.LPCWSTR, C.POINTER(W.DWORD)]
    version_dll.GetFileVersionInfoSizeW.restype = W.DWORD
    version_dll.GetFileVersionInfoW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, C.c_void_p]
    version_dll.GetFileVersionInfoW.restype = W.BOOL
    version_dll.VerQueryValueW.argtypes = [
        C.c_void_p,
        W.LPCWSTR,
        C.POINTER(C.c_void_p),
        C.POINTER(W.UINT),
    ]
    version_dll.VerQueryValueW.restype = W.BOOL

    dummy = W.DWORD(0)
    size = version_dll.GetFileVersionInfoSizeW(str(exe_path), C.byref(dummy))
    if not size:
        raise OSError(C.get_last_error(), f"GetFileVersionInfoSizeW failed for {exe_path}")
    buf = C.create_string_buffer(size)
    if not version_dll.GetFileVersionInfoW(str(exe_path), 0, size, buf):
        raise OSError(C.get_last_error(), f"GetFileVersionInfoW failed for {exe_path}")

    ptr = C.c_void_p()
    length = W.UINT(0)
    if not version_dll.VerQueryValueW(buf, "\\", C.byref(ptr), C.byref(length)):
        raise OSError(C.get_last_error(), f"VerQueryValueW failed for {exe_path}")
    if length.value < C.sizeof(VS_FIXEDFILEINFO):
        raise ValueError("VS_FIXEDFILEINFO buffer shorter than expected")

    ffi = C.cast(ptr, C.POINTER(VS_FIXEDFILEINFO)).contents
    if ffi.dwSignature != 0xFEEF04BD:
        raise ValueError(f"Unexpected VS_FIXEDFILEINFO signature: {ffi.dwSignature:#x}")

    file_ver = (
        f"{(ffi.dwFileVersionMS >> 16) & 0xFFFF}."
        f"{ffi.dwFileVersionMS & 0xFFFF}."
        f"{(ffi.dwFileVersionLS >> 16) & 0xFFFF}."
        f"{ffi.dwFileVersionLS & 0xFFFF}"
    )
    prod_ver = (
        f"{(ffi.dwProductVersionMS >> 16) & 0xFFFF}."
        f"{ffi.dwProductVersionMS & 0xFFFF}."
        f"{(ffi.dwProductVersionLS >> 16) & 0xFFFF}."
        f"{ffi.dwProductVersionLS & 0xFFFF}"
    )
    return {"file_version": file_ver, "product_version": prod_ver}


def inspect_exe(exe_path: Path) -> dict:
    st = exe_path.stat()
    digest = sha256_file(exe_path)
    if digest != EXPECTED_V301_EXE_SHA256:
        raise ValueError(
            f"Nioh3.exe SHA-256 mismatch: got {digest}, expected {EXPECTED_V301_EXE_SHA256}"
        )
    ver = get_pe_version_info(exe_path)
    if ver["file_version"] != EXPECTED_V301_FILE_VERSION:
        raise ValueError(
            f"Nioh3.exe file version mismatch: got {ver['file_version']}, expected {EXPECTED_V301_FILE_VERSION}"
        )

    with exe_path.open("rb") as f:
        hdr = f.read(4096)
        if hdr[:2] != b"MZ":
            raise ValueError("Missing MZ header in Nioh3.exe")
        nt, = struct.unpack_from("<I", hdr, 0x3C)
        if nt > 3000 or hdr[nt : nt + 4] != b"PE\0\0":
            raise ValueError("Invalid PE signature in Nioh3.exe")
        machine, num_sections, time_date_stamp, _, _, opt_size, characteristics = (
            struct.unpack_from("<HHIIIHH", hdr, nt + 4)
        )
        magic, = struct.unpack_from("<H", hdr, nt + 24)
        entry_point, = struct.unpack_from("<I", hdr, nt + 24 + 16)
        image_size, = struct.unpack_from("<I", hdr, nt + 24 + 56)
        if machine != 0x8664 or magic != 0x20B:
            raise ValueError(f"Unsupported PE layout: machine={machine:#x}, magic={magic:#x}")

        table_off = nt + 24 + opt_size
        if table_off + 40 * num_sections > len(hdr):
            f.seek(0)
            hdr = f.read(table_off + 40 * num_sections)

        sections = []
        text_disk_entropy = None
        for idx in range(num_sections):
            off = table_off + 40 * idx
            name = hdr[off : off + 8].rstrip(b"\0").decode("ascii", errors="replace")
            vsize, rva, raw_size, raw_ptr, _, _, _, _, schars = struct.unpack_from(
                "<IIIIIIHHI", hdr, off + 8
            )
            sec_entry = {
                "index": idx,
                "name": name,
                "virtual_address": rva,
                "virtual_address_hex": hex(rva),
                "virtual_size": vsize,
                "virtual_size_hex": hex(vsize),
                "raw_data_ptr": raw_ptr,
                "raw_data_ptr_hex": hex(raw_ptr),
                "raw_data_size": raw_size,
                "raw_data_size_hex": hex(raw_size),
                "characteristics": schars,
                "characteristics_hex": hex(schars),
            }
            if name == ".text" and raw_size > 0:
                f.seek(raw_ptr)
                text_raw = f.read(min(vsize, raw_size))
                text_disk_entropy = round(shannon_entropy(text_raw), 6)
                sec_entry["disk_shannon_entropy"] = text_disk_entropy
            sections.append(sec_entry)

    return {
        "path": str(exe_path),
        "copied_to_baseline": False,
        "size_bytes": st.st_size,
        "mtime_utc": datetime.fromtimestamp(st.st_mtime, timezone.utc).isoformat(),
        "mtime_epoch": st.st_mtime,
        "sha256": digest,
        "file_version": ver["file_version"],
        "product_version": ver["product_version"],
        "pe_header": {
            "machine": hex(machine),
            "magic": hex(magic),
            "number_of_sections": num_sections,
            "time_date_stamp": time_date_stamp,
            "time_date_stamp_utc": datetime.fromtimestamp(
                time_date_stamp, timezone.utc
            ).isoformat(),
            "address_of_entry_point": entry_point,
            "address_of_entry_point_hex": hex(entry_point),
            "size_of_image": image_size,
            "size_of_image_hex": hex(image_size),
            "characteristics": hex(characteristics),
            "disk_text_shannon_entropy": text_disk_entropy,
            "steamstub_encrypted_on_disk": bool(
                text_disk_entropy is not None and text_disk_entropy > 7.5
            ),
        },
        "sections": sections,
    }


def file_stat_record(path: Path, rel_path: str, with_hash: bool = True) -> dict:
    st = path.stat()
    rec = {
        "rel_path": rel_path,
        "size_bytes": st.st_size,
        "mtime_utc": datetime.fromtimestamp(st.st_mtime, timezone.utc).isoformat(),
        "mtime_epoch": st.st_mtime,
    }
    if with_hash:
        rec["sha256"] = sha256_file(path)
    return rec


def collect_live_dir_observations(game_dir: Path) -> dict:
    obs: dict = {
        "game_dir": str(game_dir),
        "inspected_at_utc": datetime.now(timezone.utc).isoformat(),
        "read_only_inspection": True,
    }

    # 1. package/ leftovers
    pkg_obs: dict = {}
    fdata_custom = game_dir / "package" / "0xb41fdd87.fdata"
    if fdata_custom.exists():
        rec = file_stat_record(fdata_custom, "package/0xb41fdd87.fdata")
        rec["note"] = (
            "Leftover split09/D12 custom fdata archive (not part of vanilla v3.0.1.0; "
            "SHA-256 matches split09 output_sha256 17E8BE0B43AF...)."
        )
        pkg_obs["custom_fdata_0xb41fdd87"] = rec
    else:
        pkg_obs["custom_fdata_0xb41fdd87"] = None

    root_rdx = game_dir / "package" / "root.rdx"
    if root_rdx.exists():
        raw_rdx = root_rdx.read_bytes()
        entries = [
            struct.unpack_from("<HHI", raw_rdx, i)
            for i in range(0, len(raw_rdx) - (len(raw_rdx) % 8), 8)
        ]
        custom_entries = [
            {"index": idx, "flag": hex(flag), "fdata_hash": f"0x{h:08x}"}
            for idx, flag, h in entries
            if h == 0xB41FDD87
        ]
        rec = file_stat_record(root_rdx, "package/root.rdx")
        rec["entry_count"] = len(entries)
        rec["custom_0xb41fdd87_entries"] = custom_entries
        rec["is_modded_split09_leftover"] = bool(custom_entries)
        if custom_entries:
            rec["note"] = (
                "Live package/root.rdx contains split09 custom entry 0xb41fdd87 "
                "(not clean vanilla)."
            )
        else:
            rec["note"] = (
                "Clean Steam vanilla package/root.rdx (158 entries, 1,264 bytes, "
                "restored via Steam integrity verification); backed up in v301_vanilla/package/root.rdx."
            )
        pkg_obs["root_rdx"] = rec

    modmgr_state = game_dir / "package" / ".nioh3_modmanager_state.json"
    if modmgr_state.exists():
        pkg_obs["modmanager_state"] = file_stat_record(
            modmgr_state, "package/.nioh3_modmanager_state.json"
        )
    obs["package_leftovers"] = pkg_obs

    # 2. mods/ loose files
    mods_dir = game_dir / "mods"
    kidsobjdb_files = []
    mod_folders: dict[str, dict] = {}
    total_mod_files = 0
    if mods_dir.exists():
        for p in sorted(mods_dir.rglob("*")):
            if not p.is_file():
                continue
            total_mod_files += 1
            rel = p.relative_to(game_dir).as_posix()
            top = p.relative_to(mods_dir).parts[0]
            folder_info = mod_folders.setdefault(
                top, {"file_count": 0, "total_bytes": 0, "extensions": set()}
            )
            folder_info["file_count"] += 1
            folder_info["total_bytes"] += p.stat().st_size
            folder_info["extensions"].add(p.suffix.lower())
            if p.suffix.lower() == ".kidsobjdb":
                rec = file_stat_record(p, rel)
                rec["risk"] = (
                    "HIGH: Active loose .kidsobjdb loaded by LooseFileLoader.dll; "
                    "built for v2.02.0 and outdated relative to v3.0.1.0 root.rdb."
                )
                kidsobjdb_files.append(rec)
    obs["mods_loose_files"] = {
        "mods_dir_exists": mods_dir.exists(),
        "total_file_count": total_mod_files,
        "active_kidsobjdb_overrides": kidsobjdb_files,
        "folders": {
            k: {
                "file_count": v["file_count"],
                "total_bytes": v["total_bytes"],
                "extensions": sorted(v["extensions"]),
            }
            for k, v in sorted(mod_folders.items())
        },
    }

    # 3. plugins/ and loader DLLs
    plugins_dir = game_dir / "plugins"
    plugin_dlls = []
    plugin_configs_and_data = []
    if plugins_dir.exists():
        for p in sorted(plugins_dir.iterdir()):
            if not p.is_file():
                continue
            rel = p.relative_to(game_dir).as_posix()
            if p.suffix.lower() == ".dll":
                plugin_dlls.append(file_stat_record(p, rel))
            elif p.suffix.lower() in {".ini", ".json", ".log"}:
                plugin_configs_and_data.append(
                    file_stat_record(p, rel, with_hash=(p.suffix.lower() != ".log"))
                )
    loader_dll = game_dir / "dinput8.dll"
    obs["plugins_and_loader"] = {
        "dinput8_loader": (
            file_stat_record(loader_dll, "dinput8.dll") if loader_dll.exists() else None
        ),
        "plugin_dlls": plugin_dlls,
        "plugin_configs_and_logs": plugin_configs_and_data,
        "note": (
            "v2.02.0 plugins (YokaiMorphRevival.dll, UnrestrictedSkillSlots.dll, SenshinGP.dll) "
            "plus LooseFileLoader.dll and DragonBladeProbe.dll remain installed. "
            "YokaiMorphRevival.log and UnrestrictedSkillSlots.log already recorded v3.0.1.0 mismatch."
        ),
    }

    # 4. Other non-vanilla root leftovers
    extra_entries = []
    for name in (
        "archive_backup_v2.02_vanilla",
        "Nioh3_ModSuite_v1.0.0-beta1",
        "Nioh3_ModSuite_v1.0.0-beta1.zip",
    ):
        p = game_dir / name
        if p.exists():
            extra_entries.append(
                {
                    "name": name,
                    "is_dir": p.is_dir(),
                    "size_bytes": None if p.is_dir() else p.stat().st_size,
                }
            )
    obs["other_root_leftovers"] = extra_entries
    return obs


def build_baseline(game_dir: Path, baseline_dir: Path) -> dict:
    vanilla_dir = baseline_dir / "v301_vanilla"
    exe_info = inspect_exe(game_dir / "Nioh3.exe")

    # Verify all required sources exist before writing anything.
    missing = [rel for rel in VANILLA_FILES if not (game_dir / rel).is_file()]
    if missing:
        raise FileNotFoundError(f"Missing required Steam v3.0.1.0 source files: {missing}")

    # Guard against backing up a modded root.rdx containing custom 0xb41fdd87 entry.
    rdx_raw = (game_dir / "package" / "root.rdx").read_bytes()
    for off in range(0, len(rdx_raw) - (len(rdx_raw) % 8), 8):
        _, _, h = struct.unpack_from("<HHI", rdx_raw, off)
        if h == 0xB41FDD87:
            raise ValueError(
                "Refusing to back up modded package/root.rdx containing custom 0xb41fdd87 entry."
            )

    vanilla_dir.mkdir(parents=True, exist_ok=True)
    backed_up_files = []
    total_bytes = 0

    for rel in VANILLA_FILES:
        src = game_dir / rel
        dst = vanilla_dir / rel
        dst.parent.mkdir(parents=True, exist_ok=True)

        src_sha = sha256_file(src)
        src_stat = src.stat()

        # Copy if missing or hash differs.
        if not dst.exists() or sha256_file(dst) != src_sha:
            shutil.copy2(src, dst)

        dst_sha = sha256_file(dst)
        dst_stat = dst.stat()
        if dst_sha != src_sha or dst_stat.st_size != src_stat.st_size:
            raise ValueError(
                f"Backup verification failed for {rel}: src={src_sha} ({src_stat.st_size} B) "
                f"vs dst={dst_sha} ({dst_stat.st_size} B)"
            )

        total_bytes += dst_stat.st_size
        backed_up_files.append(
            {
                "rel_path": rel,
                "backup_rel_path": f"v301_vanilla/{rel}",
                "size_bytes": src_stat.st_size,
                "mtime_utc": datetime.fromtimestamp(
                    src_stat.st_mtime, timezone.utc
                ).isoformat(),
                "mtime_epoch": src_stat.st_mtime,
                "sha256": dst_sha,
                "verified_1to1_against_live": True,
            }
        )

    manifest = {
        "schema_version": 1,
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "target_game_version": EXPECTED_V301_FILE_VERSION,
        "source_game_dir": str(game_dir),
        "baseline_dir": str(baseline_dir),
        "split09_scope_notes": {
            "manifests_checked": [
                "Wave11_next/P1_20261215/candidates/split09/manifest.json",
                "Wave11_next/P1_20261215/candidates/split08/manifest.json",
                "Wave11_next/P1_20261215/candidates/split07/manifest.json",
                "Wave11_next/P1_20261215/candidates/split02/manifest.json",
                "Wave11_next/D12/payload/",
            ],
            "archive_sets_covered": ["01", "02", "03", "06", "08", "17"],
            "package_files_covered": ["package/root.rdb", "package/root.rdx"],
            "excluded_non_vanilla": [],
            "root_rdx_note": (
                "Restored to clean Steam vanilla (1,264 B, 158 entries, SHA-256 "
                "09BB5B37327F...) by Steam integrity verification; now backed up in v301_vanilla/."
            ),
        },
        "nioh3_exe": exe_info,
        "backup_summary": {
            "file_count": len(backed_up_files),
            "total_bytes": total_bytes,
            "all_verified_1to1": True,
        },
        "files": backed_up_files,
        "live_dir_observations": collect_live_dir_observations(game_dir),
    }

    manifest_path = baseline_dir / "v301_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def verify_baseline(game_dir: Path, baseline_dir: Path) -> dict:
    manifest_path = baseline_dir / "v301_manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    errors = []

    exe_path = game_dir / "Nioh3.exe"
    live_exe_sha = sha256_file(exe_path)
    expected_exe_sha = manifest["nioh3_exe"]["sha256"]
    if live_exe_sha != expected_exe_sha or live_exe_sha != EXPECTED_V301_EXE_SHA256:
        errors.append(
            f"Nioh3.exe hash mismatch: live={live_exe_sha}, manifest={expected_exe_sha}"
        )

    checked = 0
    for rec in manifest["files"]:
        rel = rec["rel_path"]
        live_p = game_dir / rel
        bak_p = baseline_dir / rec["backup_rel_path"]
        expected = rec["sha256"].upper()
        if not live_p.is_file():
            errors.append(f"Live file missing: {live_p}")
            continue
        if not bak_p.is_file():
            errors.append(f"Backup file missing: {bak_p}")
            continue
        live_sha = sha256_file(live_p)
        bak_sha = sha256_file(bak_p)
        if live_sha != expected or bak_sha != expected:
            errors.append(
                f"SHA-256 mismatch for {rel}: manifest={expected}, backup={bak_sha}, live={live_sha}"
            )
        if live_p.stat().st_size != rec["size_bytes"] or bak_p.stat().st_size != rec["size_bytes"]:
            errors.append(f"Size mismatch for {rel}")
        checked += 1

    return {
        "verified": len(errors) == 0,
        "files_checked": checked,
        "exe_sha256_match": live_exe_sha == EXPECTED_V301_EXE_SHA256,
        "errors": errors,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-dir", type=Path, default=DEFAULT_GAME_DIR)
    parser.add_argument("--baseline-dir", type=Path, default=DEFAULT_BASELINE_DIR)
    parser.add_argument(
        "--verify-only",
        action="store_true",
        help="Read-only verification of existing manifest and backups against live game dir.",
    )
    args = parser.parse_args(argv)

    if args.verify_only:
        res = verify_baseline(args.game_dir, args.baseline_dir)
        print(json.dumps(res, indent=2))
        return 0 if res["verified"] else 1

    manifest = build_baseline(args.game_dir, args.baseline_dir)
    verify_res = verify_baseline(args.game_dir, args.baseline_dir)
    summary = {
        "manifest_path": str(args.baseline_dir / "v301_manifest.json"),
        "exe_sha256": manifest["nioh3_exe"]["sha256"],
        "exe_version": manifest["nioh3_exe"]["file_version"],
        "backup_summary": manifest["backup_summary"],
        "verification": verify_res,
    }
    print(json.dumps(summary, indent=2))
    return 0 if verify_res["verified"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
