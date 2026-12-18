"""Deterministic v3.0.2.0 (v2.0.0-beta1 Bilingual + Feature Toggles) build & verification driver for YokaiMorphRevival.dll.

Writes strictly inside DLC2_v301/build/ymr_v2/ (zero writes to game dir, ymr/, Wave11_next, or dist).
"""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "build_plugin"
BUILD = ROOT / "build"
OUT_DIR = BUILD / "out"
PAYLOAD_DIR = ROOT / "payload" / "plugins"
TEST_OUT = ROOT / "test_results"

VS_TOOL = Path(os.environ.get("VSINSTALLDIR", "C:/Program Files/Microsoft Visual Studio/2022/Community"))
VCVARS = VS_TOOL / "VC/Auxiliary/Build/vcvars64.bat"
CMAKE = VS_TOOL / "Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
NINJA = VS_TOOL / "Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def get_msvc_env(scratch: Path) -> dict:
    scratch.mkdir(parents=True, exist_ok=True)
    env = {
        k: v for k, v in os.environ.items()
        if not k.startswith(("CMAKE_", "GIT_"))
        and k.upper() not in ("CL", "_CL_", "LINK", "_LINK_")
    }
    env.update(TEMP=str(scratch), TMP=str(scratch), VSCMD_SKIP_SENDTELEMETRY="1")
    cmd_file = scratch / "msvc-env.cmd"
    cmd_file.write_bytes(f'@call "{VCVARS}" >nul && set\r\n'.encode("ascii"))
    p = subprocess.run(
        [os.environ["COMSPEC"], "/d", "/c", str(cmd_file)],
        cwd=scratch, env=env, capture_output=True, timeout=120,
    )
    if p.returncode != 0:
        raise RuntimeError(p.stderr.decode("utf8", "replace"))
    for line in p.stdout.decode("mbcs", "replace").splitlines():
        name, sep, value = line.partition("=")
        if sep and name.upper() in (
            "PATH", "LIB", "INCLUDE", "LIBPATH", "WINDOWSSDKDIR", "WINDOWSSDKVERSION",
            "UCRTCONTENTROOT", "UNIVERSALCRTSDKDIR", "VCTOOLSINSTALLDIR", "VSINSTALLDIR",
        ):
            env[name.upper()] = value
    return env


def run_step(label: str, cmd: list, cwd: Path, env: dict, log_path: Path) -> str:
    p = subprocess.run([str(x) for x in cmd], cwd=cwd, env=env, capture_output=True, timeout=300)
    data = p.stdout + b"\n" + p.stderr
    log_path.write_bytes(data)
    text = data.decode("utf8", "replace")
    if p.returncode != 0:
        print(f"[FAIL] {label} (rc={p.returncode})\n{text[-2500:]}", flush=True)
        raise RuntimeError(f"{label} failed with rc={p.returncode}")
    print(f"[OK] {label}", flush=True)
    return text


def inspect_pe(dll_path: Path) -> dict:
    raw = dll_path.read_bytes()
    assert raw[:2] == b"MZ"
    lfanew = struct.unpack_from("<I", raw, 0x3C)[0]
    assert raw[lfanew:lfanew + 4] == b"PE\x00\x00"
    machine, nsec = struct.unpack_from("<HH", raw, lfanew + 4)
    opt_sz = struct.unpack_from("<H", raw, lfanew + 20)[0]
    opt_off = lfanew + 24
    magic = struct.unpack_from("<H", raw, opt_off)[0]
    assert machine == 0x8664 and magic == 0x20B, "Not x64 PE32+"

    sec_off = opt_off + opt_sz
    secs = []
    for i in range(nsec):
        s = sec_off + i * 40
        vsize, vrva, rsz, rptr = struct.unpack_from("<IIII", raw, s + 8)
        secs.append((vrva, max(vsize, rsz), rptr))

    def rva_to_off(rva: int) -> int:
        for vrva, span, rptr in secs:
            if vrva <= rva < vrva + span:
                return rptr + (rva - vrva)
        raise ValueError(f"Unmapped RVA 0x{rva:X}")

    def read_cstr(off: int) -> str:
        end = raw.index(b"\x00", off)
        return raw[off:end].decode("ascii", "replace")

    dd_off = opt_off + 112
    exp_rva, exp_sz = struct.unpack_from("<II", raw, dd_off)
    imp_rva, imp_sz = struct.unpack_from("<II", raw, dd_off + 8)

    exports = []
    if exp_rva and exp_sz:
        eo = rva_to_off(exp_rva)
        num_names = struct.unpack_from("<I", raw, eo + 24)[0]
        names_rva = struct.unpack_from("<I", raw, eo + 32)[0]
        no = rva_to_off(names_rva)
        for i in range(num_names):
            nrva = struct.unpack_from("<I", raw, no + i * 4)[0]
            exports.append(read_cstr(rva_to_off(nrva)))

    imports = []
    if imp_rva and imp_sz:
        io = rva_to_off(imp_rva)
        while True:
            orig_thunk, ts, fwd, name_rva, ft = struct.unpack_from("<IIIII", raw, io)
            if orig_thunk == 0 and name_rva == 0 and ft == 0:
                break
            imports.append(read_cstr(rva_to_off(name_rva)))
            io += 20

    return {"machine": "x64", "exports": exports, "imports": sorted(imports)}


