#!/usr/bin/env python3
"""Reproducibly build SenshinGP.dll for Steam v3.0.1.0 twice (/W4 /WX /Brepro)
and run the offline dispatcher + pin-verification test against v3.0.1.0 text.bin.
"""
from __future__ import annotations

from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
DLC2_ROOT = HERE.parents[1]
PLUGIN_DIR = HERE / "plugin"
TEXT_BIN = DLC2_ROOT / "runtime_code_v302" / "text.bin"

Y_ROOT = Path.home() / "Nioh3_C1_P2_Unified_v202"
INCLUDE = Y_ROOT / "build_plugin" / "third_party"
LIB = Y_ROOT / "build" / "safetyhook_static.lib"
VS_BAT = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")
DLL_NAME = "SenshinGP.dll"

EXPECTED_TEXT_SHA256 = "6ef4710a9db37f06caee16f0acd2dbfb752543576167ac0ada7b9a1fb41f1a49"
EXPECTED_MANAGER_RVA = 0x048EC648
TEXT_BASE_RVA = 0x1000

PROBES_V301: dict[str, tuple[int, int]] = {
    "settle":      (0x92F19E, 24),
    "end_hits":    (0x5AA67A, 24),
    "timed_sound": (0x30EB14, 42),
    "player":      (0x1A2234, 24),
    "params":      (0x30E464, 24),
    "burst":       (0x67E9C8, 24),
    "end_fx":      (0x57E9F4, 42),
    "load_mgr":    (0x3F1CD7, 24),
    "anim_frame":  (0x3DC710, 24),
    "resolve":     (0x5AB8A0, 24),
}


def sha(path: Path) -> str:
    return sha256(path.read_bytes()).hexdigest()


def generate_pins_hpp() -> tuple[bytes, dict]:
    text = TEXT_BIN.read_bytes()
    text_sha = sha256(text).hexdigest()
    assert text_sha == EXPECTED_TEXT_SHA256, (
        f"Unexpected v3.0.1.0 text.bin SHA-256: {text_sha}"
    )

    lines = [
        "#pragma once",
        "namespace pin {",
        "template<size_t N> struct Location {",
        "    uintptr_t rva; unsigned char bytes[N];",
        "    bool match(uintptr_t base) const noexcept { "
        "return std::memcmp(reinterpret_cast<const void*>(base+rva),bytes,N)==0; }",
        "};",
    ]
    pin_records = {}
    for label, (rva, length) in PROBES_V301.items():
        off = rva - TEXT_BASE_RVA
        assert 0 <= off and off + length <= len(text), f"{label} RVA out of .text bounds"
        raw = text[off : off + length]
        matches = text.count(raw)
        assert matches == 1, f"Pin {label} @ {hex(rva)} is not unique (count={matches})"
        print(f"pin {label:12s} {hex(rva):10s} {length:2d}B unique {raw.hex()}")
        pin_records[label] = {
            "rva": hex(rva),
            "length": length,
            "unique_matches": matches,
            "bytes_hex": raw.hex().upper(),
        }
        hex_list = ",".join(f"0x{b:02X}" for b in raw)
        lines.append(f"constexpr Location<{length}> {label} {{0x{rva:X}u, {{{hex_list}}}}};")

    ref_rva = PROBES_V301["load_mgr"][0]
    disp, = struct.unpack_from("<i", text, ref_rva - TEXT_BASE_RVA + 3)
    target = ref_rva + 7 + disp
    assert target == EXPECTED_MANAGER_RVA, (
        f"load_mgr RIP target {hex(target)} != expected {hex(EXPECTED_MANAGER_RVA)}"
    )
    lines.append(f"constexpr uintptr_t manager = 0x{target:X}u;")
    lines.extend(
        [
            "inline bool matches(uintptr_t base) noexcept {",
            "    return " + " &&\n           ".join(f"{k}.match(base)" for k in PROBES_V301) + ";",
            "}",
            "}",
        ]
    )
    meta = {
        "text_bin": str(TEXT_BIN),
        "text_sha256": text_sha.upper(),
        "manager_rva": hex(target),
        "pins": pin_records,
    }
    return ("\n".join(lines) + "\n").encode("utf-8"), meta


def check_inputs() -> dict[str, str]:
    assert sha(LIB) == "a6151b1ca96b39af575a06df7eacf29d5d412ded4b3d61aafdd985848211b1b3"
    assert sha(INCLUDE / "safetyhook.hpp") == "6db3069b0973ddcc135fa606e3dc5da523d9b7ec77664bc6cafddbfb8a8904e7"
    assert sha(INCLUDE / "PluginAPI.h") == "c1adb05bf36eb4b8f0fab0e298002bb37c629a04a4402056aadb722a57114e01"
    sources = [
        PLUGIN_DIR / "guard9.hpp",
        PLUGIN_DIR / "native_guard.hpp",
        PLUGIN_DIR / "read_fx.hpp",
        PLUGIN_DIR / "test_fx.hpp",
        PLUGIN_DIR / "gp12.cpp",
        PLUGIN_DIR / "test12.cpp",
        PLUGIN_DIR / "fixture.asm",
        LIB,
        INCLUDE / "safetyhook.hpp",
        INCLUDE / "PluginAPI.h",
    ]
    hashes = {}
    for src in sources:
        assert src.is_file(), f"Missing source input: {src}"
        h = sha(src).upper()
        hashes[src.name] = h
        print(f"source {src.name:22s} {h}")
    return hashes


