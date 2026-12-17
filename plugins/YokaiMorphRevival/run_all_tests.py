"""Run the complete offline test matrix for Nioh3_C1_P2_Unified_v202.

Writes strictly inside <USER_HOME>\\Nioh3_C1_P2_Unified_v202\\ (zero writes to
game dir, mitori-counter-p2-1213, c1-cost-1213, dist, or tracked repo files).
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "build_plugin"
BUILD = ROOT / "build"
SUITES = ROOT / "verification_suites"
CHECKS = SUITES / "checks"
TEST_OUT = ROOT / "test_results"

VS_TOOL = Path(os.environ.get("VSINSTALLDIR", "C:/Program Files/Microsoft Visual Studio/2022/Community"))
VCVARS = VS_TOOL / "VC/Auxiliary/Build/vcvars64.bat"
CMAKE = VS_TOOL / "Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
NINJA = VS_TOOL / "Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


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


def relocate_offline_tests(dst_tests: Path) -> None:
    """Apply the exact offline test relocation used by build_p2.py/rebuild.py."""
    dst_tests.mkdir(parents=True, exist_ok=True)
    for f in (SRC / "tests").iterdir():
        if f.is_file():
            shutil.copy2(f, dst_tests / f.name)
    unit = dst_tests / "test_yokai_morph.cpp"
    ui = dst_tests / "test_v3_ui_logic.hpp"
    test = unit.read_text(encoding="utf-8")
    a = test.index("void TestLiveTextBinAobs() {")
    b = test.index("void TestConfigAndCatalog() {")
    test = test[:a] + test[b:]
    test = test.replace("    TestLiveTextBinAobs();", "")
    raw = ui.read_text(encoding="utf-8")

    def fixture(m):
        key = Path(m[1]).name
        if key in ("YokaiMorphRevival.ini", "YokaiMorphRevival_soul_cores_84.json"):
            name = (SRC / "config" / key).as_posix()
        elif key == "test_v3_loadout.json":
            name = key
        elif key == "YokaiMorphRevival_assets":
            name = "no-asset-fixture"
        else:
            raise ValueError("Unexpected external path: " + key)
        return 'L"' + name + '"'

    test, n = re.subn(r'LR"\(([A-Z]:\\[^"\n]*)\)"', fixture, test)
    raw, r = re.subn(r'LR"\(([A-Z]:\\[^"\n]*)\)"', fixture, raw)
    if n != 3 or r != 1:
        raise RuntimeError(f"Expected 3+1 fixture replacements, got {n}+{r}")

    # Inject P1 price + HUD checks and verify [J1-P1] YokaiMatchNativeCost=1 on disabled ABI smoke
    charge_case = (SUITES / "tools/charge_case.inl").read_text(encoding="utf-8")
    charge_hud = (SUITES / "tools/charge_hud.inl").read_text(encoding="utf-8")
    test = test.replace("void TestProxyMorphEngine() {", charge_case + "\nvoid TestProxyMorphEngine() {")
    test = test.replace("    TestProxyMorphEngine();", "    TestProxyMorphEngine();\n    CheckPriceOnly();")
    test = test.replace("void CheckPriceOnly() {", charge_hud + "\nvoid CheckPriceOnly() {\n    CheckP1Hud();")
    test = test.replace(r"Enabled=0\r\nAimMode=HoldLT_TapRT", r"Enabled=0\r\nYokaiMatchNativeCost=1\r\nAimMode=HoldLT_TapRT")
    test = test.replace(
        'EXPECT_TRUE(log_txt.find("Zero hooks installed")',
        'EXPECT_TRUE(log_txt.find("[J1-P1] YokaiMatchNativeCost=1") != std::string::npos,"P1 switch observed before disabled return");\n            EXPECT_TRUE(log_txt.find("Zero hooks installed")',
    )
    unit.write_bytes(test.encode("utf-8"))
    ui.write_bytes(raw.encode("utf-8"))


def run_cmd(cmd, cwd, env, log_path: Path):
    p = subprocess.run([str(x) for x in cmd], cwd=cwd, env=env, capture_output=True, timeout=180)
    data = p.stdout + b"\n" + p.stderr
    log_path.write_bytes(data)
    return p.returncode, data.decode("utf8", "replace")


def parse_summary(text: str) -> str:
    lines = [
        l.strip() for l in text.splitlines()
        if any(tok in l for tok in ("SUMMARY:", "assertions PASSED", "assertions=", "0 failed", "passed,", "visual dispatch:", "counter checks:"))
    ]
    return lines[-1] if lines else "(no summary line)"


def main():
    TEST_OUT.mkdir(parents=True, exist_ok=True)
    scratch = TEST_OUT / "scratch"
    env = get_msvc_env(scratch)
    cl = shutil.which("cl.exe", path=env["PATH"])
    if not cl:
        raise RuntimeError("cl.exe not found in MSVC env")

    dll_path = BUILD / "out" / "YokaiMorphRevival.dll"
    core_lib = BUILD / "yokai_morph_core.lib"
    hook_lib = BUILD / "safetyhook_static.lib"
    if not (dll_path.is_file() and core_lib.is_file() and hook_lib.is_file()):
        raise RuntimeError("Clean Release build outputs missing in build/")

    dll_sha = sha256_file(dll_path)
    print(f"[BUILD] YokaiMorphRevival.dll SHA-256 = {dll_sha}", flush=True)

    # Relocate offline test_yokai_morph and compile against build/yokai_morph_core.lib
    reloc_tests = TEST_OUT / "reloc_tests"
    if reloc_tests.exists():
        shutil.rmtree(reloc_tests)
    relocate_offline_tests(reloc_tests)

    bin_dir = TEST_OUT / "bin"
    bin_dir.mkdir(parents=True, exist_ok=True)
    # TestDllAbiSmoke resolves YokaiMorphRevival.dll next to test_yokai_morph.exe (in bin_dir)
    # and writes smoke_test/YokaiMorphRevival.log in bin_dir.parent (TEST_OUT).
    shutil.copy2(dll_path, bin_dir / "YokaiMorphRevival.dll")

    common_flags = [
        cl, "/nologo", "/DWIN32", "/D_WINDOWS", "/DZYCORE_STATIC_BUILD", "/DZYDIS_STATIC_BUILD",
        "/D_CRT_SECURE_NO_WARNINGS", "/DNDEBUG", "/EHsc", "/O2", "/std:c++latest", "/utf-8",
        "/W4", "/WX", "/MT",
        "/I" + str(SRC / "src"),
        "/I" + str(SRC / "third_party"),
        "/I" + str(reloc_tests),
        "/I" + str(CHECKS),
    ]

    results = []

    def compile_and_run(name: str, cpp: Path, run_cwd: Path, extra_args=None, extra_flags=None):
        exe = bin_dir / f"{name}.exe"
        cmd = list(common_flags) + (extra_flags or []) + [str(cpp), str(core_lib), str(hook_lib), f"/Fe:{exe}"]
        rc, out = run_cmd(cmd, bin_dir, env, TEST_OUT / f"{name}-build.log")
        if rc != 0:
            print(f"[FAIL BUILD] {name}\n{out[-1500:]}", flush=True)
            raise RuntimeError(f"{name} build failed")
        rc, out = run_cmd([exe] + (extra_args or []), run_cwd, env, TEST_OUT / f"{name}.log")
        bad = [l.strip() for l in out.splitlines() if "[FAIL" in l or "FAILED:" in l]
        summ = parse_summary(out)
        print(f"[TEST] {name:24s} rc={rc} bad={len(bad)} | {summ}", flush=True)
        if rc != 0 or bad:
            print("\n".join(bad[:10]), flush=True)
            print(out[-1500:], flush=True)
            raise RuntimeError(f"{name} failed (rc={rc}, bad={len(bad)})")
        results.append({"name": name, "rc": rc, "summary": summ, "log_sha256": sha256_file(TEST_OUT / f"{name}.log")})

    # 1. Relocated offline test_yokai_morph (includes P1 price + HUD + disabled DLL ABI smoke!)
    compile_and_run("test_yokai_morph", reloc_tests / "test_yokai_morph.cpp", bin_dir)
    smoke_log = TEST_OUT / "smoke_test" / "YokaiMorphRevival.log"
    if not (smoke_log.is_file() and "Zero hooks installed" in smoke_log.read_text("utf8")):
        raise RuntimeError("Disabled DLL ABI smoke log missing 'Zero hooks installed'")
    print(f"[SMOKE] Verified disabled DLL ABI smoke log: {smoke_log}", flush=True)

    # 2. P2 integration (updated for Decision #1 10x alignment)
    compile_and_run("p2_integration", CHECKS / "p2_integration.cpp", bin_dir)

    # 3. Guardian 1213
    compile_and_run("test_guardian_1213", CHECKS / "test_guardian_1213.cpp", bin_dir)

    # 4. Guardian offline
    compile_and_run("test_guardian_offline", CHECKS / "test_guardian_offline.cpp", bin_dir)

    # 5. P2 burst + related (mirrors counter/check.ps1 -Source build_plugin -Related in isolated dir)
    counter_dir = TEST_OUT / "counter_related"
    counter_dir.mkdir(parents=True, exist_ok=True)
    all_txt = (SRC / "tests" / "test_yokai_morph.cpp").read_text("utf-8")

    def excerpt(start_tok: str, end_tok: str) -> str:
        i = all_txt.index(start_tok)
        j = all_txt.index(end_tok, i)
        return all_txt[i:j]

    fixture_txt = excerpt("#ifndef WIN32_LEAN_AND_MEAN", "void TestLiveTextBinAobs()").replace(
        '#include "test_v3_ui_logic.hpp"', ""
    )
    fixture_txt += excerpt("void TestV3BurstCounterEngine()", "void TestV3ClassicGsRevival()")
    fixture_txt += excerpt("void TestV4AnimatedBurstCounterAndIntercept()", "void TestV4ZeroLatencyMorphCancelAndDissolve()")
    fixture_txt += excerpt("void TestV41FiveBugRegressions()", "// --- Regression 0:").replace(
        "TestV41FiveBugRegressions", "TestP2LegacyDispatchCases"
    )
    fixture_txt += excerpt("// --- Regression 1 (Bug 1A/", "// --- Regression 2 (Bug 2A/")
    fixture_txt += "}\n} // namespace\n"
    (counter_dir / "p2_burst_fixture.hpp").write_text(fixture_txt, encoding="utf-8")

    units = [
        "action_arbiter", "input_lt_remap", "config_and_catalog", "summon_and_reiryoku",
        "proxy_morph_controller", "soul_core_stat_scaler", "loadout_store",
        "owned_soul_core_inventory", "gs_skill_revival", "burst_counter_controller",
    ]
    unit_paths = [str(SRC / "src" / f"{u}.cpp") for u in units]
    counter_exe = counter_dir / "counter-test.exe"
    rc, out = run_cmd(
        [
            cl, "/nologo", "/DYMR_P2_BURST_STANDALONE", "/DYMR_P2_RELATED", "/std:c++latest",
            "/MP2", "/utf-8", "/EHsc", "/MT", "/O2", "/Gy", "/Gw", "/W4", "/WX",
            "/I" + str(counter_dir), "/I" + str(SRC / "src"), "/I" + str(SRC / "third_party"),
            str(SRC / "tests" / "test_p2_burst.cpp"),
            *unit_paths,
            f"/Fe:{counter_exe}", "/link", "/OPT:REF",
        ],
        counter_dir, env, TEST_OUT / "counter_related-build.log",
    )
    if rc != 0:
        print(f"[FAIL BUILD] counter_related\n{out[-1500:]}", flush=True)
        raise RuntimeError("counter_related build failed")
    rc, out = run_cmd([counter_exe, "--related"], counter_dir, env, TEST_OUT / "counter_related.log")
    bad = [l.strip() for l in out.splitlines() if "[FAIL" in l or "FAILED:" in l]
    summ = parse_summary(out)
    print(f"[TEST] {'counter_related':24s} rc={rc} bad={len(bad)} | {summ}", flush=True)
    if rc != 0 or bad:
        print(out[-1500:], flush=True)
        raise RuntimeError("counter_related failed")
    results.append({"name": "counter_related", "rc": rc, "summary": summ, "log_sha256": sha256_file(TEST_OUT / "counter_related.log")})

    # 6. counter_visual (mirrors counter_visual/check.ps1 against our build_plugin/src)
    vis_dir = TEST_OUT / "counter_visual"
    vis_dir.mkdir(parents=True, exist_ok=True)
    end_idx = all_txt.index("// Bind only inside legacy Burst tests.")
    vis_fixture = all_txt[:end_idx].replace('#include "test_v3_ui_logic.hpp"', "") + "} // namespace\n"
    (vis_dir / "visual_fixture.hpp").write_text(vis_fixture, encoding="utf-8")
    vis_exe = vis_dir / "visual-test.exe"
    rc, out = run_cmd(
        [
            cl, "/nologo", "/std:c++latest", "/MP2", "/utf-8", "/EHsc", "/MT", "/O2", "/Gy", "/Gw", "/W4", "/WX",
            "/I" + str(vis_dir), "/I" + str(SRC / "src"), "/I" + str(SRC / "third_party"),
            str(SUITES / "test_burst_visual.cpp"),
            *unit_paths,
            f"/Fe:{vis_exe}", "/link", "/OPT:REF",
        ],
        vis_dir, env, TEST_OUT / "counter_visual-build.log",
    )
    if rc != 0:
        print(f"[FAIL BUILD] counter_visual\n{out[-1500:]}", flush=True)
        raise RuntimeError("counter_visual build failed")
    rc, out = run_cmd([vis_exe], vis_dir, env, TEST_OUT / "counter_visual.log")
    bad = [l.strip() for l in out.splitlines() if "[FAIL" in l or "FAILED:" in l]
    summ = parse_summary(out)
    print(f"[TEST] {'counter_visual':24s} rc={rc} bad={len(bad)} | {summ}", flush=True)
    if rc != 0 or bad:
        print(out[-1500:], flush=True)
        raise RuntimeError("counter_visual failed")
    results.append({"name": "counter_visual", "rc": rc, "summary": summ, "log_sha256": sha256_file(TEST_OUT / "counter_visual.log")})

    # 7. NEW Unified C1+P2 Suite (Decision #1 + Decision #2 + Track 2 Cost Receipt)
    compile_and_run("test_c1_p2_unified", CHECKS / "test_c1_p2_unified.cpp", bin_dir)

    # 8. Deterministic /Brepro rebuild check in separate clean directory
    repro_bld = ROOT / "build_repro"
    if repro_bld.exists():
        shutil.rmtree(repro_bld)
    repro_out = repro_bld / "out"
    rc, out = run_cmd(
        [
            CMAKE, "-S", SRC, "-B", repro_bld, "-G", "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_PROJECT_INCLUDE=" + (ROOT / "ninja-local.cmake").as_posix(),
            "-DCMAKE_MAKE_PROGRAM=" + NINJA.as_posix(),
            "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE:STRING=/INCREMENTAL:NO /Brepro",
            "-DYMR_OUT_DIR=" + repro_out.as_posix(),
        ],
        ROOT, env, TEST_OUT / "repro-configure.log",
    )
    if rc != 0:
        raise RuntimeError(f"repro configure failed:\n{out[-1500:]}")
    rc, out = run_cmd([CMAKE, "--build", repro_bld, "--parallel", "4", "--target", "YokaiMorphRevival"],
                      ROOT, env, TEST_OUT / "repro-build.log")
    if rc != 0:
        raise RuntimeError(f"repro build failed:\n{out[-1500:]}")
    repro_sha = sha256_file(repro_out / "YokaiMorphRevival.dll")
    if repro_sha != dll_sha:
        raise RuntimeError(f"Non-deterministic DLL build: {dll_sha} vs {repro_sha}")
    print(f"[REPRO] Second clean build DLL SHA-256 MATCHES byte-for-byte: {repro_sha}", flush=True)

    summary_json = {
        "dll_path": str(dll_path),
        "dll_sha256": dll_sha,
        "dll_size_bytes": dll_path.stat().st_size,
        "repro_deterministic": True,
        "suites": results,
    }
    (TEST_OUT / "test_summary.json").write_text(json.dumps(summary_json, indent=2) + "\n", encoding="utf-8")
    print("[ALL TESTS PASSED]", flush=True)


if __name__ == "__main__":
    main()
