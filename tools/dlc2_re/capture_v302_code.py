#!/usr/bin/env python3
"""Read-only runtime code section capture for Nioh 3 Steam v3.0.2.0.

Launches Nioh3.exe via Steam if not already running, waits for SteamStub to
unpack .text (Shannon entropy < 7.0), captures .text/.rdata/.pdata/.data
read-only via OpenProcess(0x0410), and cleanly terminates Nioh3.exe if it
launched it. Never writes to the game directory.
"""
from __future__ import annotations

import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import time

GAME_EXE = Path(r"<NIOH3_GAME_DIR>\Nioh3.exe")
OUT_DIR = Path(__file__).resolve().parents[1] / "runtime_code_v302"


def find_pid() -> int | None:
    out = subprocess.run(
        ["tasklist", "/FI", "IMAGENAME eq Nioh3.exe", "/FO", "CSV", "/NH"],
        capture_output=True,
        text=True,
    ).stdout
    for line in out.splitlines():
        if "Nioh3.exe" in line:
            parts = [p.strip('"') for p in line.split(",")]
            if len(parts) >= 2 and parts[1].isdigit():
                return int(parts[1])
    return None


def entropy(b: bytes) -> float:
    n = len(b)
    if not n:
        return 0.0
    e = 0.0
    for v in range(256):
        c = b.count(v)
        if c:
            p = c / n
            e -= p * math.log2(p)
    return e


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    launched = False
    pid = find_pid()
    if pid is None:
        os.startfile("steam://rungameid/3681010")
        launched = True
        print("Launched steam://rungameid/3681010, waiting for Nioh3.exe...", flush=True)
        t0 = time.time()
        while time.time() - t0 < 60:
            pid = find_pid()
            if pid:
                break
            time.sleep(0.5)
        if pid is None:
            raise SystemExit("Timed out waiting for Nioh3.exe")
        print(f"Found Nioh3.exe PID={pid} after {time.time() - t0:.1f}s", flush=True)
    else:
        print(f"Attached to existing Nioh3.exe PID={pid}", flush=True)

    kernel = C.WinDLL("kernel32", use_last_error=True)
    psapi = C.WinDLL("psapi", use_last_error=True)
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
    kernel.GetExitCodeProcess.argtypes = [W.HANDLE, C.POINTER(W.DWORD)]
    kernel.GetExitCodeProcess.restype = W.BOOL
    psapi.EnumProcessModulesEx.argtypes = [
        W.HANDLE,
        C.POINTER(W.HMODULE),
        W.DWORD,
        C.POINTER(W.DWORD),
        W.DWORD,
    ]
    psapi.EnumProcessModulesEx.restype = W.BOOL

    def read_mem(h: int, addr: int, length: int, step_size: int = 65536) -> bytes:
        chunks = []
        cur, rem = addr, length
        while rem > 0:
            step = min(rem, step_size)
            buf = C.create_string_buffer(step)
            nr = C.c_size_t(0)
            if not kernel.ReadProcessMemory(h, C.c_void_p(cur), buf, step, C.byref(nr)) or nr.value != step:
                ec = W.DWORD(0)
                kernel.GetExitCodeProcess(h, C.byref(ec))
                raise OSError(
                    f"ReadProcessMemory failed at {hex(cur)} got {nr.value}/{step} err={C.get_last_error()} exit_code=0x{ec.value:08X}"
                )
            chunks.append(buf.raw)
            cur += step
            rem -= step
        return b"".join(chunks)

    h = kernel.OpenProcess(0x0410, False, pid)
    if not h:
        raise SystemExit(f"OpenProcess(0x0410) failed: {C.get_last_error()}")

    try:
        base = None
        for _ in range(60):
            mods = (W.HMODULE * 1024)()
            needed = W.DWORD(0)
            if psapi.EnumProcessModulesEx(h, mods, C.sizeof(mods), C.byref(needed), 0x02) and needed.value > 0:
                base = int(mods[0])
                break
            time.sleep(0.5)
        if not base:
            raise SystemExit("Failed to get module base")
        print(f"Module base: {hex(base)}", flush=True)

        hdr = read_mem(h, base, 4096)
        nt = struct.unpack_from("<I", hdr, 0x3C)[0]
        nsec = struct.unpack_from("<H", hdr, nt + 6)[0]
        opt_sz = struct.unpack_from("<H", hdr, nt + 20)[0]
        img_sz = struct.unpack_from("<I", hdr, nt + 24 + 56)[0]
        secs = {}
        off = nt + 24 + opt_sz
        for _ in range(nsec):
            name = hdr[off : off + 8].rstrip(b"\x00").decode("ascii", "replace")
            vsz, va, rsz, ra = struct.unpack_from("<IIII", hdr, off + 8)
            secs[name] = {"rva": va, "virtual_size": vsz, "raw_offset": ra, "raw_size": rsz}
            off += 40

        kernel.GetExitCodeProcess.argtypes = [W.HANDLE, C.POINTER(W.DWORD)]
        kernel.GetExitCodeProcess.restype = W.BOOL
        t_sec = secs[".text"]
        unpacked = False
        # Poll tail 4KB every 2ms (SteamStub decrypts .text front-to-back, so tail decrypts last).
        # Use 4MB bulk reads for the dump (~15ms total for 80MB in local RAM).
        for attempt in range(3000):
            ec = W.DWORD(0)
            kernel.GetExitCodeProcess(h, C.byref(ec))
            if ec.value != 259:  # STILL_ACTIVE
                raise SystemExit(f"Nioh3.exe PID={pid} exited early with code 0x{ec.value:08X}")
            try:
                tail = read_mem(h, base + t_sec["rva"] + t_sec["virtual_size"] - 4096, 4096, 4096)
            except OSError:
                time.sleep(0.005)
                continue
            # Unpacked x64 .text tail has lots of 0xCC (INT3) / 0x00 / 0x90 padding or entropy < 6.8
            et = entropy(tail)
            if 0.5 < et < 7.0:
                print(f"Unpacked detected on attempt {attempt}: tail4k_ent={et:.4f} -> bulk dumping!", flush=True)
                unpacked = True
                break
            time.sleep(0.002)
        if not unpacked:
            raise SystemExit("Timed out waiting for SteamStub unpack")

        raw_dumps = {}
        for sname in [".text", ".rdata", ".pdata"]:
            sc = secs[sname]
            raw_dumps[sname] = read_mem(h, base + sc["rva"], sc["virtual_size"], 16 * 1024 * 1024)
        try:
            sc = secs[".data"]
            raw_dumps[".data"] = read_mem(h, base + sc["rva"], sc["virtual_size"], 16 * 1024 * 1024)
        except OSError as e:
            print(f"Optional .data skipped: {e}", flush=True)

        manifest = {
            "game_version": "3.0.2.0",
            "exe_sha256": hashlib.sha256(GAME_EXE.read_bytes()).hexdigest().upper(),
            "image_size": img_sz,
            "sections": {},
        }
        for sname, data in raw_dumps.items():
            sc = secs[sname]
            fn = sname.lstrip(".") + ".bin"
            (OUT_DIR / fn).write_bytes(data)
            ent = entropy(data) if sname == ".text" else None
            hval = hashlib.sha256(data).hexdigest().upper()
            manifest["sections"][sname] = {
                "file": fn,
                "rva": sc["rva"],
                "virtual_size": sc["virtual_size"],
                "sha256": hval,
                "entropy": ent,
            }
            extra = f" entropy={ent:.4f}" if ent is not None else ""
            print(f"Captured {sname:8s} rva=0x{sc['rva']:08X} size={len(data):>10,d} sha256={hval[:12]}{extra}", flush=True)
        (OUT_DIR / "capture_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        print("Saved capture_manifest.json", flush=True)
    finally:
        kernel.CloseHandle(h)
        if launched:
            subprocess.run(["taskkill", "/F", "/PID", str(pid)], capture_output=True)
            print(f"Terminated Nioh3.exe PID={pid}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