def load_vs_env(cwd: Path) -> dict[str, str]:
    assert VS_BAT.is_file(), f"Missing VS vcvars64.bat: {VS_BAT}"
    env = dict(os.environ, TEMP=str(cwd), TMP=str(cwd), VSCMD_SKIP_SENDTELEMETRY="1")
    out = subprocess.check_output(
        [env["COMSPEC"], "/d", "/c", f"call {VS_BAT} >nul && set"],
        cwd=cwd,
        env=env,
    )
    for line in out.decode("mbcs", "replace").splitlines():
        k, sep, v = line.partition("=")
        if sep and k.upper() in ("PATH", "LIB", "INCLUDE", "LIBPATH"):
            env[k.upper()] = v
    return env


def build_once(where: Path, pins_bytes: bytes, run_test: bool) -> tuple[Path, str | None]:
    assert not where.is_symlink() and not where.is_junction()
    where.mkdir(parents=True, exist_ok=True)
    (where / "pins.hpp").write_bytes(pins_bytes)
    env = load_vs_env(where)

    def run_tool(tool: str, *args: str, **kw):
        exe = next(
            Path(q) / tool
            for q in env["PATH"].split(";")
            if q and (Path(q) / tool).is_file()
        )
        return subprocess.run([str(exe), *args], cwd=where, env=env, check=True, **kw)

    common = (
        "/nologo /std:c++latest /EHsc /O2 /MT /W4 /WX /Brepro /utf-8 "
        "/DZYCORE_STATIC_BUILD /DZYDIS_STATIC_BUILD /DWIN32_LEAN_AND_MEAN /DNOMINMAX"
    ).split()
    args = common + [
        "/I.",
        f"/I{PLUGIN_DIR}",
        f"/external:I{INCLUDE}",
        "/external:W0",
    ]
    tail = [str(LIB), "/link", "/Brepro", "/INCREMENTAL:NO"]

    run_tool("cl.exe", *args, "/LD", str(PLUGIN_DIR / "gp12.cpp"), *tail, "/OUT:" + DLL_NAME)
    binary = where / DLL_NAME
    blob = binary.read_bytes().lower()
    for forbidden in (b"xaudio", b"gp_pcm", b"playsound", b"winmm.dll", b"gp_sound"):
        assert forbidden not in blob, f"Forbidden token {forbidden!r} found in DLL"

    expected_timing = struct.pack(
        "<20I",
        0, 0, 0, 0, 0, 1, 2, 0xF1DA88F4, 0, 0, 0, 0xFFFFFFFF, 100,
        0xFFFFFFFF, 0xFFFFFFFF, 0, 1, 0, 0xFFFFFFFF, 0,
    )
    assert binary.read_bytes().count(expected_timing) == 1, "Expected 1 embedded F1DA88F4 timing block"

    for flag in ("exports", "dependents"):
        report = run_tool("dumpbin.exe", "/nologo", "/" + flag, str(binary), capture_output=True).stdout
        (where / f"{flag}.log").write_bytes(report)
        if flag == "exports":
            assert report.count(b"nioh3_plugin_initialize") == 1
        else:
            assert b"VCRUNTIME" not in report and b"api-ms-win-crt" not in report

    test_stdout = None
    if run_test:
        run_tool("ml64.exe", "/nologo", "/c", str(PLUGIN_DIR / "fixture.asm"))
        run_tool(
            "cl.exe",
            *args,
            str(PLUGIN_DIR / "test12.cpp"),
            "fixture.obj",
            *tail,
            "/OUT:test12.exe",
        )
        res = subprocess.run(
            [str(where / "test12.exe"), str(TEXT_BIN)],
            cwd=where,
            env=env,
            check=True,
            timeout=30,
            capture_output=True,
            text=True,
        )
        test_stdout = res.stdout
        print(test_stdout, end="")
        (where / "test12.log").write_text(test_stdout, encoding="utf-8")
    return binary, test_stdout


def main() -> int:
    source_hashes = check_inputs()
    pins_bytes, pin_meta = generate_pins_hpp()
    a_bin, test_out = build_once(HERE / "buildA", pins_bytes, True)
    b_bin, _ = build_once(HERE / "buildB", pins_bytes, False)

    assert a_bin.read_bytes() == b_bin.read_bytes(), "/Brepro double-build mismatch!"
    target = HERE / "payload" / "plugins" / DLL_NAME
    assert not target.parent.is_symlink() and not target.parent.is_junction() and not target.is_symlink()
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(a_bin, target)
    final_sha = sha(target).upper()
    assert sha(a_bin).upper() == final_sha and sha(b_bin).upper() == final_sha

    receipt = {
        "plugin": DLL_NAME,
        "target_game_version": "3.0.2.0",
        "built_at_utc": datetime.now(timezone.utc).isoformat(),
        "brepro_double_build_identical": True,
        "dll_path": str(target),
        "dll_bytes": target.stat().st_size,
        "dll_sha256": final_sha,
        "pin_verification": pin_meta,
        "source_sha256": source_hashes,
        "test12_lines": [ln for ln in (test_out or "").splitlines() if ln.strip()],
    }
    (HERE / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS reproducible x64 v3.0.2.0 {DLL_NAME}, bytes={target.stat().st_size}, sha256={final_sha}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
