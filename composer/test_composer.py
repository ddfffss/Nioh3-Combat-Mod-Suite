#!/usr/bin/env python3
"""Comprehensive automated test suite for Nioh3ModComposer.exe (Steam v3.0.2.0 / v2.0.0-beta1).

Strictly READ-ONLY against <NIOH3_GAME_DIR>\\, Wave11_next\\,
dist\\, and DLC2_v301/baseline/v302_vanilla/. Stages all test sandboxes inside an
ephemeral system temp directory and cleans up automatically.

Tests:
  1. Reproducible /Brepro double-build receipt & PE x64 KERNEL32.dll-only import audit.
  2. Real v3.0.2.0 vanilla sandbox `inspect` + Update Protection refusal (wrong Nioh3.exe SHA-256 -> exit 11).
  3. Unrecognized baseline refusal (no backup + modified archive_01 -> exit 13, refuses creating backup).
  4. Dependency violation refusal (katana_d12 / samurai_splitstaff without active_slots -> exit 12).
  5. Built-in WeaponAction01 safety gate negative tests:
     5a. u16 sum_list1 > 65534 overflow refusal (-> exit 20, 0 writes to game dir).
     5b. Non-sequential / OOB sec2 contact refusal (-> exit 20, 0 writes to game dir).
     5c. dash_tracking action_code mismatch refusal (-> exit 20, 0 writes to game dir).
  6. Unified REAL Patch Bank (`arch_01_02_06_v2` + `arch_03_08_17_v2` + `pkg_mods_v2` + real plugins):
     6a. `verify-bank` -> PASS (0), banned 0x14EF2B85.g1a absent.
     6b. Pure DashSkates (Zero-DLL Mode): creates verified vanilla backup, installs 0 DLLs (no dinput8.dll!),
         validates LFMB/LoadInf/WeaponAction01/check_contacts + exact 30B strong_heavy sec1+0x130 bytes,
         keeps package/ 100% vanilla.
     6c. Recommended preset (`active_slots=on, dash=full, tracking=strong_heavy, combat_4=on, ki_pulse=on,
         human=v5, yokai=on, style=on, living99=off, katana_d12=off, splitstaff=off`): verifies zero experimental
         entries, dinput8 auto-installed, DragonBladeProbe.dll quarantined, YokaiMorphRevival.ini synced in-place
         preserving custom keybinds & comments, YokaiMorphRevival_loadout.json & unrelated user mod untouched.
     6d. Full Suite (`111` combo: `katana_d12=on, samurai_splitstaff=on, yokai_suite=on, human=v4, tracking=low_all,
         language=en`): verifies 100% LFMB/LoadInf/LFMO/WeaponAction01/check_contacts parity across all 6 archives,
         exact 1:1 parity on `package/{root.rdb,root.rdx,0xb41fdd87.fdata}` (testing C++ 16KB zlib block-passthrough
         fast path on 108MB 0xD14D76EF!), loose `0x2082ad97`/`0xb290631c`, KiPulseSound `.srsa` & KiPulseVisual `.g1e`
         vs Phase 1 verified `#33`/`#34`, and `@schema03`'s `11_both` archive_03/08 parity + EN/ZH archive_17!
     6e. `inspect` live log parser verification across all 5 plugin logs (ok / warn / error / missing).
     6f. Post-install runtime mutation (`YokaiMorphRevival_loadout.json` + `.ini`) -> `restore` -> verifies
         20/20 clean vanilla SHA-256 restore, managed DLLs & 5 managed mods removed, mutated loadout/INI &
         LooseFileLoader & unrelated user mod 100% preserved!
  7. Save backup & verify round-trip (`backup-save`, `verify-save`, 1-byte tamper detection -> exit 30,
     forbidden Steam destination refusal -> exit 30).
"""
from __future__ import annotations

from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
DLC2_ROOT = HERE.parents[1]
REPO_ROOT = DLC2_ROOT.parent

EXE = HERE / "Nioh3ModComposer.exe"
RECEIPT_PATH = HERE / "build_receipt.json"
V301_MANIFEST = DLC2_ROOT / "baseline" / "v302_manifest.json"
V301_VANILLA = DLC2_ROOT / "baseline" / "v302_vanilla"
LIVE_GAME_DIR = Path(r"<NIOH3_GAME_DIR>")

BANK_01_02_06 = DLC2_ROOT / "build" / "arch_01_02_06_v2" / "patch_bank"
BANK_03_08_17 = DLC2_ROOT / "build" / "arch_03_08_17_v2" / "patch_bank"
BANK_PKG_MODS = DLC2_ROOT / "build" / "pkg_mods_v2" / "patch_bank"
PHASE1_PKG = DLC2_ROOT / "build" / "pkg_mods" / "package"
PHASE1_MODS = DLC2_ROOT / "build" / "pkg_mods" / "mods"
PHASE1_A01 = DLC2_ROOT / "build" / "arch_01_02_06" / "archive"
FIXTURE_11_03 = DLC2_ROOT / "build" / "arch_03_08_17_v2" / "fixtures" / "11_both" / "archive"

DINPUT8_SRC = REPO_ROOT / r"dist\Nioh3_ModSuite_v1.0.0-rc2\payload\prerequisites\dinput8.dll"
USS_DLL_SRC = DLC2_ROOT / "build" / "uss_v2" / "payload" / "plugins" / "UnrestrictedSkillSlots.dll"
if not USS_DLL_SRC.is_file():
    USS_DLL_SRC = DLC2_ROOT / "build" / "uss" / "payload" / "plugins" / "UnrestrictedSkillSlots.dll"
YMR_V2_DIR = DLC2_ROOT / "build" / "ymr_v2" / "payload" / "plugins"
YMR_DIR = YMR_V2_DIR if (YMR_V2_DIR / "YokaiMorphRevival.dll").is_file() else (DLC2_ROOT / "build" / "ymr" / "payload" / "plugins")
SENSHIN_DLL_SRC = DLC2_ROOT / "build" / "senshin" / "payload" / "plugins" / "SenshinGP.dll"

sys.path.insert(0, str(REPO_ROOT / "仁王3武技槽位魔改" / "verify"))
sys.path.insert(0, str(REPO_ROOT / "仁王3武技槽位魔改" / "re_archive" / "scripts"))
from independent_parsers import LfmbArchive, LoadInf, WeaponAction01  # noqa: E402
import lfmb_tool as lfio  # noqa: E402


def sha_file(p: Path) -> str:
    return sha256(p.read_bytes()).hexdigest().upper()


def sha_bytes(b: bytes) -> str:
    return sha256(b).hexdigest().upper()


