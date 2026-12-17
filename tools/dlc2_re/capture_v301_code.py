#!/usr/bin/env python3
"""Read-only runtime code section capture for Nioh 3 Steam v3.0.1.0 (DLC2).

Safety invariants:
- Strictly READ-ONLY against Nioh3.exe process memory via
  OpenProcess(0x0410, False, pid) = PROCESS_VM_READ | PROCESS_QUERY_INFORMATION.
- Zero writes to <NIOH3_GAME_DIR>\\ or any save file.
- Zero native game function calls, zero DLL injection, zero thread creation.
"""
from __future__ import annotations

import argparse
import ctypes as C
from ctypes import wintypes as W
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import re
import struct
import sys

WORKSPACE_ROOT = Path(__file__).resolve().parents[2]
DLC2_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_GAME_EXE = Path(r"<NIOH3_GAME_DIR>\Nioh3.exe")
DEFAULT_OUT_DIR = DLC2_ROOT / "runtime_code"

EXPECTED_V301_EXE_SHA256 = (
    "C1FF753823564C55EFF9C5615737488EC62873B7BEEA64414E8E4A89508E2890"
)
EXPECTED_V301_FILE_VERSION = "3.0.1.0"

# Strictly read-only process access rights:
# PROCESS_VM_READ (0x0010) | PROCESS_QUERY_INFORMATION (0x0400) = 0x0410
PROCESS_READ_ONLY_ACCESS = 0x0410
TH32CS_SNAPPROCESS = 0x00000002
LIST_MODULES_64BIT = 0x02
INVALID_HANDLE_VALUE = C.c_void_p(-1).value
CHUNK_BYTES = 4 * 1024 * 1024  # 4 MiB bounded read chunks

# Generous but bounded per-section safety caps (bytes) for v3.0.1.0
SECTION_LIMITS = {
    ".text": 128 * 1024 * 1024,
    ".rdata": 32 * 1024 * 1024,
    ".pdata": 16 * 1024 * 1024,
    ".data": 32 * 1024 * 1024,
}

# Unpacked x86-64 .text Shannon entropy bounds (disk SteamStub-packed is ~7.999997)
MIN_UNPACKED_TEXT_ENTROPY = 1.0
MAX_UNPACKED_TEXT_ENTROPY = 7.0

