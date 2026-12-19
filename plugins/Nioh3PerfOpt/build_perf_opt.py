#!/usr/bin/env python3
"""Reproducibly build Nioh3PerfOpt.dll twice (/W4 /WX /Brepro) for Steam v3.0.2.0
and run the offline unit + pin verification test suite.
"""
from __future__ import annotations

from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
DLC2_ROOT = HERE.parents[1]
SRC_DIR = HERE / "src"
TEXT_BIN = DLC2_ROOT / "runtime_code_v302" / "text.bin"

Y_ROOT = Path.home() / "Nioh3_C1_P2_Unified_v202"
INCLUDE = Y_ROOT / "build_plugin" / "third_party"
SAFETYHOOK_LIB = Y_ROOT / "build" / "safetyhook_static.lib"
VS_BAT = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")
DLL_NAME = "Nioh3PerfOpt.dll"

EXPECTED_TEXT_SHA256 = "6ef4710a9db37f06caee16f0acd2dbfb752543576167ac0ada7b9a1fb41f1a49"
TEXT_BASE_RVA = 0x1000
PINS_V302: dict[str, tuple[int, int]] = {
    "clock_v302": (0x63BDD8, 32),
    "gi_scale_v302": (0x280E1C, 32),
    "pso_find_v302": (0x11B100, 32),
    "cbv_upload_v302": (0x1185B0, 32),
    "srv_flush_v302": (0x118390, 32),
    "p1_step_v302": (0x63BE8A, 24),
    "p2_step_v302": (0x5AA4B3, 24),
    "online_v302": (0x322480, 24),
    "w6_wait_v302": (0x87E14, 32),
    "rpa_assign_v302": (0x283AB0, 32),
    "aabb_obb_v302": (0x487E0, 32),
    "draw_gallop_v302": (0x1004C1, 70),
    "rco_apply_v302": (0x6406FE, 24),
    "ssr_quality_v302": (0x2CA71F, 24),
}


def sha(path: Path) -> str:
    return sha256(path.read_bytes()).hexdigest()


def generate_pins_hpp() -> tuple[bytes, dict]:
    text = TEXT_BIN.read_bytes()
    text_sha = sha256(text).hexdigest()
    assert text_sha == EXPECTED_TEXT_SHA256, f"Unexpected v3.0.2.0 text.bin SHA-256: {text_sha}"

    lines = [
        "#pragma once",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <cstring>",
        "namespace pin {",
        "template<size_t N> struct Location {",
        "    uintptr_t rva;",
        "    unsigned char bytes[N];",
        "    bool match(uintptr_t base) const noexcept {",
        "        return std::memcmp(reinterpret_cast<const void*>(base + rva), bytes, N) == 0;",
        "    }",
        "};",
    ]
    meta: dict = {"text_sha256": text_sha.upper()}
    for name, (rva, length) in PINS_V302.items():
        off = rva - TEXT_BASE_RVA
        raw = text[off : off + length]
        matches = text.count(raw)
        assert matches == 1, f"{name} @ {hex(rva)} not unique (count={matches})"
        print(f"pin {name:14s} {hex(rva)} {length}B unique {raw.hex()}")
        hex_list = ",".join(f"0x{b:02X}" for b in raw)
        lines.append(f"constexpr Location<{length}> {name} {{0x{rva:X}u, {{{hex_list}}}}};")
        meta[name] = {
            "rva": hex(rva),
            "length": length,
            "unique_matches": matches,
            "bytes_hex": raw.hex().upper(),
        }
    lines.append("}")
    return ("\n".join(lines) + "\n").encode("utf-8"), meta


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

    common_flags = [
        "/nologo",
        "/std:c++latest",
        "/utf-8",
        "/O2",
        "/arch:AVX2",
        "/MT",
        "/EHsc",
        "/W4",
        "/WX",
        "/Brepro",
        f"/I{SRC_DIR}",
        f"/I{INCLUDE}",
        f"/I{where}",
    ]

    # Compile & link Nioh3PerfOpt.dll
    run_tool(
        "cl.exe",
        *common_flags,
        "/c",
        f"/Fo:{where / 'perf_opt.obj'}",
        str(SRC_DIR / "perf_opt.cpp"),
    )
    dll_path = where / DLL_NAME
    run_tool(
        "link.exe",
        "/nologo",
        "/DLL",
        "/Brepro",
        "/DEBUG:NONE",
        f"/OUT:{dll_path}",
        str(where / "perf_opt.obj"),
        str(SAFETYHOOK_LIB),
        "kernel32.lib",
        "user32.lib",
        "psapi.lib",
        "dxgi.lib",
        "d3d12.lib",
    )

    test_out = None
    if run_test:
        test_exe = where / "test_perf_opt.exe"
        run_tool(
            "cl.exe",
            *common_flags,
            f"/Fe:{test_exe}",
            str(SRC_DIR / "test_perf_opt.cpp"),
            "kernel32.lib",
        )
        res = subprocess.run([str(test_exe), str(TEXT_BIN)], cwd=where, capture_output=True, text=True, check=True)
        test_out = res.stdout.strip()
        print(test_out)

    return dll_path, test_out


