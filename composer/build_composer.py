#!/usr/bin/env python3
"""Reproducible deterministic x64 C++17 static (/MT /W4 /WX /Brepro) double-build
for Nioh3ModComposer.exe (buildA == buildB == Nioh3ModComposer.exe).

Verifies PE x64 imports contain ONLY standard Windows DLLs (KERNEL32.dll, 0 VCRUNTIME/MSVCP).
"""
from __future__ import annotations

from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
SRC_DIR = HERE / "src"
TP_DIR = HERE / "third_party"
ZLIB_DIR = TP_DIR / "zlib"
VS_BAT = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")
EXE_NAME = "Nioh3ModComposer.exe"

ZLIB_SRCS = [
    "adler32.c",
    "compress.c",
    "crc32.c",
    "deflate.c",
    "inffast.c",
    "inflate.c",
    "inftrees.c",
    "trees.c",
    "uncompr.c",
    "zutil.c",
]

OUR_SRCS = [
    "main.cpp",
    "action01.hpp",
    "ini_sync.hpp",
    "inspect_logs.hpp",
    "lfmb.hpp",
    "pkg_rdb.hpp",
    "save_backup.hpp",
    "sha256.hpp",
    "vanilla_pins.hpp",
    "win_util.hpp",
    "zlib_wrap.hpp",
]


def sha_file(p: Path) -> str:
    return sha256(p.read_bytes()).hexdigest().upper()


def load_vs_env(cwd: Path) -> dict[str, str]:
    assert VS_BAT.is_file(), f"Missing vcvars64.bat: {VS_BAT}"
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


def run_tool(env: dict[str, str], cwd: Path, tool: str, *args: str, capture: bool = False):
    exe = next(
        Path(q) / tool
        for q in env["PATH"].split(";")
        if q and (Path(q) / tool).is_file()
    )
    return subprocess.run(
        [str(exe), *args],
        cwd=cwd,
        env=env,
        check=True,
        capture_output=capture,
    )


def build_once(where: Path) -> tuple[Path, list[str]]:
    if where.exists():
        shutil.rmtree(where)
    where.mkdir(parents=True, exist_ok=True)
    env = load_vs_env(where)

    # 1. Compile vendored official zlib C sources statically (/MT /O2 /Brepro /W0 for 3rd-party C)
    z_objs = []
    z_flags = ["/nologo", "/c", "/O2", "/MT", "/Brepro", "/W0", "/D_CRT_SECURE_NO_WARNINGS", f"/I{ZLIB_DIR}"]
    for zc in ZLIB_SRCS:
        src = ZLIB_DIR / zc
        obj = where / (src.stem + ".obj")
        run_tool(env, where, "cl.exe", *z_flags, str(src), f"/Fo{obj}")
        z_objs.append(str(obj))

    # 2. Compile our C++17 composer source strictly with /W4 /WX /MT /Brepro /std:c++17
    cpp_flags = [
        "/nologo",
        "/c",
        "/std:c++17",
        "/EHsc",
        "/O2",
        "/MT",
        "/W4",
        "/WX",
        "/Brepro",
        "/utf-8",
        "/DWIN32_LEAN_AND_MEAN",
        "/DNOMINMAX",
        f"/I{SRC_DIR}",
        f"/external:I{TP_DIR}",
        f"/external:I{ZLIB_DIR}",
        "/external:W0",
    ]
    main_obj = where / "main.obj"
    run_tool(env, where, "cl.exe", *cpp_flags, str(SRC_DIR / "main.cpp"), f"/Fo{main_obj}")

    # 3. Link deterministically (/Brepro /INCREMENTAL:NO /DEBUG:NONE /SUBSYSTEM:CONSOLE)
    out_exe = where / EXE_NAME
    run_tool(
        env,
        where,
        "link.exe",
        "/nologo",
        "/Brepro",
        "/INCREMENTAL:NO",
        "/OPT:REF",
        "/OPT:ICF",
        "/SUBSYSTEM:CONSOLE",
        f"/OUT:{out_exe}",
        str(main_obj),
        *z_objs,
        "kernel32.lib",
    )

    # 4. Inspect PE dependents with dumpbin
    dep = run_tool(env, where, "dumpbin.exe", "/nologo", "/dependents", str(out_exe), capture=True).stdout
    (where / "dependents.log").write_bytes(dep)
    dep_txt = dep.decode("utf-8", errors="replace")
    dlls = sorted({m.group(1) for m in re.finditer(r"^\s+([A-Za-z0-9_.\-]+\.dll)\s*$", dep_txt, re.M)})
    for d in dlls:
        dl = d.lower()
        assert "vcruntime" not in dl and "msvcp" not in dl and "api-ms-win-crt" not in dl and "ucrtbase" not in dl, (
            f"Forbidden non-static CRT import detected: {d}"
        )
    assert any(d.lower() == "kernel32.dll" for d in dlls), f"Expected KERNEL32.dll in imports: {dlls}"
    return out_exe, dlls


def main() -> int:
    source_hashes = {name: sha_file(SRC_DIR / name) for name in OUR_SRCS}
    bin_a, dlls_a = build_once(HERE / "buildA")
    bin_b, dlls_b = build_once(HERE / "buildB")
    assert bin_a.read_bytes() == bin_b.read_bytes(), "/Brepro double-build mismatch between buildA and buildB!"
    assert dlls_a == dlls_b

    final_exe = HERE / EXE_NAME
    shutil.copyfile(bin_a, final_exe)
    final_sha = sha_file(final_exe)
    assert final_sha == sha_file(bin_a) == sha_file(bin_b)

    receipt = {
        "binary": EXE_NAME,
        "target_game_version": "3.0.1.0",
        "built_at_utc": datetime.now(timezone.utc).isoformat(),
        "compiler_flags": "/std:c++17 /EHsc /O2 /MT /W4 /WX /Brepro /utf-8",
        "brepro_double_build_identical": True,
        "exe_path": str(final_exe),
        "exe_bytes": final_exe.stat().st_size,
        "exe_sha256": final_sha,
        "pe_imports": dlls_a,
        "source_sha256": source_hashes,
    }
    (HERE / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"PASS reproducible x64 {EXE_NAME}: bytes={final_exe.stat().st_size}, sha256={final_sha}, imports={dlls_a}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