# Optional purely informational call-site probe (never fatal on mismatch)
INFO_GET_ITEM_DATA_CALL_RE = re.compile(
    rb"\xE8....\x45\x33\xC0\x48\x85\xC0\x74.\x48\x8B\x87",
    re.DOTALL,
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


class PROCESSENTRY32W(C.Structure):
    _fields_ = [
        ("dwSize", W.DWORD),
        ("cntUsage", W.DWORD),
        ("th32ProcessID", W.DWORD),
        ("th32DefaultHeapID", C.c_size_t),
        ("th32ModuleID", W.DWORD),
        ("cntThreads", W.DWORD),
        ("th32ParentProcessID", W.DWORD),
        ("pcPriClassBase", W.LONG),
        ("dwFlags", W.DWORD),
        ("szExeFile", W.WCHAR * 260),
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


def get_file_version(exe_path: Path) -> str:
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
        raise OSError(C.get_last_error(), f"Cannot query version info for {exe_path}")
    buf = C.create_string_buffer(size)
    if not version_dll.GetFileVersionInfoW(str(exe_path), 0, size, buf):
        raise OSError(C.get_last_error(), f"Cannot read version info for {exe_path}")
    ptr = C.c_void_p()
    length = W.UINT(0)
    if not version_dll.VerQueryValueW(buf, "\\", C.byref(ptr), C.byref(length)):
        raise OSError(C.get_last_error(), f"Cannot parse version info for {exe_path}")
    ffi = C.cast(ptr, C.POINTER(VS_FIXEDFILEINFO)).contents
    if ffi.dwSignature != 0xFEEF04BD:
        raise ValueError(f"Unexpected VS_FIXEDFILEINFO signature {ffi.dwSignature:#x}")
    return (
        f"{(ffi.dwFileVersionMS >> 16) & 0xFFFF}."
        f"{ffi.dwFileVersionMS & 0xFFFF}."
        f"{(ffi.dwFileVersionLS >> 16) & 0xFFFF}."
        f"{ffi.dwFileVersionLS & 0xFFFF}"
    )


def parse_pe_header(header: bytes) -> dict:
    if len(header) < 0x40 or header[:2] != b"MZ":
        raise ValueError("Missing executable MZ DOS header")
    nt, = struct.unpack_from("<I", header, 0x3C)
    if nt > 3000 or nt + 24 + 60 > len(header) or header[nt : nt + 4] != b"PE\0\0":
        raise ValueError("Invalid PE header")
    machine, count = struct.unpack_from("<HH", header, nt + 4)
    optional_size, = struct.unpack_from("<H", header, nt + 20)
    magic, = struct.unpack_from("<H", header, nt + 24)
    entry_point, = struct.unpack_from("<I", header, nt + 24 + 16)
    image_size, = struct.unpack_from("<I", header, nt + 24 + 56)
    table = nt + 24 + optional_size
    if machine != 0x8664 or magic != 0x20B or not 1 <= count <= 96 or table + 40 * count > len(header):
        raise ValueError("Unsupported PE64 executable layout")

    sections: dict[str, dict] = {}
    section_list = []
    for index in range(count):
        offset = table + 40 * index
        name = header[offset : offset + 8].rstrip(b"\0").decode("ascii", errors="replace")
        vsize, rva, raw_size, raw_ptr, _, _, _, _, chars = struct.unpack_from(
            "<IIIIIIHHI", header, offset + 8
        )
        entry = {
            "index": index,
            "name": name,
            "rva": rva,
            "rva_hex": hex(rva),
            "virtual_size": vsize,
            "virtual_size_hex": hex(vsize),
            "raw_data_ptr": raw_ptr,
            "raw_data_size": raw_size,
            "characteristics": hex(chars),
        }
        sections[name] = entry
        section_list.append(entry)

    return {
        "machine": hex(machine),
        "magic": hex(magic),
        "section_count": count,
        "entry_point": entry_point,
        "entry_point_hex": hex(entry_point),
        "image_size": image_size,
        "image_size_hex": hex(image_size),
        "sections": sections,
        "section_list": section_list,
    }


def verify_disk_exe(game_exe: Path) -> dict:
    if not game_exe.is_file():
        raise FileNotFoundError(f"Game executable not found: {game_exe}")
    digest = sha256_file(game_exe)
    if digest != EXPECTED_V301_EXE_SHA256:
        raise ValueError(
            f"Disk Nioh3.exe SHA-256 mismatch: got {digest}, "
            f"expected v3.0.1.0 ({EXPECTED_V301_EXE_SHA256})"
        )
    file_version = get_file_version(game_exe)
    if file_version != EXPECTED_V301_FILE_VERSION:
        raise ValueError(
            f"Disk Nioh3.exe file version mismatch: got {file_version}, "
            f"expected {EXPECTED_V301_FILE_VERSION}"
        )
    with game_exe.open("rb") as f:
        header = f.read(4096)
        pe = parse_pe_header(header)
        text_sec = pe["sections"].get(".text")
        disk_text_entropy = None
        if text_sec and text_sec["raw_data_size"] > 0:
            f.seek(text_sec["raw_data_ptr"])
            raw_text = f.read(min(text_sec["virtual_size"], text_sec["raw_data_size"]))
            disk_text_entropy = round(shannon_entropy(raw_text), 6)
    return {
        "path": str(game_exe),
        "size_bytes": game_exe.stat().st_size,
        "sha256": digest,
        "file_version": file_version,
        "image_size": pe["image_size"],
        "image_size_hex": pe["image_size_hex"],
        "disk_text_shannon_entropy": disk_text_entropy,
        "sections": pe["section_list"],
        "sections_by_name": pe["sections"],
    }


def _bind_win32():
    kernel = C.WinDLL("kernel32", use_last_error=True)
    psapi = C.WinDLL("psapi", use_last_error=True)

    kernel.CreateToolhelp32Snapshot.argtypes = [W.DWORD, W.DWORD]
    kernel.CreateToolhelp32Snapshot.restype = W.HANDLE
    kernel.Process32FirstW.argtypes = [W.HANDLE, C.POINTER(PROCESSENTRY32W)]
    kernel.Process32FirstW.restype = W.BOOL
    kernel.Process32NextW.argtypes = [W.HANDLE, C.POINTER(PROCESSENTRY32W)]
    kernel.Process32NextW.restype = W.BOOL

    kernel.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
    kernel.OpenProcess.restype = W.HANDLE
    kernel.CloseHandle.argtypes = [W.HANDLE]
    kernel.CloseHandle.restype = W.BOOL
    kernel.ReadProcessMemory.argtypes = [
        W.HANDLE,
        C.c_void_p,
        C.c_void_p,
        C.c_size_t,
        C.POINTER(C.c_size_t),
    ]
    kernel.ReadProcessMemory.restype = W.BOOL

    psapi.GetModuleFileNameExW.argtypes = [W.HANDLE, W.HMODULE, W.LPWSTR, W.DWORD]
    psapi.GetModuleFileNameExW.restype = W.DWORD
    psapi.EnumProcessModulesEx.argtypes = [
        W.HANDLE,
        C.POINTER(W.HMODULE),
        W.DWORD,
        C.POINTER(W.DWORD),
        W.DWORD,
    ]
    psapi.EnumProcessModulesEx.restype = W.BOOL
    return kernel, psapi


def find_nioh3_processes(game_exe: Path) -> list[dict]:
    """Read-only process enumeration via CreateToolhelp32Snapshot."""
    kernel, psapi = _bind_win32()
    snap = kernel.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    if not snap or snap == INVALID_HANDLE_VALUE:
        raise OSError(C.get_last_error(), "CreateToolhelp32Snapshot failed")

    matches: list[dict] = []
    target_name = game_exe.name.lower()
    target_resolved = game_exe.resolve()
    try:
        entry = PROCESSENTRY32W()
        entry.dwSize = C.sizeof(PROCESSENTRY32W)
        ok = kernel.Process32FirstW(snap, C.byref(entry))
        while ok:
            if entry.szExeFile.lower() == target_name:
                pid = int(entry.th32ProcessID)
                proc_info = {
                    "pid": pid,
                    "exe_name": entry.szExeFile,
                    "path": None,
                    "matches_game_exe": False,
                    "access_error": None,
                }
                handle = kernel.OpenProcess(PROCESS_READ_ONLY_ACCESS, False, pid)
                if handle:
                    try:
                        buf = C.create_unicode_buffer(32768)
                        if psapi.GetModuleFileNameExW(handle, None, buf, len(buf)):
                            proc_info["path"] = buf.value
                            proc_info["matches_game_exe"] = (
                                Path(buf.value).resolve() == target_resolved
                            )
                        else:
                            proc_info["access_error"] = C.get_last_error()
                    finally:
                        kernel.CloseHandle(handle)
                else:
                    proc_info["access_error"] = C.get_last_error()
                matches.append(proc_info)
            ok = kernel.Process32NextW(snap, C.byref(entry))
    finally:
        kernel.CloseHandle(snap)
    return matches


def inspect_active_mods(game_dir: Path) -> dict:
    """Read-only check for active loose .kidsobjdb and leftover v2.02 mod files."""
    warnings: list[str] = []
    kidsobjdb_files: list[dict] = []
    mods_dir = game_dir / "mods"
    if mods_dir.exists():
        for p in sorted(mods_dir.rglob("*.kidsobjdb")):
            if p.is_file():
                rel = p.relative_to(game_dir).as_posix()
                kidsobjdb_files.append({"rel_path": rel, "size_bytes": p.stat().st_size})
                warnings.append(
                    f"ACTIVE LOOSE KIDSOBJDB: {rel} ({p.stat().st_size} bytes) -- "
                    "LooseFileLoader will override v3.0.1.0 DBs on launch; consider "
                    "temporarily moving mods/ or disabling LooseFileLoader before capturing."
                )

    loader_present = (game_dir / "dinput8.dll").is_file() and (
        game_dir / "plugins" / "LooseFileLoader.dll"
    ).is_file()
    if loader_present and kidsobjdb_files:
        warnings.append(
            "dinput8.dll + plugins/LooseFileLoader.dll are active alongside loose .kidsobjdb overrides."
        )

    leftover_fdata = game_dir / "package" / "0xb41fdd87.fdata"
    if leftover_fdata.is_file():
        warnings.append(
            f"Leftover custom fdata present: package/0xb41fdd87.fdata ({leftover_fdata.stat().st_size} bytes)."
        )

    root_rdx = game_dir / "package" / "root.rdx"
    root_rdx_has_custom = False
    if root_rdx.is_file():
        raw_rdx = root_rdx.read_bytes()
        for off in range(0, len(raw_rdx) - (len(raw_rdx) % 8), 8):
            _, _, h = struct.unpack_from("<HHI", raw_rdx, off)
            if h == 0xB41FDD87:
                root_rdx_has_custom = True
                break
        if root_rdx_has_custom:
            warnings.append(
                "package/root.rdx still contains split09 custom entry 0xb41fdd87 "
                "(Steam did not overwrite root.rdx during DLC2 update)."
            )

    old_plugins = []
    plugins_dir = game_dir / "plugins"
    for name in (
        "YokaiMorphRevival.dll",
        "UnrestrictedSkillSlots.dll",
        "SenshinGP.dll",
        "DragonBladeProbe.dll",
    ):
        if (plugins_dir / name).is_file():
            old_plugins.append(f"plugins/{name}")
    if old_plugins:
        warnings.append(
            f"Pre-DLC2 plugin DLLs present ({', '.join(old_plugins)}); "
            "version-gated plugins refuse to hook on v3.0.1.0, but check logs if launch fails."
        )

    return {
        "game_dir": str(game_dir),
        "loose_loader_active": loader_present,
        "active_kidsobjdb_files": kidsobjdb_files,
        "custom_fdata_0xb41fdd87_present": leftover_fdata.is_file(),
        "root_rdx_has_custom_entry": root_rdx_has_custom,
        "pre_dlc2_plugins_present": old_plugins,
        "warning_count": len(warnings),
        "warnings": warnings,
    }


def check_output_readiness(out_dir: Path, requested_sections: tuple[str, ...]) -> dict:
    """Inspect output directory readiness without creating or modifying anything."""
    exists = out_dir.exists()
    nearest = out_dir
    while not nearest.exists() and nearest != nearest.parent:
        nearest = nearest.parent
    writable_parent = nearest.is_dir() and os.access(nearest, os.W_OK)
    existing_files = []
    if exists and out_dir.is_dir():
        for name in [s.lstrip(".") + ".bin" for s in requested_sections] + ["capture.json"]:
            if (out_dir / name).exists():
                existing_files.append(name)
    return {
        "output_dir": str(out_dir),
        "exists": exists,
        "nearest_existing_parent": str(nearest),
        "parent_writable": writable_parent,
        "existing_capture_files": existing_files,
    }


def resolve_output_dir(base_out: Path, snapshot: str | None) -> Path:
    if snapshot is None:
        return base_out
    if re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,63}", snapshot) is None:
        raise ValueError("Snapshot name must match [a-z0-9][a-z0-9_-]{0,63}")
    return base_out / snapshot


def run_dry_run(
    game_exe: Path,
    out_dir: Path,
    include_data: bool,
    check_mods: bool,
) -> dict:
    requested = (".text", ".rdata", ".pdata") + ((".data",) if include_data else ())
    disk_info = verify_disk_exe(game_exe)
    missing_sections = [s for s in requested if s not in disk_info["sections_by_name"]]
    if missing_sections:
        raise ValueError(f"Requested PE sections missing on disk: {missing_sections}")

    readiness = check_output_readiness(out_dir, requested)
    if not readiness["parent_writable"]:
        raise OSError(f"Output parent directory is not writable: {readiness['nearest_existing_parent']}")

    processes = find_nioh3_processes(game_exe)
    report: dict = {
        "mode": "dry_run",
        "ready_for_capture": True,
        "read_only": True,
        "writes_performed": 0,
        "open_process_access": f"{PROCESS_READ_ONLY_ACCESS:#06x} (PROCESS_VM_READ | PROCESS_QUERY_INFORMATION)",
        "requested_sections": list(requested),
        "disk_exe": {k: v for k, v in disk_info.items() if k != "sections_by_name"},
        "output_readiness": readiness,
        "nioh3_processes_detected": processes,
    }
    if check_mods:
        report["mod_check"] = inspect_active_mods(game_exe.parent)
    return report


def capture_live(
    game_exe: Path,
    out_dir: Path,
    pid: int | None,
    include_data: bool,
    check_mods: bool,
    force: bool,
) -> dict:
    requested = (".text", ".rdata", ".pdata") + ((".data",) if include_data else ())
    disk_info = verify_disk_exe(game_exe)
    mod_report = inspect_active_mods(game_exe.parent) if check_mods else None

    if pid is None:
        procs = find_nioh3_processes(game_exe)
        matched = [p for p in procs if p["matches_game_exe"]]
        if len(matched) == 1:
            pid = matched[0]["pid"]
        elif len(matched) > 1:
            pids = [p["pid"] for p in matched]
            raise ValueError(
                f"Multiple matching Nioh3.exe processes found ({pids}); specify --pid explicitly."
            )
        else:
            if procs:
                raise OSError(
                    f"Found Nioh3.exe process(es) {procs}, but none could be verified against "
                    f"{game_exe} with read-only access (try matching privilege level or pass --pid)."
                )
            raise ValueError(
                f"No running Nioh3.exe process found matching {game_exe}. "
                "Launch the game to the title/main screen first, or pass --dry-run."
            )

    kernel, psapi = _bind_win32()
    # Strictly READ-ONLY: PROCESS_VM_READ (0x0010) | PROCESS_QUERY_INFORMATION (0x0400)
    handle = kernel.OpenProcess(PROCESS_READ_ONLY_ACCESS, False, pid)
    if not handle:
        raise OSError(
            C.get_last_error(),
            f"Cannot open PID {pid} with read-only access 0x0410 (PROCESS_VM_READ | PROCESS_QUERY_INFORMATION)",
        )

    try:
        filename = C.create_unicode_buffer(32768)
        if (
            not psapi.GetModuleFileNameExW(handle, None, filename, len(filename))
            or Path(filename.value).resolve() != game_exe.resolve()
        ):
            raise ValueError(
                f"PID {pid} ({filename.value!r}) is not the inspected {game_exe}"
            )

        modules = (W.HMODULE * 1024)()
        needed = W.DWORD(0)
        if not psapi.EnumProcessModulesEx(
            handle, modules, C.sizeof(modules), C.byref(needed), LIST_MODULES_64BIT
        ):
            raise OSError(C.get_last_error(), "Cannot enumerate 64-bit modules in Nioh3.exe")
        if not needed.value or needed.value > C.sizeof(modules):
            raise ValueError(f"Unexpected module enumeration size: {needed.value}")

        # Confirm modules[0] is Nioh3.exe itself
        mod0_name = C.create_unicode_buffer(32768)
        if (
            not psapi.GetModuleFileNameExW(handle, modules[0], mod0_name, len(mod0_name))
            or Path(mod0_name.value).resolve() != game_exe.resolve()
        ):
            raise ValueError(
                f"Primary module[0] ({mod0_name.value!r}) does not match {game_exe}"
            )
        base = int(modules[0])

        def read_exact(address: int, length: int) -> bytes:
            if not (0x10000 <= address < 0x7FFFFFFFFFFF) or not (0 < length <= 128 * 1024 * 1024):
                raise ValueError(
                    f"Read exceeds bounded address/length budget: addr={hex(address)}, len={length}"
                )
            chunks: list[bytes] = []
            remaining = length
            cur = address
            while remaining > 0:
                step = min(remaining, CHUNK_BYTES)
                buf = C.create_string_buffer(step)
                nread = C.c_size_t(0)
                ok = kernel.ReadProcessMemory(
                    handle, C.c_void_p(cur), buf, step, C.byref(nread)
                )
                if not ok or nread.value != step:
                    raise OSError(
                        C.get_last_error(),
                        f"Incomplete read-only memory read at {hex(cur)} (wanted {step}, got {nread.value})",
                    )
                chunks.append(buf.raw)
                cur += step
                remaining -= step
            return b"".join(chunks)

        def read_rva(rva: int, length: int) -> bytes:
            if not (0 <= rva < 0x20000000):
                raise ValueError(f"RVA exceeds executable budget: {hex(rva)}")
            return read_exact(base + rva, length)

        header = read_rva(0, 4096)
        mem_pe = parse_pe_header(header)
        image_size = mem_pe["image_size"]

        captured_sections: list[tuple[str, dict, bytes]] = []
        for sec_name in requested:
            sec = mem_pe["sections"].get(sec_name)
            if sec is None:
                raise ValueError(f"Requested section {sec_name} not found in live PE header")
            rva = sec["rva"]
            vsize = sec["virtual_size"]
            if vsize <= 0 or rva > image_size or vsize > image_size - rva:
                raise ValueError(
                    f"Section {sec_name} lies outside image: rva={hex(rva)}, vsize={hex(vsize)}, image_size={hex(image_size)}"
                )
            cap = SECTION_LIMITS[sec_name]
            if vsize > cap:
                raise ValueError(
                    f"Section {sec_name} virtual size {vsize} exceeds capture cap {cap}"
                )
            data = read_rva(rva, vsize)
            if len(data) != vsize:
                raise ValueError(
                    f"Section {sec_name} captured length {len(data)} != PE virtual_size {vsize}"
                )
            captured_sections.append((sec_name, sec, data))

        # Validate that .text is genuinely unpacked in memory (not SteamStub ciphertext, not zero-filled)
        text_sec, text_data = next(
            (sec, data) for name, sec, data in captured_sections if name == ".text"
        )
        text_entropy = shannon_entropy(text_data)
        if not (MIN_UNPACKED_TEXT_ENTROPY < text_entropy < MAX_UNPACKED_TEXT_ENTROPY):
            raise ValueError(
                f"Captured .text failed unpacked validation: Shannon entropy={text_entropy:.6f} "
                f"(expected {MIN_UNPACKED_TEXT_ENTROPY} < H < {MAX_UNPACKED_TEXT_ENTROPY}; "
                "Wait until the game reaches the title screen so SteamStub finishes unpacking)."
            )

        # Purely informational probe (NEVER fatal if pattern moved/changed in DLC2)
        probe_targets = []
        for m in INFO_GET_ITEM_DATA_CALL_RE.finditer(text_data):
            pos = m.start()
            disp, = struct.unpack_from("<i", text_data, pos + 1)
            probe_targets.append(
                {
                    "call_site_rva": hex(text_sec["rva"] + pos),
                    "target_rva": hex(text_sec["rva"] + pos + 5 + disp),
                }
            )

        out_dir.mkdir(parents=True, exist_ok=True)
        section_records = []
        for sec_name, sec, data in captured_sections:
            fname = sec_name.lstrip(".") + ".bin"
            dst = out_dir / fname
            digest = hashlib.sha256(data).hexdigest().upper()
            if dst.exists() and not force:
                if sha256_file(dst) != digest:
                    raise ValueError(
                        f"Existing {dst} differs; pass --force or --snapshot <name> to preserve it."
                    )
            else:
                dst.write_bytes(data)

            disk_sec = disk_info["sections_by_name"].get(sec_name)
            section_records.append(
                {
                    "name": sec_name,
                    "file": fname,
                    "rva": sec["rva"],
                    "rva_hex": hex(sec["rva"]),
                    "virtual_size": sec["virtual_size"],
                    "virtual_size_hex": hex(sec["virtual_size"]),
                    "bytes": len(data),
                    "sha256": digest,
                    "shannon_entropy": round(
                        text_entropy if sec_name == ".text" else shannon_entropy(data), 6
                    ),
                    "matches_disk_pe_rva_and_vsize": bool(
                        disk_sec
                        and disk_sec["rva"] == sec["rva"]
                        and disk_sec["virtual_size"] == sec["virtual_size"]
                    ),
                }
            )

        report: dict = {
            "captured_at_utc": datetime.now(timezone.utc).isoformat(),
            "process_id": pid,
            "read_only": True,
            "open_process_access": f"{PROCESS_READ_ONLY_ACCESS:#06x} (PROCESS_VM_READ | PROCESS_QUERY_INFORMATION)",
            "writes_to_game_or_save": False,
            "native_game_function_calls": 0,
            "game_exe": str(game_exe),
            "exe_sha256": disk_info["sha256"],
            "exe_file_version": disk_info["file_version"],
            "module_base": hex(base),
            "image_size": image_size,
            "image_size_hex": hex(image_size),
            "text_shannon_entropy": round(text_entropy, 6),
            "unpacked_verified": True,
            "sections": section_records,
            "informational_probes": {
                "get_item_data_call_pattern_matches": len(probe_targets),
                "get_item_data_call_targets": probe_targets[:8],
                "note": "Informational only; never fatal on v3.0.1.0.",
            },
            "note": (
                "Captured live executable sections for offline analysis only. "
                "Runtime loader/overlay hooks may appear in memory; not a clean disk EXE."
            ),
        }
        if mod_report is not None:
            report["mod_check"] = mod_report

        (out_dir / "capture.json").write_text(
            json.dumps(report, indent=2) + "\n", encoding="utf-8"
        )
        return report
    finally:
        kernel.CloseHandle(handle)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--pid",
        type=int,
        default=None,
        help="Target Nioh3.exe PID (if omitted, auto-discovers running Nioh3.exe via Win32 Toolhelp snapshot).",
    )
    parser.add_argument(
        "--game-exe",
        type=Path,
        default=DEFAULT_GAME_EXE,
        help=f"Path to Nioh3.exe (default: {DEFAULT_GAME_EXE}).",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=DEFAULT_OUT_DIR,
        help=f"Output directory (default: {DEFAULT_OUT_DIR}).",
    )
    parser.add_argument(
        "--snapshot",
        default=None,
        help="Optional subdirectory name under --out to preserve a separate capture.",
    )
    parser.add_argument(
        "--include-data",
        action="store_true",
        help="Also dump .data -> data.bin alongside .text, .rdata, .pdata.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Verify disk Nioh3.exe SHA-256, PE sections, and output readiness without requiring game running or writing files.",
    )
    parser.add_argument(
        "--check-mods",
        action="store_true",
        help="Warn about active loose .kidsobjdb files in mods/ and pre-DLC2 leftovers before launching.",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Allow overwriting differing existing .bin files in --out.",
    )
    args = parser.parse_args(argv)

    try:
        out_dir = resolve_output_dir(args.out, args.snapshot)
        if args.dry_run:
            report = run_dry_run(args.game_exe, out_dir, args.include_data, args.check_mods)
        else:
            report = capture_live(
                args.game_exe,
                out_dir,
                args.pid,
                args.include_data,
                args.check_mods,
                args.force,
            )
    except (OSError, ValueError) as exc:
        print(f"Capture stopped: {exc}", file=sys.stderr)
        return 1

    if "mod_check" in report and report["mod_check"]["warnings"]:
        for warn in report["mod_check"]["warnings"]:
            print(f"[WARNING] {warn}", file=sys.stderr)

    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