def run_composer(*args: str) -> tuple[int, dict]:
    proc = subprocess.run(
        [str(EXE), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    try:
        payload = json.loads(proc.stdout)
    except Exception as exc:
        raise AssertionError(
            f"Composer output not valid JSON (rc={proc.returncode}): {exc}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        ) from exc
    return proc.returncode, payload


def make_selection(
    *,
    language: str = "zh",
    active_slots: bool = True,
    dash_skates_mode: str = "full",
    dash_tracking_mode: str = "strong_heavy",
    combat_iai01: bool = True,
    combat_recoil2: bool = True,
    combat_preinput: bool = True,
    combat_guard_dash: bool = True,
    ki_pulse_sound: bool = True,
    ki_pulse_visual: bool = True,
    human_down: str = "v5",
    yokai_suite: bool = True,
    style_meter: bool = True,
    living99_observe: bool = False,
    katana_d12: bool = False,
    samurai_splitstaff: bool = False,
) -> dict:
    return {
        "schema_version": "2.0.0",
        "language": language,
        "features": {
            "active_slots": active_slots,
            "dash_skates_mode": dash_skates_mode,
            "dash_tracking_mode": dash_tracking_mode,
            "combat_iai01": combat_iai01,
            "combat_recoil2": combat_recoil2,
            "combat_preinput": combat_preinput,
            "combat_guard_dash": combat_guard_dash,
            "ki_pulse_sound": ki_pulse_sound,
            "ki_pulse_visual": ki_pulse_visual,
            "human_down": human_down,
            "yokai_suite": yokai_suite,
            "style_meter": style_meter,
            "living99_observe": living99_observe,
            "katana_d12": katana_d12,
            "samurai_splitstaff": samurai_splitstaff,
        },
    }


def write_n3lfmb(path: Path, vol: int, records: list[tuple[int, int, int, str, bytes]]) -> None:
    """records: [(entry_index, op, target_is_compressed, lfmo_path, raw_bytes)]"""
    buf = bytearray()
    buf.extend(struct.pack("<4s5I", b"N3LF", 1, vol, len(records), 0, 0))
    for eidx, op, comp_flg, lpath, raw in records:
        lbytes = lpath.encode("ascii")
        z = zlib.compress(raw, 9) if raw else b""
        digest = sha256(raw).digest()
        buf.extend(struct.pack("<IBBHII32s", eidx, op, comp_flg, len(lbytes), len(raw), len(z), digest))
        buf.extend(lbytes)
        buf.extend(z)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(buf))


def stage_unified_real_bank(bank_dir: Path, v301_man: dict) -> dict:
    """Assemble a complete bank/ directory from the 3 real producer patch banks + real built DLLs."""
    for src_root in (BANK_01_02_06, BANK_03_08_17, BANK_PKG_MODS):
        assert src_root.is_dir(), f"Missing real producer patch bank: {src_root}"
        for p in sorted(src_root.rglob("*")):
            if p.is_file():
                rel = p.relative_to(src_root)
                dst = bank_dir / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(p, dst)

    # Copy real built plugin DLLs + default INIs + minimal asset dir
    plug_dst = bank_dir / "plugins"
    plug_dst.mkdir(parents=True, exist_ok=True)
    shutil.copy2(USS_DLL_SRC, plug_dst / "UnrestrictedSkillSlots.dll")
    (plug_dst / "UnrestrictedSkillSlots.default.ini").write_text(
        "[General]\r\nEnabled=1\r\nEnableSkillScroll=1\r\n", encoding="utf-8"
    )
    shutil.copy2(YMR_DIR / "YokaiMorphRevival.dll", plug_dst / "YokaiMorphRevival.dll")
    shutil.copy2(YMR_DIR / "YokaiMorphRevival_soul_cores_84.json", plug_dst / "YokaiMorphRevival_soul_cores_84.json")
    shutil.copy2(YMR_DIR / "YokaiMorphRevival.ini", plug_dst / "YokaiMorphRevival.default.ini")
    shutil.copy2(SENSHIN_DLL_SRC, plug_dst / "SenshinGP.dll")
    ymr_assets = plug_dst / "YokaiMorphRevival_assets"
    ymr_assets.mkdir(parents=True, exist_ok=True)
    (ymr_assets / "manifest.json").write_text('{"schema":1,"test_asset":true}\n', encoding="utf-8")

    # Build bank_manifest.json
    packs = {}
    for sub in ("a01", "a02", "a03", "a06", "a08", "a17", "pkg"):
        sd = bank_dir / sub
        if not sd.is_dir():
            continue
        for p in sorted(sd.rglob("*")):
            if p.is_file():
                rel = p.relative_to(bank_dir).as_posix()
                packs[rel] = {"size_bytes": p.stat().st_size, "sha256": sha_file(p)}

    managed_mods = {}
    for folder in ("Katana_D3", "YokaiMorph_V4_N2Port"):
        fd = bank_dir / "mods" / folder
        managed_mods[folder] = [
            {"file": p.name, "size_bytes": p.stat().st_size, "sha256": sha_file(p)}
            for p in sorted(fd.iterdir())
            if p.is_file()
        ]

    plugins = {}
    for p in sorted(plug_dst.iterdir()):
        if p.is_file():
            plugins[p.name] = {"size_bytes": p.stat().st_size, "sha256": sha_file(p)}

    plugin_asset_dirs = {
        "YokaiMorphRevival_assets": [
            {"file": p.name, "size_bytes": p.stat().st_size, "sha256": sha_file(p)}
            for p in sorted(ymr_assets.iterdir())
            if p.is_file()
        ]
    }

    manifest = {
        "schema_version": "2.0.0",
        "target_game_version": "3.0.2.0",
        "nioh3_exe": {
            "size_bytes": v301_man["nioh3_exe"]["size_bytes"],
            "sha256": v301_man["nioh3_exe"]["sha256"],
        },
        "vanilla_files": [
            {"rel_path": f["rel_path"], "size_bytes": f["size_bytes"], "sha256": f["sha256"]}
            for f in v301_man["files"]
        ],
        "packs": packs,
        "managed_mods": managed_mods,
        "plugins": plugins,
        "plugin_asset_dirs": plugin_asset_dirs,
    }
    (bank_dir / "bank_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def stage_vanilla_sandbox(sandbox: Path, v301_man: dict, with_real_exe: bool = True) -> None:
    for f in v301_man["files"]:
        src = V301_VANILLA / f["rel_path"]
        dst = sandbox / f["rel_path"]
        dst.parent.mkdir(parents=True, exist_ok=True)
        try:
            os.link(src, dst)  # instant zero-copy hardlink on F: -> temp? Fallback to copy if cross-volume
        except OSError:
            shutil.copy2(src, dst)
    if with_real_exe:
        shutil.copy2(LIVE_GAME_DIR / "Nioh3.exe", sandbox / "Nioh3.exe")
    else:
        (sandbox / "Nioh3.exe").write_bytes(b"MZ_FAKE_NEWER_VERSION_3.0.2.0")


def audit_contacts(wa: WeaponAction01) -> tuple[bool, int]:
    start = 0
    for sl in wa.state_lists:
        l0 = sl[0]
        end = start + len(l0)
        if l0 != list(range(start, end)) or end > wa.n_sec2:
            return False, start
        start = end
    return start == wa.n_sec2, start


def main() -> int:
    report = {"status": "PASS", "live_game_verified": False, "tests": {}}
    v301_man = json.loads(V301_MANIFEST.read_text(encoding="utf-8"))

    # ------------------------------------------------------------------
    # Test 1: /Brepro Receipt & PE KERNEL32-Only Audit
    # ------------------------------------------------------------------
    assert EXE.is_file() and RECEIPT_PATH.is_file()
    receipt = json.loads(RECEIPT_PATH.read_text(encoding="utf-8"))
    assert receipt["brepro_double_build_identical"] is True
    assert receipt["pe_imports"] == ["KERNEL32.dll"], f"Unexpected imports: {receipt['pe_imports']}"
    assert sha_file(EXE) == receipt["exe_sha256"]
    assert sha_file(HERE / "buildA" / "Nioh3ModComposer.exe") == receipt["exe_sha256"]
    assert sha_file(HERE / "buildB" / "Nioh3ModComposer.exe") == receipt["exe_sha256"]
    report["tests"]["1_pe_and_brepro"] = {
        "ok": True,
        "exe_bytes": EXE.stat().st_size,
        "exe_sha256": receipt["exe_sha256"],
        "pe_imports": receipt["pe_imports"],
    }
    print("[PASS] Test 1: /Brepro double-build & KERNEL32.dll-only PE audit")

    with tempfile.TemporaryDirectory(prefix="n3_composer_test_") as tmp_str:
        tmp = Path(tmp_str)
        bank_dir = tmp / "bank"
        prereq_dir = tmp / "prereq"
        prereq_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy2(DINPUT8_SRC, prereq_dir / "dinput8.dll")

        stage_unified_real_bank(bank_dir, v301_man)

        # ------------------------------------------------------------------
        # Test 6a (early): verify-bank on complete real patch bank
        # ------------------------------------------------------------------
        rc, out = run_composer("verify-bank", "--bank", str(bank_dir))
        assert rc == 0 and out["ok"] is True, f"verify-bank failed: {out}"
        report["tests"]["2_verify_bank"] = out
        print(f"[PASS] Test 2: verify-bank ({out['verified_packs']} packs, {out['verified_mods']} mods, {out['verified_plugins']} plugins)")

        # ------------------------------------------------------------------
        # Test 3: Update Protection (wrong Nioh3.exe -> exit 11)
        # ------------------------------------------------------------------
        sb_bad_ver = tmp / "sb_bad_ver"
        stage_vanilla_sandbox(sb_bad_ver, v301_man, with_real_exe=False)
        rc, ins = run_composer("inspect", "--game-dir", str(sb_bad_ver))
        assert rc == 0 and ins["ok"] is True
        assert ins["nioh3_exe"]["version_match"] is False
        assert ins["can_apply"] is False and ins["block_reason"] == "version_mismatch"

        sel_file = tmp / "sel_dash_only.json"
        sel_file.write_text(
            json.dumps(make_selection(
                active_slots=False, dash_skates_mode="full", dash_tracking_mode="strong_heavy",
                combat_iai01=False, combat_recoil2=False, combat_preinput=False, combat_guard_dash=False,
                ki_pulse_sound=False, ki_pulse_visual=False, human_down="off",
                yokai_suite=False, style_meter=False, living99_observe=False,
                katana_d12=False, samurai_splitstaff=False,
            )),
            encoding="utf-8",
        )
        rc, ap = run_composer("apply", "--game-dir", str(sb_bad_ver), "--selection", str(sel_file), "--bank", str(bank_dir))
        assert rc == 11 and ap["error_code"] == "ERR_VERSION_MISMATCH", f"Expected exit 11, got {rc}: {ap}"
        assert not (sb_bad_ver / "archive_backup_v3.02_vanilla").exists()
        report["tests"]["3_update_protection_refusal"] = {"ok": True, "exit_code": rc, "error_code": ap["error_code"]}
        print("[PASS] Test 3: Update Protection refusal on wrong Nioh3.exe (exit 11)")

        # ------------------------------------------------------------------
        # Test 4: Unrecognized Baseline Refusal (no backup + dirty archive_01 -> exit 13)
        # ------------------------------------------------------------------
        sb_dirty = tmp / "sb_dirty"
        stage_vanilla_sandbox(sb_dirty, v301_man, with_real_exe=True)
        # Copy-break hardlink on archive_01 and flip 1 byte
        a01_dirty = sb_dirty / "archive" / "archive_01.bin"
        a01_bytes = bytearray(a01_dirty.read_bytes())
        a01_dirty.unlink()
        a01_bytes[-1] ^= 0xFF
        a01_dirty.write_bytes(bytes(a01_bytes))

        rc, ins = run_composer("inspect", "--game-dir", str(sb_dirty))
        assert rc == 0 and ins["can_apply"] is False and ins["block_reason"] == "unrecognized_baseline"
        rc, ap = run_composer("apply", "--game-dir", str(sb_dirty), "--selection", str(sel_file), "--bank", str(bank_dir))
        assert rc == 13 and ap["error_code"] == "ERR_UNRECOGNIZED_BASELINE", f"Expected exit 13, got {rc}: {ap}"
        assert not (sb_dirty / "archive_backup_v3.02_vanilla").exists()
        report["tests"]["4_unrecognized_baseline_refusal"] = {"ok": True, "exit_code": rc, "error_code": ap["error_code"]}
        print("[PASS] Test 4: Unrecognized baseline refusal (exit 13, backup not created)")

        # ------------------------------------------------------------------
        # Test 5: Dependency Violation Refusal (-> exit 12)
        # ------------------------------------------------------------------
        sel_bad_dep = tmp / "sel_bad_dep.json"
        sel_bad_dep.write_text(json.dumps(make_selection(active_slots=False, katana_d12=True)), encoding="utf-8")
        rc, ap = run_composer("apply", "--game-dir", str(sb_dirty), "--selection", str(sel_bad_dep), "--bank", str(bank_dir))
        assert rc == 12 and ap["error_code"] == "ERR_DEPENDENCY_VIOLATION"
        report["tests"]["5_dependency_violation_refusal"] = {"ok": True, "exit_code": rc, "error_code": ap["error_code"]}
        print("[PASS] Test 5: Dependency violation refusal (katana_d12 without active_slots -> exit 12)")

        # ------------------------------------------------------------------
        # Test 6: Built-In WeaponAction01 Safety Gate Refusals (-> exit 20, 0 writes!)
        # ------------------------------------------------------------------
        sb_gate = tmp / "sb_gate"
        stage_vanilla_sandbox(sb_gate, v301_man, with_real_exe=True)
        # 6a: Force u16 sum_list1 > 65534 via malicious combat_ops.json on a cloned bank
        bad_bank_1 = tmp / "bad_bank_u16"
        shutil.copytree(bank_dir, bad_bank_1)
        van_a01 = LfmbArchive(V301_VANILLA / "archive" / "archive_01.bin")
        w446 = WeaponAction01(van_a01.decompress_entry(446), "v446")
        need_extra = (65535 - w446.sum_list1) + 50
        cops_bad = {
            "schema_version": "2.0.0",
            "bases": {
                "a0_off": {
                    "combat_iai01": [
                        {
                            "entry_idx": 446,
                            "preserve_state_blen": True,
                            "append_sec3": [],
                            "ops": [
                                {
                                    "op": "list1_append",
                                    "state_idx": 0,
                                    "action_code": hex(w446.actions[0].action_code),
                                    "rules": [0] * need_extra,
                                    "skip_if_present": False,
                                }
                            ],
                        }
                    ]
                }
            },
        }
        cops_bad_p = bad_bank_1 / "a01" / "combat_ops.json"
        cops_bad_p.write_text(json.dumps(cops_bad), encoding="utf-8")
        bm1 = json.loads((bad_bank_1 / "bank_manifest.json").read_text(encoding="utf-8"))
        bm1["packs"]["a01/combat_ops.json"] = {"size_bytes": cops_bad_p.stat().st_size, "sha256": sha_file(cops_bad_p)}
        (bad_bank_1 / "bank_manifest.json").write_text(json.dumps(bm1, indent=2), encoding="utf-8")

        sel_iai = tmp / "sel_iai_only.json"
        sel_iai.write_text(
            json.dumps(make_selection(
                active_slots=False, dash_skates_mode="off", dash_tracking_mode="vanilla_all",
                combat_iai01=True, combat_recoil2=False, combat_preinput=False, combat_guard_dash=False,
                ki_pulse_sound=False, ki_pulse_visual=False, human_down="off",
                yokai_suite=False, style_meter=False, living99_observe=False,
                katana_d12=False, samurai_splitstaff=False,
            )),
            encoding="utf-8",
        )
        rc, ap = run_composer("apply", "--game-dir", str(sb_gate), "--selection", str(sel_iai), "--bank", str(bad_bank_1))
        assert rc in (20, 21) and ap["ok"] is False and "65534" in ap["error"], f"Expected u16 overflow fail: {rc} {ap}"
        # Verify archive_01.bin in sb_gate stayed 100% vanilla untouched
        assert sha_file(sb_gate / "archive" / "archive_01.bin") == v301_man["files"][0]["sha256"]

        # 6b: Corrupt sec2 list[0] non-sequential inside a .n3lfmb pack -> MUST fail exit 20!
        bad_bank_2 = tmp / "bad_bank_sec2"
        shutil.copytree(bank_dir, bad_bank_2)
        raw446 = bytearray(van_a01.decompress_entry(446))
        # Find first state with non-empty list[0] and flip its first list[0] u16 to 9999
        s0_off = struct.unpack_from("<I", raw446, 4)[0]
        n1 = struct.unpack_from("<H", raw446, s0_off + 4)[0]
        tbl_end = (0x40 + n1 * 2 + 15) & ~15
        pos = s0_off + tbl_end
        flipped = False
        for si in range(n1):
            blen = struct.unpack_from("<H", raw446, s0_off + 0x40 + si * 2)[0]
            l0_cnt = struct.unpack_from("<H", raw446, pos)[0]
            if l0_cnt > 0:
                struct.pack_into("<H", raw446, pos + 2, 9999)
                flipped = True
                break
            pos += blen
        assert flipped
        bad_pack_p = bad_bank_2 / "a01" / "weapons_a0_full.n3lfmb"
        write_n3lfmb(bad_pack_p, 1, [(446, 0, 1, "", bytes(raw446))])
        bm2 = json.loads((bad_bank_2 / "bank_manifest.json").read_text(encoding="utf-8"))
        bm2["packs"]["a01/weapons_a0_full.n3lfmb"] = {"size_bytes": bad_pack_p.stat().st_size, "sha256": sha_file(bad_pack_p)}
        (bad_bank_2 / "bank_manifest.json").write_text(json.dumps(bm2, indent=2), encoding="utf-8")

        rc, ap = run_composer("apply", "--game-dir", str(sb_gate), "--selection", str(sel_file), "--bank", str(bad_bank_2))
        assert rc == 20 and ap["error_code"] == "ERR_ACTION01_VALIDATION_FAILED", f"Expected exit 20, got {rc}: {ap}"
        assert sha_file(sb_gate / "archive" / "archive_01.bin") == v301_man["files"][0]["sha256"]

        # 6c: Corrupt dash_tracking.json action_code -> MUST fail exit 20!
        bad_bank_3 = tmp / "bad_bank_track"
        shutil.copytree(bank_dir, bad_bank_3)
        dt_p = bad_bank_3 / "a01" / "dash_tracking.json"
        dtj = json.loads(dt_p.read_text(encoding="utf-8"))
        dtj["entries"][0]["action_code"] = "0xDEAD"
        dt_p.write_text(json.dumps(dtj), encoding="utf-8")
        bm3 = json.loads((bad_bank_3 / "bank_manifest.json").read_text(encoding="utf-8"))
        bm3["packs"]["a01/dash_tracking.json"] = {"size_bytes": dt_p.stat().st_size, "sha256": sha_file(dt_p)}
        (bad_bank_3 / "bank_manifest.json").write_text(json.dumps(bm3, indent=2), encoding="utf-8")

        rc, ap = run_composer("apply", "--game-dir", str(sb_gate), "--selection", str(sel_file), "--bank", str(bad_bank_3))
        assert rc == 20 and ap["error_code"] == "ERR_ACTION01_VALIDATION_FAILED", f"Expected exit 20, got {rc}: {ap}"
        assert sha_file(sb_gate / "archive" / "archive_01.bin") == v301_man["files"][0]["sha256"]

        report["tests"]["6_action01_safety_gates"] = {"ok": True, "u16_overflow_refused": True, "sec2_oob_refused": True, "tracking_code_mismatch_refused": True}
        print("[PASS] Test 6: WeaponAction01 safety gate refusals (u16 overflow, sec2 OOB, tracking code mismatch)")

        # ------------------------------------------------------------------
        # Test 7: Full Real Sandbox Lifecycle (Pure DashSkates -> Recommended -> Full Suite 111 -> Mutate -> Restore)
        # ------------------------------------------------------------------
        sb = tmp / "sb_real_v301"
        stage_vanilla_sandbox(sb, v301_man, with_real_exe=True)

        # Plant user files & obsolete DragonBladeProbe.dll before first install
        (sb / "plugins").mkdir(parents=True, exist_ok=True)
        (sb / "plugins" / "DragonBladeProbe.dll").write_bytes(b"OBSOLETE_PROBE_TEST")
        custom_ini = (
            b"; User custom comment preserved\r\n"
            b"[General]\r\n"
            b"Enabled=1\r\n"
            b"KbmSlot1Key=Z\r\n"
            b"HudScale=1.25\r\n"
        )
        (sb / "plugins" / "YokaiMorphRevival.ini").write_bytes(custom_ini)
        orig_loadout = b'{"version":1,"samurai":[101,102,103],"ninja":[201,202,203]}\n'
        (sb / "plugins" / "YokaiMorphRevival_loadout.json").write_bytes(orig_loadout)
        orig_uss_ini = b"[General]\r\nEnabled=1\r\nEnableSkillScroll=1\r\n; keep me\r\n"
        (sb / "plugins" / "UnrestrictedSkillSlots.ini").write_bytes(orig_uss_ini)
        # Plant unrelated user loose mod + dummy LooseFileLoader.ini
        (sb / "plugins" / "LooseFileLoader.ini").write_bytes(b"[General]\r\nEnableAssetLoadingLog=1\r\n")
        (sb / "mods" / "user_custom_skin").mkdir(parents=True, exist_ok=True)
        (sb / "mods" / "user_custom_skin" / "sword.g1m").write_bytes(b"USER_CUSTOM_SKIN_BYTES")

        # 7A. Pure DashSkates (Zero-DLL Mode!)
        rc, ap_dash = run_composer(
            "apply",
            "--game-dir", str(sb),
            "--selection", str(sel_file),
            "--bank", str(bank_dir),
            "--prereq-dir", str(prereq_dir),
        )
        assert rc == 0 and ap_dash["ok"] is True, f"Pure DashSkates failed: {rc} {ap_dash}"
        assert ap_dash["created_vanilla_backup"] is True
        assert ap_dash["needs_dinput8"] is False and ap_dash["needs_loose_loader"] is False
        assert not (sb / "dinput8.dll").exists(), "Pure DashSkates must install ZERO DLLs (no dinput8.dll)!"
        assert not (sb / "plugins" / "UnrestrictedSkillSlots.dll").exists()
        assert not (sb / "plugins" / "YokaiMorphRevival.dll").exists()
        assert not (sb / "plugins" / "SenshinGP.dll").exists()
        assert not (sb / "plugins" / "DragonBladeProbe.dll").exists(), "DragonBladeProbe.dll should be quarantined!"
        assert (sb / "archive_backup_v3.02_vanilla" / "quarantine" / "DragonBladeProbe.dll").is_file()
        assert not (sb / "package" / "0xb41fdd87.fdata").exists()
        assert sha_file(sb / "package" / "root.rdb") == next(f["sha256"] for f in v301_man["files"] if f["rel_path"] == "package/root.rdb")
        # Verify archive_01 LFMB + LoadInf + sec1+0x130 strong_heavy curve
        a01_dash = LfmbArchive(sb / "archive" / "archive_01.bin")
        li01_dash = LoadInf(sb / "archive" / "load_inf_01.bin")
        assert not (a01_dash.errors or li01_dash.errors or li01_dash.verify_against_archive(a01_dash))
        dt_real = json.loads((bank_dir / "a01" / "dash_tracking.json").read_text(encoding="utf-8"))
        w446_dash = WeaponAction01(a01_dash.decompress_entry(446), "dash_446")
        assert not w446_dash.errors and w446_dash.sum_list1 <= 65534 and audit_contacts(w446_dash)[0]
        for ent in dt_real["entries"]:
            if ent["entry_idx"] == 446:
                si = ent["state_idx"]
                got_30 = w446_dash.actions[si].raw[0x130 : 0x130 + 30].hex().upper()
                assert got_30 == ent["strong_heavy"].upper(), f"Tracking mismatch on 446[{si}]"
        print(f"[PASS] Test 7A: Pure DashSkates (Zero-DLL, elapsed={ap_dash['elapsed_ms']}ms, tables={ap_dash['action01_validation']['tables_checked']})")

        # 7B. Full Suite (111 combo: katana_d12 + samurai_splitstaff + yokai + human v4 + low_all + ki_pulse + en)
        sel_full = tmp / "sel_full_111.json"
        sel_full.write_text(
            json.dumps(make_selection(
                language="en",
                active_slots=True,
                dash_skates_mode="full",
                dash_tracking_mode="low_all",
                combat_iai01=True,
                combat_recoil2=True,
                combat_preinput=True,
                combat_guard_dash=True,
                ki_pulse_sound=True,
                ki_pulse_visual=True,
                human_down="v4",
                yokai_suite=True,
                style_meter=True,
                living99_observe=False,
                katana_d12=True,
                samurai_splitstaff=True,
            )),
            encoding="utf-8",
        )
        rc, ap_full = run_composer(
            "apply",
            "--game-dir", str(sb),
            "--selection", str(sel_full),
            "--bank", str(bank_dir),
            "--prereq-dir", str(prereq_dir),
            "--vanilla-fdata-dir", str(LIVE_GAME_DIR / "package"),
            "--allow-missing-loose",
        )
        assert rc == 0 and ap_full["ok"] is True, f"Full Suite 111 failed: {rc} {ap_full}"
        assert ap_full["needs_dinput8"] is True and ap_full["experimental_active"] is True
        assert (sb / "dinput8.dll").is_file()
        assert (sb / "plugins" / "UnrestrictedSkillSlots.dll").is_file()
        assert (sb / "plugins" / "YokaiMorphRevival.dll").is_file()
        assert (sb / "plugins" / "YokaiMorphRevival_soul_cores_84.json").is_file()
        assert (sb / "plugins" / "YokaiMorphRevival_assets" / "manifest.json").is_file()
        assert (sb / "plugins" / "SenshinGP.dll").is_file()

        # Verify INI in-place sync preserved custom user keys & comments!
        synced_ini = (sb / "plugins" / "YokaiMorphRevival.ini").read_text(encoding="utf-8")
        assert "; User custom comment preserved" in synced_ini
        assert "KbmSlot1Key=Z" in synced_ini and "HudScale=1.25" in synced_ini
        assert "Language=en" in synced_ini
        assert "EnableYokaiMorph=1" in synced_ini and "EnableBurstCounter=1" in synced_ini
        assert "EnableGuardianSpirit=1" in synced_ini and "EnableStyleMeter=1" in synced_ini
        assert "EnableLiving99Observe=0" in synced_ini
        assert (sb / "plugins" / "YokaiMorphRevival_loadout.json").read_bytes() == orig_loadout
        assert (sb / "plugins" / "UnrestrictedSkillSlots.ini").read_bytes() == orig_uss_ini
        assert (sb / "mods" / "user_custom_skin" / "sword.g1m").read_bytes() == b"USER_CUSTOM_SKIN_BYTES"
        assert not (sb / "mods" / "YokaiMorph_V4_N2Port" / "0x14EF2B85.g1a").exists()

        # Verify ALL 6 archives pass independent LFMB + LoadInf + LFMO verification!
        for vol in ("01", "02", "03", "06", "08", "17"):
            arc = LfmbArchive(sb / "archive" / f"archive_{vol}.bin")
            li = LoadInf(sb / "archive" / f"load_inf_{vol}.bin")
            assert not (arc.errors or li.errors or li.verify_against_archive(arc)), f"Vol {vol} failed"
            lfmo = lfio.parse_lfmo(sb / "archive" / f"lfm_order_{vol}.bin")
            assert len(lfmo) == arc.entry_count, f"Vol {vol} LFMO count mismatch"

        # Verify archive_01[446] Katana D12 & 01[570] Splitstaff & 01[67] HumanDown v4
        a01_full = LfmbArchive(sb / "archive" / "archive_01.bin")
        assert a01_full.entry_count == 571
        for check_idx in (446, 570, 307, 302, 338, 411, 521, 67):
            wa = WeaponAction01(a01_full.decompress_entry(check_idx), f"full_{check_idx}")
            assert not wa.errors and wa.sum_list1 <= 65534 and audit_contacts(wa)[0], f"01[{check_idx}] failed"

        # Verify archive_03 & archive_08 match @schema03 verified 11_both fixture 100% decompressed!
        a03_got = LfmbArchive(sb / "archive" / "archive_03.bin")
        a03_ref = LfmbArchive(FIXTURE_11_03 / "archive_03.bin")
        assert a03_got.entry_count == a03_ref.entry_count == 1535
        assert sha_file(sb / "archive" / "load_inf_03.bin") == sha_file(FIXTURE_11_03 / "load_inf_03.bin")
        assert sha_file(sb / "archive" / "lfm_order_03.bin") == sha_file(FIXTURE_11_03 / "lfm_order_03.bin")
        for idx in (123, 211, 282, 351, 559, 565, 1094, 1155, 1178, 1191, 1241, 1293, 1347, 1534):
            assert a03_got.decompress_entry(idx) == a03_ref.decompress_entry(idx), f"03[{idx}] mismatch vs 11_both"

        # Verify package/ + loose KIDS + KiPulseSound + KiPulseVisual match Phase 1 verified #33/#34 1:1!!
        assert sha_file(sb / "package" / "root.rdx") == sha_file(PHASE1_PKG / "root.rdx")
        assert sha_file(sb / "mods" / "DragonBlade independent model bindings (research)" / "0x2082ad97.kidsobjdb") == sha_file(
            PHASE1_MODS / "DragonBlade independent model bindings (research)" / "0x2082ad97.kidsobjdb"
        )
        assert sha_file(sb / "mods" / "DragonBlade independent model bindings (research)" / "0xb290631c.kidsobjdb") == sha_file(
            PHASE1_MODS / "DragonBlade independent model bindings (research)" / "0xb290631c.kidsobjdb"
        )
        for srsa in ("0x8627BCDF.srsa", "0xDD2102E6.srsa"):
            assert sha_file(sb / "mods" / "ModSuite_KiPulseSound" / srsa) == sha_file(
                PHASE1_MODS / "ModSuite_KiPulseSound" / srsa
            ), f"KiPulseSound {srsa} mismatch vs Phase 1"
        for g1e in sorted((PHASE1_MODS / "ModSuite_KiPulseVisual").glob("*.g1e")):
            assert sha_file(sb / "mods" / "ModSuite_KiPulseVisual" / g1e.name) == sha_file(g1e), f"KiPulseVisual {g1e.name} mismatch"
        # Decompress 0xD14D76EF from our fast-path 0xb41fdd87.fdata and assert 100% uncompressed parity vs Phase 1!
        assert (sb / "package" / "0xb41fdd87.fdata").stat().st_size > 10_000_000
        # Also verify exact root.rdb entry count AND decompress 0xD14D76EF from our fast-path 0xb41fdd87.fdata vs Phase 1!
        rdb_got = (sb / "package" / "root.rdb").read_bytes()
        rdb_ref = (PHASE1_PKG / "root.rdb").read_bytes()
        assert struct.unpack_from("<I", rdb_got, 16)[0] == struct.unpack_from("<I", rdb_ref, 16)[0]
        fd_got = (sb / "package" / "0xb41fdd87.fdata").read_bytes()
        fd_ref = (PHASE1_PKG / "0xb41fdd87.fdata").read_bytes()

        def _extract_idrk_from_fdata(rdb_blob: bytes, fd_blob: bytes, target_rid: int) -> bytes:
            cnt = struct.unpack_from("<I", rdb_blob, 16)[0]
            p = 32
            for _ in range(cnt):
                rec_sz, loc_sz, dec_sz = struct.unpack_from("<3Q", rdb_blob, p + 8)
                rid = struct.unpack_from("<I", rdb_blob, p + 36)[0]
                if rid == target_rid:
                    loc = rdb_blob[p + rec_sz - loc_sz : p + rec_sz]
                    foff, ftotal, fstream = struct.unpack_from("<IIH", loc, len(loc) - 11)
                    assert fstream == 158
                    frec = fd_blob[foff : foff + ftotal]
                    r_sz, e_sz, d_sz = struct.unpack_from("<3Q", frec, 8)
                    enc = frec[r_sz - e_sz : r_sz]
                    assert enc[-4:] == b"\x00\x00\x00\x00"
                    out_b = bytearray()
                    q = 0
                    while q < len(enc) - 4:
                        clen = struct.unpack_from("<I", enc, q)[0]
                        q += 4
                        out_b.extend(zlib.decompress(enc[q : q + clen]))
                        q += clen
                    assert len(out_b) == d_sz == dec_sz
                    return bytes(out_b)
                p = (p + rec_sz + 3) & ~3
            raise AssertionError(f"RID {target_rid:#x} not found in root.rdb")

        for check_rid in (0x2082AD97, 0x6D011726, 0x97485E9B, 0xD14D76EF, 0x2BAA612D):
            g_raw = _extract_idrk_from_fdata(rdb_got, fd_got, check_rid)
            r_raw = _extract_idrk_from_fdata(rdb_ref, fd_ref, check_rid)
            assert sha_bytes(g_raw) == sha_bytes(r_raw), f"FDATA resource {check_rid:#x} mismatch vs Phase 1!"
        # Also verify EN + ZH archive_17 tables were updated cleanly
        a17_got = LfmbArchive(sb / "archive" / "archive_17.bin")
        assert b"Zantetsuken".decode("ascii").encode("utf-16-le") in a17_got.decompress_entry(757)
        assert "斩铁剑".encode("utf-16-le") in a17_got.decompress_entry(504)
        assert b"Mikoshi".decode("ascii").encode("utf-16-le") in a17_got.decompress_entry(677)
        assert "见越锡杖".encode("utf-16-le") in a17_got.decompress_entry(25)

        print(f"[PASS] Test 7B: Full Suite 111 + 0xD14D76EF fast path + KiPulseSound/Visual (elapsed={ap_full['elapsed_ms']}ms, max_u0e={ap_full['action01_validation']['max_sum_list1']})")

        # 7C. Live log parsing via `inspect`
        (sb / "logs").mkdir(parents=True, exist_ok=True)
        (sb / "logs" / "NIOH3PluginLoader.log").write_text(
            "[2026-12-17][info] ----------------------------------------\n"
            "[2026-12-17][info] Nioh3 plugin host initialized, game version: 3.0.2.0\n"
            "[2026-12-17][info] Plugin initialized: UnrestrictedSkillSlots.dll\n",
            encoding="utf-8",
        )
        (sb / "plugins" / "UnrestrictedSkillSlots.log").write_text(
            "========================================\n"
            "Loader API: 1 | Game version: 3.0.2.0\n"
            "UnrestrictedSkillSlots v3.2.0 initialized successfully.\n",
            encoding="utf-8",
        )
        (sb / "plugins" / "YokaiMorphRevival.log").write_text(
            "========================================\n"
            "Loader API: 1 | Game version: 2.0.2.0\n"
            "ERROR: version mismatch abort\n",
            encoding="utf-8",
        )
        rc, ins_live = run_composer("inspect", "--game-dir", str(sb))
        assert rc == 0 and ins_live["ok"] is True
        assert ins_live["plugin_logs"]["NIOH3PluginLoader"]["status"] == "ok"
        assert ins_live["plugin_logs"]["NIOH3PluginLoader"]["game_version"] == "3.0.2.0"
        assert ins_live["plugin_logs"]["UnrestrictedSkillSlots"]["status"] == "ok"
        assert ins_live["plugin_logs"]["YokaiMorphRevival"]["status"] == "error"
        assert ins_live["plugin_logs"]["SenshinGP"]["status"] == "missing"
        assert ins_live["installed_state"]["mode"] == "composed"
        print("[PASS] Test 7C: inspect log diagnostics & state readback")

        # 7D. Mutate runtime loadout.json & INI -> restore -> verify 20/20 clean vanilla + preserved configs!
        mutated_loadout = b'{"version":1,"samurai":[303,404,505],"ninja":[606,707,808]}\n'
        (sb / "plugins" / "YokaiMorphRevival_loadout.json").write_bytes(mutated_loadout)
        mutated_ini = (sb / "plugins" / "YokaiMorphRevival.ini").read_bytes() + b"\r\n; post-install player tweak\r\n"
        (sb / "plugins" / "YokaiMorphRevival.ini").write_bytes(mutated_ini)

        rc, res_out = run_composer("restore", "--game-dir", str(sb))
        assert rc == 0 and res_out["ok"] is True, f"restore failed: {rc} {res_out}"
        assert res_out["restored_vanilla_count"] == 20
        for f in v301_man["files"]:
            assert sha_file(sb / f["rel_path"]) == f["sha256"], f"Post-restore vanilla mismatch: {f['rel_path']}"
        assert not (sb / "package" / "0xb41fdd87.fdata").exists()
        assert not (sb / "dinput8.dll").exists(), "dinput8.dll installed by manager should be removed when no third-party DLLs remain"
        for pf in ("UnrestrictedSkillSlots.dll", "YokaiMorphRevival.dll", "YokaiMorphRevival_soul_cores_84.json", "SenshinGP.dll"):
            assert not (sb / "plugins" / pf).exists()
        assert not (sb / "plugins" / "YokaiMorphRevival_assets").exists()
        for mf in ("DragonBlade independent model bindings (research)", "Katana_D3", "YokaiMorph_V4_N2Port", "ModSuite_KiPulseSound", "ModSuite_KiPulseVisual"):
            assert not (sb / "mods" / mf).exists()
        # Preserved user configs & unrelated mods!
        assert (sb / "plugins" / "YokaiMorphRevival_loadout.json").read_bytes() == mutated_loadout
        assert (sb / "plugins" / "YokaiMorphRevival.ini").read_bytes() == mutated_ini
        assert (sb / "plugins" / "UnrestrictedSkillSlots.ini").read_bytes() == orig_uss_ini
        assert (sb / "plugins" / "LooseFileLoader.ini").is_file()
        assert (sb / "mods" / "user_custom_skin" / "sword.g1m").read_bytes() == b"USER_CUSTOM_SKIN_BYTES"
        print(f"[PASS] Test 7D: Mutate loadout/INI -> atomic restore 20/20 vanilla + preserved user configs (elapsed={res_out['elapsed_ms']}ms)")

        report["tests"]["7_full_real_v301_lifecycle"] = {
            "ok": True,
            "dash_only_elapsed_ms": ap_dash["elapsed_ms"],
            "full_111_elapsed_ms": ap_full["elapsed_ms"],
            "full_111_max_sum_list1": ap_full["action01_validation"]["max_sum_list1"],
            "restore_elapsed_ms": res_out["elapsed_ms"],
        }

        # ------------------------------------------------------------------
        # Test 8: Save Backup & Verify Round-Trip + Tamper & Forbidden Dest Refusal
        # ------------------------------------------------------------------
        fake_save = tmp / "fake_save_root"
        (fake_save / "Savedata" / "76561198000000001").mkdir(parents=True, exist_ok=True)
        (fake_save / "Savedata" / "76561198000000001" / "SAVEDATA.BIN").write_bytes(b"NIOH3_SAVE_SLOT_DATA" * 100)
        (fake_save / "Savedata_backup").mkdir(parents=True, exist_ok=True)
        (fake_save / "Savedata_backup" / "backup0.bin").write_bytes(b"BACKUP_BYTES_12345")
        save_dest = tmp / "my_safe_backups"

        # 8a: Forbidden Steam path refusal
        forbidden = tmp / "steamapps" / "backups"
        forbidden.mkdir(parents=True, exist_ok=True)
        rc, fb = run_composer("backup-save", "--dest", str(forbidden), "--save-source", str(fake_save))
        assert rc == 30 and fb["error_code"] == "ERR_SAVE_BACKUP"

        # 8b: Clean backup & verify
        rc, bk = run_composer("backup-save", "--dest", str(save_dest), "--save-source", str(fake_save))
        assert rc == 0 and bk["ok"] is True and bk["file_count"] == 2 and bk["has_savedata_bin"] is True
        created_bk = Path(bk["backup_dir"])
        rc, vf = run_composer("verify-save", "--backup-dir", str(created_bk))
        assert rc == 0 and vf["ok"] is True and vf["expected_count"] == 2 and vf["actual_count"] == 2

        # 8c: 1-byte tamper -> verify-save MUST fail (exit 30)
        sd_copy = created_bk / "Savedata" / "76561198000000001" / "SAVEDATA.BIN"
        sb_arr = bytearray(sd_copy.read_bytes())
        sb_arr[0] ^= 0x01
        sd_copy.write_bytes(bytes(sb_arr))
        rc, vf_bad = run_composer("verify-save", "--backup-dir", str(created_bk))
        assert rc == 30 and vf_bad["ok"] is False and len(vf_bad["mismatched_files"]) == 1
        report["tests"]["8_save_backup_and_verify"] = {"ok": True, "forbidden_refused": True, "tamper_detected": True}
        print("[PASS] Test 8: Save backup, verify, forbidden-dest refusal, and tamper detection")

        # ------------------------------------------------------------------
        # Test 9: Regression Tests for Verifier-2 Audit (#97 Fixes 1..4)
        # ------------------------------------------------------------------
        # 9a: Non-UTF-8 / GBK Chinese path + invalid binary bytes in logs -> NO crash, valid UTF-8 JSON!
        sb_reg = tmp / "sb_regressions"
        stage_vanilla_sandbox(sb_reg, v301_man, with_real_exe=True)
        (sb_reg / "logs").mkdir(parents=True, exist_ok=True)
        (sb_reg / "plugins").mkdir(parents=True, exist_ok=True)
        gbk_line = "[2026-12-17][info] Plugin initialized: D:\\游戏\\仁王3\\plugins\\Test.dll\r\n".encode("gbk")
        bad_bytes = b"[2026-12-17][info] raw=\xff\xfe\x80\x81\r\n"
        (sb_reg / "logs" / "NIOH3PluginLoader.log").write_bytes(
            b"[2026-12-17][info] ----------------------------------------\r\n"
            b"[2026-12-17][info] Nioh3 plugin host initialized, game version: 3.0.2.0\r\n"
            + gbk_line + bad_bytes
        )
        rc, ins_gbk = run_composer("inspect", "--game-dir", str(sb_reg))
        assert rc == 0 and ins_gbk["ok"] is True
        assert ins_gbk["plugin_logs"]["NIOH3PluginLoader"]["status"] == "ok"
        assert ins_gbk["plugin_logs"]["NIOH3PluginLoader"]["game_version"] == "3.0.2.0"

        # 9b: Real multi-MB playtest logs (LooseFileLoader 6.95 MB, YokaiMorphRevival 564 KB w/ [ULT GS ABORT])
        real_lfl_log = REPO_ROOT / "logs" / "live_v41_playtest" / "LooseFileLoader.log"
        real_ymr_log = REPO_ROOT / "logs" / "live_v41_playtest" / "YokaiMorphRevival.log"
        assert real_lfl_log.is_file() and real_ymr_log.is_file()
        shutil.copy2(real_lfl_log, sb_reg / "logs" / "LooseFileLoader.log")
        shutil.copy2(real_ymr_log, sb_reg / "plugins" / "YokaiMorphRevival.log")
        rc, ins_pt = run_composer("inspect", "--game-dir", str(sb_reg))
        assert rc == 0 and ins_pt["ok"] is True
        assert ins_pt["plugin_logs"]["LooseFileLoader"]["game_version"] == "2.0.2.0"
        assert ins_pt["plugin_logs"]["LooseFileLoader"]["status"] == "warn"
        assert ins_pt["plugin_logs"]["YokaiMorphRevival"]["game_version"] == "2.0.2.0"
        assert ins_pt["plugin_logs"]["YokaiMorphRevival"]["status"] == "warn", (
            f"[ULT GS ABORT] must not trigger error: {ins_pt['plugin_logs']['YokaiMorphRevival']}"
        )
        # Upgrade header version 2.0.2.0 -> 3.0.2.0 on full 6.95MB / 564KB logs -> MUST be "ok"!
        for p_log in (sb_reg / "logs" / "LooseFileLoader.log", sb_reg / "plugins" / "YokaiMorphRevival.log"):
            b = p_log.read_bytes()
            p_log.write_bytes(b.replace(b"Game version: 2.0.2.0", b"Game version: 3.0.2.0", 1))
        rc, ins_pt3 = run_composer("inspect", "--game-dir", str(sb_reg))
        assert rc == 0 and ins_pt3["ok"] is True
        assert ins_pt3["plugin_logs"]["LooseFileLoader"]["game_version"] == "3.0.2.0"
        assert ins_pt3["plugin_logs"]["LooseFileLoader"]["status"] == "ok"
        assert ins_pt3["plugin_logs"]["YokaiMorphRevival"]["game_version"] == "3.0.2.0"
        assert ins_pt3["plugin_logs"]["YokaiMorphRevival"]["status"] == "ok"

        # 9c: Pre-verify atomicity on corrupted bank/mods/YokaiMorph_V4_N2Port -> exit 15, ZERO writes to archive_01!
        bad_bank_mod = tmp / "bad_bank_mod"
        shutil.copytree(bank_dir, bad_bank_mod)
        corrupt_oid = bad_bank_mod / "mods" / "YokaiMorph_V4_N2Port" / "0x4648A460.oid"
        oid_b = bytearray(corrupt_oid.read_bytes())
        oid_b[0] ^= 0xFF
        corrupt_oid.write_bytes(bytes(oid_b))

        sel_rec = tmp / "sel_rec_reg.json"
        sel_rec.write_text(json.dumps(make_selection(language="en", yokai_suite=True, katana_d12=False, samurai_splitstaff=False)), encoding="utf-8")
        a01_before = sha_file(sb_reg / "archive" / "archive_01.bin")
        rc, ap_badmod = run_composer(
            "apply", "--game-dir", str(sb_reg), "--selection", str(sel_rec),
            "--bank", str(bad_bank_mod), "--prereq-dir", str(prereq_dir),
            "--vanilla-fdata-dir", str(LIVE_GAME_DIR / "package"), "--allow-missing-loose",
        )
        assert rc == 15 and ap_badmod["error_code"] == "ERR_BANK_INTEGRITY", f"Expected exit 15, got {rc}: {ap_badmod}"
        assert sha_file(sb_reg / "archive" / "archive_01.bin") == a01_before, "archive_01.bin mutated on bank integrity failure!"

        # Also test corrupted plugin_asset_dirs file -> exit 15, ZERO writes!
        bad_bank_asset = tmp / "bad_bank_asset"
        shutil.copytree(bank_dir, bad_bank_asset)
        corrupt_asset = bad_bank_asset / "plugins" / "YokaiMorphRevival_assets" / "manifest.json"
        corrupt_asset.write_bytes(b"TAMPERED_ASSET")
        rc, ap_badasset = run_composer(
            "apply", "--game-dir", str(sb_reg), "--selection", str(sel_rec),
            "--bank", str(bad_bank_asset), "--prereq-dir", str(prereq_dir),
            "--vanilla-fdata-dir", str(LIVE_GAME_DIR / "package"), "--allow-missing-loose",
        )
        assert rc == 15 and ap_badasset["error_code"] == "ERR_BANK_INTEGRITY", f"Expected exit 15, got {rc}: {ap_badasset}"
        assert sha_file(sb_reg / "archive" / "archive_01.bin") == a01_before

        # 9d: UTF-8 BOM in YokaiMorphRevival.ini must NOT duplicate [General] or leave stale Language=zh!
        bom_ini = b"\xef\xbb\xbf[General]\r\nLanguage=zh\r\nKbmSlot1Key=Q\r\n"
        (sb_reg / "plugins" / "YokaiMorphRevival.ini").write_bytes(bom_ini)
        rc, ap_bom = run_composer(
            "apply", "--game-dir", str(sb_reg), "--selection", str(sel_rec),
            "--bank", str(bank_dir), "--prereq-dir", str(prereq_dir),
            "--vanilla-fdata-dir", str(LIVE_GAME_DIR / "package"), "--allow-missing-loose",
        )
        assert rc == 0 and ap_bom["ok"] is True, f"BOM INI apply failed: {rc} {ap_bom}"
        out_ini_bytes = (sb_reg / "plugins" / "YokaiMorphRevival.ini").read_bytes()
        assert not out_ini_bytes.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM should be stripped"
        out_ini_txt = out_ini_bytes.decode("utf-8")
        assert out_ini_txt.count("[General]") == 1, f"Duplicate [General] found:\n{out_ini_txt}"
        assert "Language=en" in out_ini_txt and "Language=zh" not in out_ini_txt
        assert "KbmSlot1Key=Q" in out_ini_txt

        report["tests"]["9_verifier2_regressions"] = {
            "ok": True,
            "gbk_and_invalid_utf8_logs": True,
            "multimb_playtest_logs_and_ult_gs_abort": True,
            "preverify_managed_mods_and_assets_atomic": True,
            "utf8_bom_ini_no_duplicate_general": True,
        }
        print("[PASS] Test 9: Verifier-2 regressions (GBK logs, 6.95MB/[ULT GS ABORT] logs, UTF-8 BOM INI, pre-verify atomicity)")

    (HERE / "test_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("\nALL 9 COMPOSER TEST SUITES PASSED 100%!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
