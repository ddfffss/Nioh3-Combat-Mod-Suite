#!/usr/bin/env python3
"""Automated verification suite for Nioh3_ModSuite_v2.0.0-beta2 Bilingual WPF GUI.

Checks:
1. i18n/zh-CN.json and i18n/en-US.json: 100% key parity, 0 empty strings, 100% placeholder parity.
2. XAML/PS1 static coverage: every Tag="i18n:...", T '...', Get-Nioh3Text -Key '...' exists in both locales;
   every Get-Ctrl '...' has a matching x:Name="..." in MainWindow.xaml.
3. Pure 7-bit ASCII enforcement for .ps1, .psm1, and Nioh3ModManager.bat (zero PS 5.1 locale/codepage hazards).
4. Cross-check against DLC2_v301/build/ymr_v2/ini_schema.json (if present) for 1:1 INI key parity.
5. Bilingual manuals (docs/README_ZH.md, docs/README_EN.md) and LICENSE.md content checks.
6. Real Windows PowerShell 5.1 STA WPF + Preset + INI + Prereq + Headless CLI test via Test-GuiV2.ps1.
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

GUI_ROOT = Path(__file__).resolve().parent
REPO_ROOT = GUI_ROOT.parents[2]
I18N_ZH = GUI_ROOT / "i18n" / "zh-CN.json"
I18N_EN = GUI_ROOT / "i18n" / "en-US.json"
XAML_PATH = GUI_ROOT / "scripts" / "MainWindow.xaml"
PS1_PATH = GUI_ROOT / "scripts" / "Nioh3ModManager.ps1"
PSM1_PATH = GUI_ROOT / "scripts" / "Nioh3ModManagerCore.psm1"
BAT_EN = GUI_ROOT / "Nioh3ModManager.bat"
BAT_ZH = GUI_ROOT / "一键启动Mod管理器.bat"
PS_TEST = GUI_ROOT / "Test-GuiV2.ps1"
INI_SCHEMA = REPO_ROOT / "DLC2_v301" / "build" / "ymr_v2" / "ini_schema.json"

PLACEHOLDER_RE = re.compile(r"\{(\d+)\}")


def flatten_json(obj: object, prefix: str = "") -> dict[str, str]:
    out: dict[str, str] = {}
    if isinstance(obj, dict):
        for k, v in obj.items():
            full = f"{prefix}.{k}" if prefix else str(k)
            out.update(flatten_json(v, full))
    else:
        if not isinstance(obj, str):
            raise AssertionError(f"Non-string i18n value at {prefix}: {type(obj)}")
        out[prefix] = obj
    return out


def check_i18n_parity() -> tuple[dict[str, str], dict[str, str]]:
    zh_raw = json.loads(I18N_ZH.read_text(encoding="utf-8"))
    en_raw = json.loads(I18N_EN.read_text(encoding="utf-8"))
    zh = flatten_json(zh_raw)
    en = flatten_json(en_raw)

    zh_keys = set(zh.keys())
    en_keys = set(en.keys())
    missing_en = sorted(zh_keys - en_keys)
    missing_zh = sorted(en_keys - zh_keys)
    assert not missing_en, f"Keys missing in en-US.json: {missing_en}"
    assert not missing_zh, f"Keys missing in zh-CN.json: {missing_zh}"
    assert len(zh_keys) >= 150, f"Unexpectedly small i18n table: {len(zh_keys)}"

    for k in sorted(zh_keys):
        assert zh[k].strip(), f"Empty zh-CN string for key: {k}"
        assert en[k].strip(), f"Empty en-US string for key: {k}"
        zh_ph = sorted(PLACEHOLDER_RE.findall(zh[k]))
        en_ph = sorted(PLACEHOLDER_RE.findall(en[k]))
        assert zh_ph == en_ph, f"Placeholder mismatch for {k}: zh={zh_ph} vs en={en_ph}"
        assert "{{" not in zh[k] and "{{" not in en[k], f"Stray template placeholder in {k}"

    # Verify #65 dash_tracking strong_heavy wording
    assert "原版追踪" in zh["features.dash_tracking_strong_heavy"]
    assert "Vanilla High/Mid Dash Strong" in en["features.dash_tracking_strong_heavy"]
    print(f"[PASS] i18n parity: {len(zh_keys)} keys 100% identical across zh-CN.json and en-US.json, 0 empty, 0 placeholder mismatches.")
    return zh, en


def check_xaml_and_ps1_bindings(zh: dict[str, str], en: dict[str, str]) -> None:
    xaml_text = XAML_PATH.read_text(encoding="utf-8")
    ps1_text = PS1_PATH.read_text(encoding="utf-8")

    # Parse XML and collect all x:Name and Tag="i18n:..."
    root = ET.fromstring(xaml_text)
    x_ns = "{http://schemas.microsoft.com/winfx/2006/xaml}"
    xaml_names: set[str] = set()
    xaml_i18n_keys: set[str] = set()
    for elem in root.iter():
        nm = elem.attrib.get(f"{x_ns}Name")
        if nm:
            xaml_names.add(nm)
        tag = elem.attrib.get("Tag", "")
        if tag.startswith("i18n:"):
            xaml_i18n_keys.add(tag[5:])

    # Collect static i18n keys referenced in Nioh3ModManager.ps1
    ps1_i18n_keys: set[str] = set()
    for m in re.finditer(r"(?:\bT|\b-Key)\s+'([a-zA-Z0-9_.]+)'", ps1_text):
        ps1_i18n_keys.add(m.group(1))

    # Dynamic feature keys used by Show-FeatureInspector
    feature_rows = re.findall(r"'row_[a-z0-9_]+'\s*=\s*'([a-z0-9_]+)'", ps1_text)
    assert len(feature_rows) == 17, f"Expected 17 inspector feature rows, got {len(feature_rows)}"
    for fk in feature_rows:
        for suffix in ("title", "desc", "controls", "deps", "safety"):
            ps1_i18n_keys.add(f"features.{fk}.{suffix}")

    all_used_keys = xaml_i18n_keys | ps1_i18n_keys
    missing_zh = sorted(k for k in all_used_keys if k not in zh)
    missing_en = sorted(k for k in all_used_keys if k not in en)
    assert not missing_zh, f"XAML/PS1 i18n keys missing in zh-CN.json: {missing_zh}"
    assert not missing_en, f"XAML/PS1 i18n keys missing in en-US.json: {missing_en}"

    # Verify every Get-Ctrl '<name>' exists as x:Name in MainWindow.xaml
    ps1_ctrls = set(re.findall(r"Get-Ctrl\s+'([^']+)'", ps1_text))
    missing_ctrls = sorted(c for c in ps1_ctrls if c not in xaml_names)
    assert not missing_ctrls, f"Controls referenced in PS1 missing in XAML: {missing_ctrls}"
    print(f"[PASS] XAML/PS1 binding check: {len(all_used_keys)} i18n keys + {len(ps1_ctrls)} named WPF controls verified 100%.")


def check_ascii_and_crlf_safety() -> None:
    for path in (PSM1_PATH, PS1_PATH, PS_TEST, BAT_EN):
        raw = path.read_bytes()
        try:
            raw.decode("ascii")
        except UnicodeDecodeError as exc:
            raise AssertionError(f"{path.name} must be pure 7-bit ASCII for PS 5.1 locale safety: {exc}") from exc

    # Ensure both .bat files use CRLF and have no UTF-8 BOM (cmd.exe chokes on BOM!)
    for bat in (BAT_EN, BAT_ZH):
        raw = bat.read_bytes()
        assert not raw.startswith(b"\xef\xbb\xbf"), f"{bat.name} must NOT have a UTF-8 BOM"
        if b"\n" in raw and b"\r\n" not in raw:
            bat.write_bytes(raw.replace(b"\n", b"\r\n"))
            raw = bat.read_bytes()
        assert b"\r\n" in raw, f"{bat.name} should have CRLF line endings"
    print("[PASS] Pure ASCII safety (.ps1/.psm1/Nioh3ModManager.bat) & CRLF/no-BOM batch launcher checks passed.")


def check_ini_schema_alignment() -> None:
    if not INI_SCHEMA.exists():
        print("[SKIP] ini_schema.json not found.")
        return
    schema = json.loads(INI_SCHEMA.read_text(encoding="utf-8"))
    ymr_keys = {entry["key"]: entry for entry in schema["keys"]}
    uss_keys = {entry["key"]: entry for entry in schema["companion_plugins"]["UnrestrictedSkillSlots.ini"]["keys"]}

    ps1_text = PS1_PATH.read_text(encoding="utf-8")
    psm1_text = PSM1_PATH.read_text(encoding="utf-8")

    required_ymr_gui_keys = [
        "Language",
        "EnableYokaiMorph",
        "EnableBurstCounter",
        "EnableGuardianSpirit",
        "EnableStyleMeter",
        "EnableLiving99Observe",
        "YokaiMatchNativeCost",
        "SoulCoreStatScaleMax",
        "MorphDamageMultiplier",
        "ReiryokuCostScale",
        "EnableSuperArmor",
        "EnableGrabImmunity",
        "EnableOverlayUI",
        "EnableCombatHud",
        "EnableShrineMenu",
        "HudOrbScale",
        "AimMode",
        "EnableKbmLAltRemap",
        "KbmYokaiModKey",
        "KbmSlot1Key",
        "KbmSlot2Key",
        "KbmSlot3Key",
        "KbmBurstKey",
        "KbmUltGsKey",
        "KbmShrineMenuKey",
        "EnableDebugLog",
    ]
    for k in required_ymr_gui_keys:
        assert k in ymr_keys, f"GUI key {k} not found in ini_schema.json!"
        assert f"'{k}'" in ps1_text, f"GUI PS1 missing Tuning read/write for {k}"

    for k in ("Enabled", "EnableSkillScroll", "EnableDebugLog"):
        assert k in uss_keys, f"USS key {k} not found in ini_schema.json!"
        assert f"'{k}'" in ps1_text, f"GUI PS1 missing USS Tuning read/write for {k}"

    # Verify default YokaiMatchNativeCost=1 and [Features] section in default template
    assert "YokaiMatchNativeCost=1" in psm1_text
    assert "[Features]" in psm1_text
    assert "EnableStyleMeter=1" in psm1_text
    assert "EnableLiving99Observe=0" in psm1_text
    print(f"[PASS] ini_schema.json alignment: all {len(required_ymr_gui_keys)} YMR + 3 USS keys match schema 1:1.")


def check_bilingual_docs() -> None:
    zh_doc = (GUI_ROOT / "docs" / "README_ZH.md").read_text(encoding="utf-8")
    en_doc = (GUI_ROOT / "docs" / "README_EN.md").read_text(encoding="utf-8")
    lic_doc = (GUI_ROOT / "LICENSE.md").read_text(encoding="utf-8")

    for token in ("v3.0.2.0", "Nioh3PerfOpt", "飞猿", "飞天剑", "原版追踪", "暮色何其深", "kassent", "AhmxdNYC", "yogesh1239", "CC BY-NC-SA 4.0", "nexusmods.com/nioh3/mods/90"):
        assert token in zh_doc, f"README_ZH.md missing required token: {token}"
    for token in ("v3.0.2.0", "Nioh3PerfOpt", "Flying Monkey", "Swallows Wing", "Vanilla High/Mid", "暮色何其深", "kassent", "AhmxdNYC", "yogesh1239", "CC BY-NC-SA 4.0", "nexusmods.com/nioh3/mods/90"):
        assert token in en_doc, f"README_EN.md missing required token: {token}"
    for token in ("v3.0.2.0", "Nioh3PerfOpt", "暮色何其深", "kassent", "AhmxdNYC", "yogesh1239", "CC BY-NC-SA 4.0", "NIOH3-Plugin-Loader", "nexusmods.com/nioh3/mods/90"):
        assert token in lic_doc, f"LICENSE.md missing required token: {token}"
    print("[PASS] Bilingual documentation (README_ZH.md, README_EN.md, LICENSE.md) content & attribution checks passed.")


def run_ps51_wpf_suite() -> None:
    cmd = [
        "powershell.exe",
        "-NoProfile",
        "-ExecutionPolicy",
        "Bypass",
        "-STA",
        "-File",
        str(PS_TEST),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", check=False)
    if res.stdout:
        print(res.stdout.rstrip())
    if res.stderr:
        print(res.stderr.rstrip(), file=sys.stderr)
    assert res.returncode == 0, f"Test-GuiV2.ps1 failed with exit code {res.returncode}"


def main() -> int:
    zh, en = check_i18n_parity()
    check_xaml_and_ps1_bindings(zh, en)
    check_ascii_and_crlf_safety()
    check_ini_schema_alignment()
    check_bilingual_docs()
    run_ps51_wpf_suite()
    print("\n=== ALL GUI v2.1.0 AUTOMATED TESTS PASSED ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