def main():
    TEST_OUT.mkdir(parents=True, exist_ok=True)
    env = get_msvc_env(TEST_OUT / "scratch")

    # 1. Clean Release build (YokaiMorphRevival + test_yokai_morph)
    if BUILD.exists():
        shutil.rmtree(BUILD)
    (BUILD / "smoke_test").mkdir(parents=True, exist_ok=True)

    run_step(
        "CMake configure (Release /Brepro)",
        [
            CMAKE, "-S", SRC, "-B", BUILD, "-G", "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_PROJECT_INCLUDE=" + (ROOT / "ninja-local.cmake").as_posix(),
            "-DCMAKE_MAKE_PROGRAM=" + NINJA.as_posix(),
            "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE:STRING=/INCREMENTAL:NO /Brepro",
            "-DYMR_OUT_DIR=" + OUT_DIR.as_posix(),
        ],
        ROOT, env, TEST_OUT / "cmake-configure.log",
    )
    run_step(
        "Ninja build YokaiMorphRevival + test_yokai_morph",
        [CMAKE, "--build", BUILD, "--parallel", "4", "--target", "YokaiMorphRevival", "test_yokai_morph"],
        ROOT, env, TEST_OUT / "cmake-build.log",
    )

    dll_path = OUT_DIR / "YokaiMorphRevival.dll"
    dll_sha = sha256_file(dll_path)
    pe = inspect_pe(dll_path)
    print(f"[PE] size={dll_path.stat().st_size} sha256={dll_sha} exports={pe['exports']} imports={pe['imports']}", flush=True)
    assert pe["exports"] == ["nioh3_plugin_initialize"], f"Unexpected exports: {pe['exports']}"
    bad_crt = [i for i in pe["imports"] if any(tok in i.upper() for tok in ("VCRUNTIME", "MSVCP", "UCRTBASE"))]
    assert not bad_crt, f"Unexpected dynamic CRT imports: {bad_crt}"

    # 2. Run stock test_yokai_morph.exe (132/132 live v3.0.2.0 text.bin AOBs + unit + v2 bilingual/toggles + ABI smoke)
    stock_out = run_step(
        "Stock test_yokai_morph.exe (132/132 live v3.0.2.0 text.bin AOBs + unit + v2 bilingual/toggles + ABI smoke)",
        [OUT_DIR / "test_yokai_morph.exe"],
        OUT_DIR, env, TEST_OUT / "stock_test_yokai_morph.log",
    )
    for ln in stock_out.splitlines():
        if "SUMMARY:" in ln or "[Test Suite" in ln:
            print("  " + ln.strip(), flush=True)

    # 3. Compile & run test_joint.cpp (style99 + living99 v3.0.2.0 snapshot + 34 byte-flip negatives + v2 toggle checks)
    cl = shutil.which("cl.exe", path=env["PATH"])
    joint_dir = TEST_OUT / "joint"
    joint_dir.mkdir(parents=True, exist_ok=True)
    joint_exe = joint_dir / "test_joint.exe"
    run_step(
        "Compile test_joint.cpp (/W4 /WX)",
        [
            cl, "/nologo", "/DWIN32", "/D_WINDOWS", "/DZYCORE_STATIC_BUILD", "/DZYDIS_STATIC_BUILD",
            "/D_CRT_SECURE_NO_WARNINGS", "/DNDEBUG", "/EHsc", "/O2", "/std:c++latest", "/utf-8",
            "/W4", "/WX", "/MT",
            "/I" + str(SRC / "src"),
            "/I" + str(SRC / "third_party"),
            "/I" + str(ROOT),
            str(ROOT / "test_joint.cpp"),
            str(BUILD / "yokai_morph_core.lib"),
            str(BUILD / "safetyhook_static.lib"),
            f"/Fe:{joint_exe}",
        ],
        joint_dir, env, TEST_OUT / "test_joint-build.log",
    )
    joint_out = run_step(
        "Run test_joint.exe (style99 + living99 v3.0.2.0 layout, callbacks & v2 toggles)",
        [joint_exe],
        joint_dir, env, TEST_OUT / "test_joint.log",
    )
    for ln in joint_out.splitlines():
        if "PASS " in ln or "SSS reached" in ln:
            print("  " + ln.strip(), flush=True)

    # 4. Run full 7-suite offline matrix + clean /Brepro double-build check (run_all_tests.py)
    run_step(
        "run_all_tests.py (7-suite offline matrix + clean /Brepro double-build)",
        [sys.executable, str(ROOT / "run_all_tests.py")],
        ROOT, env, TEST_OUT / "run_all_tests.log",
    )
    matrix_summary = json.loads((TEST_OUT / "test_summary.json").read_text(encoding="utf-8"))
    assert matrix_summary["repro_deterministic"] is True
    assert matrix_summary["dll_sha256"].upper() == dll_sha

    # 5. Stage final payload under DLC2_v301/build/ymr_v2/payload/plugins/
    if PAYLOAD_DIR.exists():
        shutil.rmtree(PAYLOAD_DIR)
    PAYLOAD_DIR.mkdir(parents=True, exist_ok=True)
    for fname in ("YokaiMorphRevival.dll", "YokaiMorphRevival.ini", "YokaiMorphRevival_soul_cores_84.json"):
        shutil.copy2(OUT_DIR / fname, PAYLOAD_DIR / fname)

    staged_sha = sha256_file(PAYLOAD_DIR / "YokaiMorphRevival.dll")
    assert staged_sha == dll_sha, f"Payload SHA mismatch: {staged_sha} != {dll_sha}"

    schema_path = ROOT / "ini_schema.json"
    schema_obj = json.loads(schema_path.read_text(encoding="utf-8"))

    receipt = {
        "plugin": "YokaiMorphRevival.dll",
        "plugin_version": "4.1.1",
        "release_series": "v2.0.0-beta1",
        "target_game_version": "3.0.2.0",
        "target_image_size": "0x0567B000",
        "v2_features": {
            "bilingual_language_key": "[General] Language = auto|zh|en",
            "runtime_toggles": {
                "EnableYokaiMorph": 1,
                "EnableBurstCounter": 1,
                "EnableGuardianSpirit": 1,
                "EnableStyleMeter": 1,
                "EnableLiving99Observe": 0,
                "EnableKbmLAltRemap": 1,
            },
            "ini_schema_path": str(schema_path),
            "ini_schema_sha256": sha256_file(schema_path),
            "ini_schema_key_count": len(schema_obj["keys"]),
        },
        "flags": {
            "YMR_STYLE_CAPTURE": 1,
            "YMR_LIVING99_OBSERVE": 1,
            "YMR_LIVING99_SHADOW": 1,
            "compile_flags": "/W4 /WX /MT /O2 /std:c++23 /utf-8",
            "linker_flags": "/INCREMENTAL:NO /Brepro",
        },
        "payload_dir": str(PAYLOAD_DIR),
        "dll_path": str(PAYLOAD_DIR / "YokaiMorphRevival.dll"),
        "dll_size_bytes": (PAYLOAD_DIR / "YokaiMorphRevival.dll").stat().st_size,
        "dll_sha256": dll_sha,
        "ini_sha256": sha256_file(PAYLOAD_DIR / "YokaiMorphRevival.ini"),
        "soul_cores_json_sha256": sha256_file(PAYLOAD_DIR / "YokaiMorphRevival_soul_cores_84.json"),
        "repro_double_build_byte_identical": True,
        "pe": pe,
        "stock_test_summary": [l.strip() for l in stock_out.splitlines() if "SUMMARY:" in l][-1],
        "joint_test_summary": [l.strip() for l in joint_out.splitlines() if "offline scenarios" in l][-1],
        "matrix_suites": matrix_summary["suites"],
    }
    (ROOT / "build_receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(f"\n[DONE] YokaiMorphRevival.dll v3.0.2.0 (v2.0.0-beta1) SHA-256 = {dll_sha} ({receipt['dll_size_bytes']} B)", flush=True)


if __name__ == "__main__":
    main()