def main() -> None:
    pins_bytes, pin_meta = generate_pins_hpp()
    dll_a, test_out = build_once(HERE / "buildA", pins_bytes, run_test=True)
    dll_b, _ = build_once(HERE / "buildB", pins_bytes, run_test=False)

    sha_a = sha(dll_a).upper()
    sha_b = sha(dll_b).upper()
    assert sha_a == sha_b, f"Reproducibility mismatch: A={sha_a} B={sha_b}"
    print(f"[repro] IDENTICAL {DLL_NAME} ({dll_a.stat().st_size:,} B) SHA-256={sha_a}")

    payload_plugins = HERE / "payload" / "plugins"
    payload_plugins.mkdir(parents=True, exist_ok=True)
    dst_dll = payload_plugins / DLL_NAME
    shutil.copy2(dll_a, dst_dll)

    # Write default v1.5 INI (Preset-driven; advanced keys commented out so 1-line Preset= switch is never clobbered)
    ini_path = payload_plugins / "Nioh3PerfOpt.ini"
    ini_path.write_text(
        "; Nioh3PerfOpt v1.5 (CPU+GPU Architecture Suite: Lossless DX12 Barrier Coalescer + PSO Dedup + 378 CPU Patches + 4 Presets)\n"
        "; Hotkeys: F8 = GPU X-Ray + RTX Timestamp Pass Profile, F9 = 5s CPU X-Ray, F10 = Reset window, F11 = Dump snapshot\n"
        ";\n"
        "[General]\n"
        "; One-line Preset: PureArch (100% lossless architecture) | BalancedHQ | ExtremeHQ (default) | Performance | Custom\n"
        "; All settings in [Fixes] and [GpuFixes] are driven by Preset unless uncommented below.\n"
        "Preset=ExtremeHQ\n"
        "\n"
        "[Telemetry]\n"
        "Enabled=1\n"
        "SummaryIntervalSec=15\n"
        "HitchThresholdMs=33.0\n"
        "LogLockstepClock=1\n"
        "\n"
        "[Fixes]\n"
        "; Advanced overrides (uncomment any key below to override the selected Preset):\n"
        "; PreventBackgroundStarvation=1\n"
        "; ForceAllowTearingVrr=1\n"
        "; PinHotThreadsToPCores=1\n"
        "; KillWinMainMessageSpin=1\n"
        "; EnablePsoDiskCache=1\n"
        "; FixAtomicLoadStalls=1\n"
        "; FixAtomicLoadStallsExt=1\n"
        "; FixWcUploadRmw=1\n"
        "; FixSpinBackoff=1\n"
        "; OptimizeShadowEsm=1\n"
        "; PatchVec4Sse=1\n"
        "; OptimizeRenderParamsAssign=1\n"
        "; OptimizeObbToAabb=1\n"
        "; OptimizeDrawListGallop=1\n"
        "; PatchMemcpyAvx2=0\n"
        "; OptimizeW6SpinWait=0\n"
        "; GiGatherScale=0.35\n"
        "; EnablePsoLookupMemo=1\n"
        "; EnableCbvUploadDedup=1\n"
        "; EnableSrvTableReuse=1\n"
        "; EnableAdaptivePacing=1\n"
        "; FixWaitableHandleLeak=0\n"
        "; SuppressDebugStringSpam=0\n"
        "\n"
        "[GpuFixes]\n"
        "; Advanced GPU overrides (uncomment any key below to override the selected Preset):\n"
        "; Dx12BarrierBatching=1\n"
        "; Dx12PsoDedup=1\n"
        "; Dx12StateDedup=0\n"
        "; GpuOptEnabled=1\n"
        "; GpuCloudMaxSteps=64\n"
        "; GpuCloudMinSteps=16\n"
        "; GpuShadowFilterTaps=2\n"
        "; GpuFogGridScale=0.75\n"
        "; GpuSsrHalfRes=1\n"
        "; GpuSsrStepsScale=0.75\n"
        "; GpuSkipRenewFilter=1\n"
        "; GpuSsaoScale=1.00\n"
        "; GpuShadowDistScale=1.00\n",
        encoding="utf-8",
    )

    receipt = {
        "built_utc": datetime.now(timezone.utc).isoformat(),
        "game_version": "3.0.2.0",
        "dll": str(dst_dll),
        "size_bytes": dst_dll.stat().st_size,
        "sha256": sha_a,
        "reproducible_ab_match": True,
        "offline_test": test_out,
        "pins": pin_meta,
    }
    (HERE / "build_receipt.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")
    print(f"[ok] staged {dst_dll}")


if __name__ == "__main__":
    main()
