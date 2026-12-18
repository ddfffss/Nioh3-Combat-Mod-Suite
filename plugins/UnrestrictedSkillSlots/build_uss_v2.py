#!/usr/bin/env python3
"""Reproducible double-build (/W4 /WX /MT /Brepro) and full 4-mode offline test runner
for UnrestrictedSkillSlots.dll v3.2.0 (v2.0.0-beta1, Steam Nioh 3 v3.0.1.0 / DLC2).

Writes strictly inside DLC2_v301/build/uss_v2/.
"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
PROJECT = HERE / "project"
TOOLCHAIN_PROBE = HERE / "toolchain-probe.cmake"
GEN_TABLES_PY = HERE / "scripts" / "gen_v2_tables.py"

TEXT_BIN = ROOT / r"DLC2_v301\runtime_code_v302\text.bin"
RDATA_BIN = ROOT / r"DLC2_v301\runtime_code_v302\rdata.bin"
VANILLA_ARCH_DIR = ROOT / r"DLC2_v301\baseline\v301_vanilla\archive"
PAIRING_V2_JSON = ROOT / r"DLC2_v301\build\arch_03_08_17_v2\uss_v2_pairing.json"
GATE_FIXTURE_570 = HERE / "01-570-gates.bin"

VS_BAT = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat")
CMAKE_EXE = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe")
NINJA_EXE = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe")

sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改" / "verify"))
from independent_parsers import LfmbArchive

GROUND_CMDS = {3, 5, 6, 7, 14, 17, 21, 24, 26, 27, 35, 36, 40, 44, 49}
AIR_CMDS = {29, 52, 53, 54}
ADD_GROUND_22 = {0x877D, 0x59BF, 0x2A40, 0xCA39, 0xA78C}
ADD_GROUND_45 = {0x1C9C, 0x8490, 0xAF4A, 0xB5C1}
STAFF_GROUND_SIDS = {
    0xF17A, 0xF190, 0xF191, 0xF192, 0xF195, 0xF196, 0xF197, 0xF198,
    0xF199, 0xF19A, 0xF19C, 0xF19B, 0xF19D, 0xF19E, 0xF19F,
}


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def load_vs_env(cwd: Path) -> dict[str, str]:
    assert VS_BAT.is_file(), f"Missing {VS_BAT}"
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


def clean_dir(p: Path) -> None:
    if p.exists():
        shutil.rmtree(p)
    p.mkdir(parents=True, exist_ok=True)


def build_once(label: str) -> tuple[Path, Path]:
    bdir = HERE / f"build_{label}"
    odir = HERE / f"out_{label}"
    clean_dir(bdir)
    clean_dir(odir)
    env = load_vs_env(bdir)

    cfg_cmd = [
        str(CMAKE_EXE),
        "-G", "Ninja",
        f"-DCMAKE_MAKE_PROGRAM={NINJA_EXE}",
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_PROJECT_INCLUDE={TOOLCHAIN_PROBE}",
        f"-DUSS_OUT_DIR={odir}",
        "-S", str(PROJECT),
        "-B", str(bdir),
    ]
    print(f"[{label}] Configuring CMake/Ninja...")
    cfg = subprocess.run(cfg_cmd, cwd=bdir, env=env, capture_output=True, text=True)
    (bdir / "configure.log").write_text(cfg.stdout + "\n" + cfg.stderr, encoding="utf-8")
    if cfg.returncode != 0:
        print(cfg.stdout)
        print(cfg.stderr)
        raise SystemExit(f"Configure failed for {label}")

    bld_cmd = [str(CMAKE_EXE), "--build", str(bdir)]
    print(f"[{label}] Building all targets (/W4 /WX /MT /Brepro)...")
    bld = subprocess.run(bld_cmd, cwd=bdir, env=env, capture_output=True, text=True)
    (bdir / "compile.log").write_text(bld.stdout + "\n" + bld.stderr, encoding="utf-8")
    if bld.returncode != 0:
        print(bld.stdout)
        print(bld.stderr)
        raise SystemExit(f"Build failed for {label}")

    return bdir, odir


def compress_lfmb_entry(raw: bytes) -> bytes:
    out = bytearray()
    pos = 0
    while pos < len(raw):
        chunk = raw[pos : pos + 0x4000]
        pos += len(chunk)
        z = zlib.compress(chunk, 9)
        if len(z) < len(chunk):
            hdr = 0x8000 | len(z)
            payload = z
        else:
            hdr = len(chunk)
            payload = chunk
        blk = struct.pack("<I", hdr) + payload
        pad = (-len(blk)) & 0xF
        out += blk + b"\x00" * pad
    return bytes(out)


def rewrite_lfmb_with_entry(src_arc: Path, dst_dir: Path, entry_idx: int, new_raw: bytes, is_comp: int) -> None:
    """Create a structurally valid LFMB archive_03.bin + load_inf_03.bin with one entry replaced."""
    src_bytes = src_arc.read_bytes()
    magic, res, cnt, _total, align = struct.unpack_from("<4sIQQQ", src_bytes, 0)
    assert magic == b"LFMB" and res == 0 and align == 0x1000
    toc = [struct.unpack_from("<QQQQ", src_bytes, 32 + i * 32) for i in range(cnt)]

    new_payload = compress_lfmb_entry(new_raw) if is_comp else new_raw
    hdr_size = 32 + cnt * 32
    cur = (hdr_size + 0xFFF) & ~0xFFF

    new_toc = []
    chunks = []
    li_entries = []
    for i, (off, uncomp, comp, isc) in enumerate(toc):
        if i == entry_idx:
            data = new_payload
            u_sz, c_sz, c_flag = len(new_raw), len(new_payload), is_comp
        else:
            data = src_bytes[off : off + comp]
            u_sz, c_sz, c_flag = uncomp, comp, isc
        cur = (cur + 0xFFF) & ~0xFFF
        new_toc.append((cur, u_sz, c_sz, c_flag))
        chunks.append((cur, data))
        li_entries.append((i, u_sz, c_flag))
        cur += c_sz
    total_size = (cur + 0xFFF) & ~0xFFF

    out = bytearray(total_size)
    struct.pack_into("<4sIQQQ", out, 0, b"LFMB", 0, cnt, total_size, 0x1000)
    for i, row in enumerate(new_toc):
        struct.pack_into("<QQQQ", out, 32 + i * 32, *row)
    for off, data in chunks:
        out[off : off + len(data)] = data

    (dst_dir / "archive").mkdir(parents=True, exist_ok=True)
    (dst_dir / "plugins").mkdir(parents=True, exist_ok=True)
    (dst_dir / "archive" / "archive_03.bin").write_bytes(bytes(out))
    li = bytearray(struct.pack("<I", cnt))
    for rec in li_entries:
        li += struct.pack("<III", *rec)
    (dst_dir / "archive" / "load_inf_03.bin").write_bytes(bytes(li))


def compute_expected_masks(
    table_bytes: bytes,
    katana_on: bool,
    staff_on: bool,
    original_count: int = 1191,
    stride: int = 196,
) -> tuple[bytes, list[int]]:
    """Return (stdin_masks_bytes, full_observed_masks_list)."""
    _, n = struct.unpack_from("<II", table_bytes, 0)
    assert len(table_bytes) == 8 + n * stride
    staff_base = original_count + (2 if katana_on else 0)
    stdin_masks: list[int] = []
    full_obs: list[int] = []
    for i in range(n):
        row = table_bytes[8 + i * stride : 8 + (i + 1) * stride]
        sid = struct.unpack_from("<H", row, 0x18)[0]
        src = struct.unpack_from("<H", row, 0x2C)[0]
        wep = row[0xAC]
        b8 = row[0xB8]
        native_bit = (1 << src) if 1 <= src < 64 else 0
        m = 0
        if (b8 & 1) == 0:
            stdin_masks.append(0)
            full_obs.append(native_bit)
            continue
        if staff_on and i >= staff_base:
            if sid in STAFF_GROUND_SIDS and wep == 16:
                for cmd in GROUND_CMDS:
                    if cmd != src:
                        m |= (1 << cmd)
            elif sid == 0xF1B4 and src == 22:
                m |= (1 << 22)
            elif sid == 0xF1B5 and src == 18:
                m |= (1 << 18)
            stdin_masks.append(m)
            full_obs.append(m | native_bit)
            continue
        if wep >= 16:
            stdin_masks.append(0)
            full_obs.append(native_bit)
            continue
        if katana_on and original_count <= i < original_count + 2:
            for cmd in GROUND_CMDS:
                if cmd != src:
                    m |= (1 << cmd)
            if i == original_count:
                for cmd in (37, 38, 39):
                    m |= (1 << cmd)
            stdin_masks.append(m)
            full_obs.append(m | native_bit)
            continue
        if i < original_count:
            if katana_on and wep == 0 and src != 21 and src != 26 and (src in GROUND_CMDS):
                for cmd in (37, 38, 39):
                    m |= (1 << cmd)
            if src in AIR_CMDS:
                for cmd in AIR_CMDS:
                    if cmd != src:
                        m |= (1 << cmd)
            elif src != 21 and src != 26 and (
                (src in GROUND_CMDS)
                or (src == 22 and sid in ADD_GROUND_22)
                or (src == 45 and sid in ADD_GROUND_45)
            ):
                for cmd in GROUND_CMDS:
                    if cmd != src:
                        m |= (1 << cmd)
        stdin_masks.append(m)
        full_obs.append(m | native_bit)
    return struct.pack(f"<{len(stdin_masks)}Q", *stdin_masks), full_obs


def stage_archive_fixture(src_arc_dir: Path, dst_root: Path) -> None:
    (dst_root / "archive").mkdir(parents=True, exist_ok=True)
    (dst_root / "plugins").mkdir(parents=True, exist_ok=True)
    shutil.copy2(src_arc_dir / "archive_03.bin", dst_root / "archive" / "archive_03.bin")
    shutil.copy2(src_arc_dir / "load_inf_03.bin", dst_root / "archive" / "load_inf_03.bin")


def main() -> None:
    # 0. Regenerate & cross-check katana22_ids.hpp against uss_v2_pairing.json
    print("Running scripts/gen_v2_tables.py ...")
    subprocess.run([sys.executable, "-B", str(GEN_TABLES_PY)], check=True)
    pv2 = json.loads(PAIRING_V2_JSON.read_text(encoding="utf-8"))

    # 1. Double-build reproducibility test
    bdir_a, odir_a = build_once("A")
    bdir_b, odir_b = build_once("B")

    dll_a = odir_a / "UnrestrictedSkillSlots.dll"
    dll_b = odir_b / "UnrestrictedSkillSlots.dll"
    sha_a = sha256_file(dll_a)
    sha_b = sha256_file(dll_b)
    print(f"build_A DLL: {dll_a.stat().st_size:,} B  SHA-256 = {sha_a}")
    print(f"build_B DLL: {dll_b.stat().st_size:,} B  SHA-256 = {sha_b}")
    assert dll_a.read_bytes() == dll_b.read_bytes(), "REPRODUCIBILITY FAILURE: build_A != build_B!"
    print("PASS /Brepro double-build: build_A == build_B 100% byte-identical!")

    # Stage canonical payload
    payload_plugins = HERE / "payload" / "plugins"
    payload_plugins.mkdir(parents=True, exist_ok=True)
    payload_dll = payload_plugins / "UnrestrictedSkillSlots.dll"
    shutil.copy2(dll_a, payload_dll)
    assert sha256_file(payload_dll) == sha_a

    # 2. Verify PE exports and static CRT dependencies with dumpbin
    env = load_vs_env(bdir_a)
    dumpbin = next(Path(q) / "dumpbin.exe" for q in env["PATH"].split(";") if q and (Path(q) / "dumpbin.exe").is_file())
    exports = subprocess.check_output([str(dumpbin), "/nologo", "/exports", str(payload_dll)], env=env, text=True)
    deps = subprocess.check_output([str(dumpbin), "/nologo", "/dependents", str(payload_dll)], env=env, text=True)
    (HERE / "exports.log").write_text(exports, encoding="utf-8")
    (HERE / "dependents.log").write_text(deps, encoding="utf-8")
    assert exports.count("nioh3_plugin_initialize") == 1, f"Unexpected exports:\n{exports}"
    for bad_dep in ("VCRUNTIME", "MSVCP", "api-ms-win-crt", "ucrtbase"):
        assert bad_dep.lower() not in deps.lower(), f"Dynamic CRT dependency {bad_dep} found:\n{deps}"
    assert "KERNEL32.dll" in deps, f"Expected KERNEL32.dll in dependents:\n{deps}"
    print("PASS PE audit: 1 export (nioh3_plugin_initialize), KERNEL32.dll only (/MT).")

    # 3. Stage all 5 valid real archive_03 fixtures + 5 surgical negative fixtures + real 01[570] gates
    stage = HERE / "test_stage"
    clean_dir(stage)
    assert GATE_FIXTURE_570.is_file() and GATE_FIXTURE_570.stat().st_size == 40192
    shutil.copy2(GATE_FIXTURE_570, stage / "01-570-gates.bin")

    mode_dirs = {
        "mode_00_vanilla": VANILLA_ARCH_DIR,
        "mode_00_active":  (ROOT / pv2["fixtures"]["00_vanilla_active"]["archive_03_rel"]).parent,
        "mode_01_katana":  (ROOT / pv2["fixtures"]["01_katana_only"]["archive_03_rel"]).parent,
        "mode_10_staff":   (ROOT / pv2["fixtures"]["10_staff_only"]["archive_03_rel"]).parent,
        "mode_11_both":    (ROOT / pv2["fixtures"]["11_both"]["archive_03_rel"]).parent,
    }
    for name, src_dir in mode_dirs.items():
        stage_archive_fixture(src_dir, stage / name)

    # Negative 1: 1-bit flipped in 03[351] row 500 inside a valid LFMB
    raw_00_351 = bytearray(LfmbArchive(stage / "mode_00_active" / "archive" / "archive_03.bin").decompress_entry(351))
    raw_00_351[8 + 500 * 196 + 0x18] ^= 1
    rewrite_lfmb_with_entry(
        stage / "mode_00_active" / "archive" / "archive_03.bin",
        stage / "neg_corrupt_row351",
        351,
        bytes(raw_00_351),
        1,
    )

    # Negative 2: load_inf_03.bin mismatch on entry 351 uncomp_size
    stage_archive_fixture(mode_dirs["mode_11_both"], stage / "neg_bad_load_inf")
    li_bad = bytearray((stage / "neg_bad_load_inf" / "archive" / "load_inf_03.bin").read_bytes())
    old_u = struct.unpack_from("<I", li_bad, 4 + 351 * 12 + 4)[0]
    struct.pack_into("<I", li_bad, 4 + 351 * 12 + 4, old_u + 1)
    (stage / "neg_bad_load_inf" / "archive" / "load_inf_03.bin").write_bytes(bytes(li_bad))

    # Negative 3: Staff mode 10 with 1-bit mutated 03[559] row 19
    raw_559 = bytearray(LfmbArchive(stage / "mode_10_staff" / "archive" / "archive_03.bin").decompress_entry(559))
    raw_559[8 + 19 * 28] ^= 1
    rewrite_lfmb_with_entry(
        stage / "mode_10_staff" / "archive" / "archive_03.bin",
        stage / "neg_bad_559",
        559,
        bytes(raw_559),
        0,
    )

    # Negative 4: Staff mode 11 with 1-bit mutated 03[1178] row 23
    raw_1178 = bytearray(LfmbArchive(stage / "mode_11_both" / "archive" / "archive_03.bin").decompress_entry(1178))
    raw_1178[8 + 23 * 128 + 32] ^= 1
    rewrite_lfmb_with_entry(
        stage / "mode_11_both" / "archive" / "archive_03.bin",
        stage / "neg_bad_1178",
        1178,
        bytes(raw_1178),
        0,
    )

    # Negative 5: 1535 archive entries paired with 1191-row 03[351] (must reject!)
    raw_00_clean = LfmbArchive(stage / "mode_00_active" / "archive" / "archive_03.bin").decompress_entry(351)
    rewrite_lfmb_with_entry(
        stage / "mode_10_staff" / "archive" / "archive_03.bin",
        stage / "neg_bad_entry_count",
        351,
        raw_00_clean,
        1,
    )

    # 4. Run ALL offline test executables across ALL 4 modes + negatives!
    results: dict[str, object] = {}

    def run_test(
        name: str,
        cmd: list[str],
        cwd: Path | None = None,
        stdin_bytes: bytes | None = None,
        expect_binary_stdout: bool = False,
    ):
        print(f"Running {name}...")
        p = subprocess.run(cmd, cwd=cwd or stage, input=stdin_bytes, capture_output=True)
        if p.returncode != 0:
            print(f"FAIL {name} (rc={p.returncode})")
            if not expect_binary_stdout:
                print(p.stdout.decode("utf-8", "replace"))
            print(p.stderr.decode("utf-8", "replace"))
            raise SystemExit(f"Test {name} failed")
        if expect_binary_stdout:
            results[name] = {"returncode": 0, "stdout_bytes": len(p.stdout)}
            print(f"  PASS {name} (binary stdout {len(p.stdout)} B)")
            return p.stdout
        out_txt = p.stdout.decode("utf-8", "replace").strip()
        results[name] = {"returncode": 0, "stdout": out_txt}
        print(f"  PASS {name}: {out_txt.splitlines()[-1] if out_txt else 'OK'}")
        return out_txt

    run_test("test_directory", [str(odir_a / "test_directory.exe")])
    run_test("test_scroll_callbacks", [str(odir_a / "test_scroll_callbacks.exe")])
    run_test("test_skill_scroll", [str(odir_a / "test_skill_scroll.exe"), str(TEXT_BIN)])
    run_test("test_staff_ui", [str(odir_a / "test_staff_ui.exe"), str(TEXT_BIN)])
    run_test(
        "test_layout_4mode",
        [
            str(odir_a / "test_layout.exe"),
            str(TEXT_BIN),
            str(stage / "mode_00_active"),
            str(stage / "mode_01_katana"),
            str(stage / "mode_10_staff"),
            str(stage / "mode_11_both"),
            str(stage / "neg_corrupt_row351"),
        ],
    )
    run_test("test_skill_menu_text", [str(odir_a / "test_skill_menu.exe"), str(TEXT_BIN)])

    # Test --rows on BOTH pure vanilla and 112-ActiveSlots 03[351]
    for label, dirname in [("pure_vanilla", "mode_00_vanilla"), ("active_112", "mode_00_active")]:
        tbl = LfmbArchive(stage / dirname / "archive" / "archive_03.bin").decompress_entry(351)
        m_bytes, _ = compute_expected_masks(tbl, katana_on=False, staff_on=False)
        run_test(
            f"test_skill_menu_rows_{label}",
            [str(odir_a / "test_skill_menu.exe"), "--rows"],
            stdin_bytes=tbl + m_bytes,
        )

    # Test --mode across ALL 5 valid real builds (00_vanilla, 00_active, 01, 10, 11) + invalid
    mode_matrix = [
        ("00_vanilla", "mode_00_vanilla", "00", False, False, 1191),
        ("00_active",  "mode_00_active",  "00", False, False, 1191),
        ("01_katana",  "mode_01_katana",  "01", True,  False, 1193),
        ("10_staff",   "mode_10_staff",   "10", False, True,  1214),
        ("11_both",    "mode_11_both",    "11", True,  True,  1216),
    ]
    for label, dirname, mode_arg, kat_on, stf_on, want_rows in mode_matrix:
        tbl = LfmbArchive(stage / dirname / "archive" / "archive_03.bin").decompress_entry(351)
        m_bytes, full_obs = compute_expected_masks(tbl, katana_on=kat_on, staff_on=stf_on)
        obs_bytes = run_test(
            f"test_skill_menu_mode_{label}",
            [str(odir_a / "test_skill_menu.exe"), "--mode", mode_arg],
            cwd=stage / dirname,
            stdin_bytes=tbl + m_bytes,
            expect_binary_stdout=True,
        )
        assert len(obs_bytes) == want_rows * 8
        got_obs = list(struct.unpack(f"<{want_rows}Q", obs_bytes))
        assert got_obs == full_obs, f"Observed mask mismatch in mode {label}!"

    # Negative mode test: corrupted archive_03 must emit ONLY native bits (0 ExtraMatch hits!)
    tbl_11 = LfmbArchive(stage / "mode_11_both" / "archive" / "archive_03.bin").decompress_entry(351)
    m_11, _ = compute_expected_masks(tbl_11, katana_on=True, staff_on=True)
    obs_inv = run_test(
        "test_skill_menu_mode_invalid",
        [str(odir_a / "test_skill_menu.exe"), "--mode", "invalid"],
        cwd=stage / "neg_corrupt_row351",
        stdin_bytes=tbl_11 + m_11,
        expect_binary_stdout=True,
    )
    assert len(obs_inv) == 1216 * 8
    got_inv = list(struct.unpack("<1216Q", obs_inv))
    for i in range(1216):
        src = struct.unpack_from("<H", tbl_11, 8 + i * 196 + 0x2C)[0]
        want_nat = (1 << src) if 1 <= src < 64 else 0
        assert got_inv[i] == want_nat, f"Invalid mode leaked extra bits on row {i}: {got_inv[i]:#x} != {want_nat:#x}"

    # Clean smoke_test dir next to odir_a before running test_slot_filter
    smoke_dir = odir_a / "smoke_test"
    if smoke_dir.exists():
        shutil.rmtree(smoke_dir)
    run_test(
        "test_slot_filter_4mode_and_flying_monkey",
        [str(odir_a / "test_slot_filter.exe"), str(stage)],
        cwd=stage,
    )

    receipt = {
        "schema_version": "2.0.0",
        "game_version": "3.0.2.0",
        "plugin": "UnrestrictedSkillSlots.dll",
        "plugin_version": "3.2.0",
        "image_size": "0x567B000",
        "text_bin_sha256": sha256_file(TEXT_BIN),
        "rdata_bin_sha256": sha256_file(RDATA_BIN),
        "pairing_v2_json_sha256": sha256_file(PAIRING_V2_JSON),
        "gate_fixture_01_570_sha256": sha256_file(GATE_FIXTURE_570),
        "supported_modes": {
            "00_vanilla_only": {"rows": 1191, "entries": 1534, "katana": False, "staff": False, "accepts_pure_vanilla_and_112_active": True},
            "01_katana_only":  {"rows": 1193, "entries": 1534, "katana": True,  "staff": False},
            "10_staff_only":   {"rows": 1214, "entries": 1535, "katana": False, "staff": True},
            "11_both":         {"rows": 1216, "entries": 1535, "katana": True,  "staff": True},
        },
        "verified_fixtures_sha256": {
            k: {
                "archive_03_sha256": sha256_file(stage / k / "archive" / "archive_03.bin"),
                "load_inf_03_sha256": sha256_file(stage / k / "archive" / "load_inf_03.bin"),
            }
            for k in mode_dirs
        },
        "dll_size": payload_dll.stat().st_size,
        "dll_sha256_build_A": sha_a,
        "dll_sha256_build_B": sha_b,
        "brepro_byte_identical": sha_a == sha_b,
        "payload_dll": str(payload_dll.relative_to(ROOT)),
        "hook_counts": {
            "core_combat": 2,
            "skill_menu": 8,
            "skill_scroll": 5,
            "staff_ui_when_staff_enabled": 53,
            "total_midhooks_non_staff_modes": 15,
            "total_midhooks_staff_modes": 68,
        },
        "offline_tests": results,
        "live_game_verified": False,
    }
    (HERE / "build_receipt.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")
    print("\nALL v3.2.0 BUILDS AND 4-MODE + FLYING MONKEY OFFLINE TESTS PASSED! Wrote build_receipt.json.")


if __name__ == "__main__":
    main()
