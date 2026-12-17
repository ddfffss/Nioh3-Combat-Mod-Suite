#!/usr/bin/env python3
"""Repository policy linter — mechanically enforces AGENTS.md & skill invariants.

Rules enforced (exit code 1 on any ERROR):
  L01: No new version-copied directories (re_*_v\\d+) outside frozen legacy list
  L02: engine_db/{functions,ids,hijacks}.yaml strict typed schema, evidence & 0 YAML aliases
  L03: Hijack ratchets (global hooks, id_reuse freeze, arbiter-exclusive natives, scope_verified evidence)
  L04: Guarded C++ hook callbacks contain an early-return guard before mutating ctx/memory (when C++ present)
  L05: Compiled plugin DLLs statically import ONLY KERNEL32.dll (when DLLs present)
  L06: Archive stack order == [uss, skates, yokai] and no FixedTable03 misuse on a03[0970]
  L07: Release templates contain zero leaked personal absolute paths
  L08: Agent docs do not recommend bare `python tools/harness/...` (fails under WindowsApps alias)
  L09: engine_db/generated/hijack_report.md has ERRORS: 0 and lists all global vanilla-shared hooks
  L10: Harness modules do not duplicate log_stats.py log-line regexes (recurring ablation failure mode)
  L11: Eliminated stale prose handoff files (HANDOFF_FOR_NEXT_AGENT.md, PROGRESS.md) are not resurrected

Usage:
  python tools/harness/lint_repo.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import ARCHIVE_MANIFESTS, CPP_SOURCES, ENGINE_DB, GENERATED, ROOT, USS, YOKAI  # noqa: E402
from engine_schema import (  # noqa: E402
    EXPECTED_ARCHIVE_LAYERS,
    HijackScope,
    SharedWithVanilla,
    parse_shared_with_vanilla,
    pe_imported_dlls,
    validate_functions_yaml,
    validate_hijacks_yaml,
    validate_ids_yaml,
)

# Legacy versioned re_* directories frozen at git baseline 8952fff — no new ones allowed (AGENTS.md §1)
LEGACY_VERSIONED_RE_DIRS = frozenset({
    "仁王3妖怪技变身复活/re_sd_v4",
    "仁王3妖怪技变身复活/re_sd_v41",
    "仁王3妖怪技变身复活/re_v3_engine",
    "仁王3妖怪技变身复活/re_v4_engine",
    "仁王3妖怪技变身复活/re_v41_fixes",
    "仁王3妖怪技变身复活/re_yokai_v3",
    "仁王3妖怪技变身复活/re_yokai_v4",
    "仁王3妖怪技变身复活/re_yokai_v41",
})

RE_VERSIONED_RE_DIR = re.compile(r"^re_.*v\d+.*$", re.IGNORECASE)
RE_LEAKED_PATH = re.compile(r"[A-Za-z]:\\Users\\[^\\]+\\|[A-Za-z]:\\SteamLibrary\\", re.IGNORECASE)
RE_BARE_PYTHON_CMD = re.compile(r"(?<!['\"/\\])\bpython\s+tools[/\\]harness[/\\]")


def check_l01_no_new_version_dirs(root: Path) -> list[str]:
    errors: list[str] = []
    skip = {"_reference", "dist", ".git", ".cache"}
    for sub in sorted(root.iterdir()):
        if not sub.is_dir() or sub.name in skip:
            continue
        for child in sorted(sub.iterdir()):
            if child.is_dir() and RE_VERSIONED_RE_DIR.match(child.name):
                rel_p = child.relative_to(root).as_posix()
                if rel_p not in LEGACY_VERSIONED_RE_DIRS:
                    errors.append(f"L01: new version-copied dir '{rel_p}' forbidden; use git branches instead")
    return errors


def check_l02_l03_engine_db(engine_db: Path) -> tuple[dict, list[str]]:
    errors: list[str] = []
    _, f_err = validate_functions_yaml(engine_db / "functions.yaml")
    _, i_err = validate_ids_yaml(engine_db / "ids.yaml")
    h_data, h_err = validate_hijacks_yaml(engine_db / "hijacks.yaml")
    errors.extend(f"L02: {e}" for e in f_err)
    errors.extend(f"L02: {e}" for e in i_err)
    errors.extend(f"L03: {e}" for e in h_err)
    return h_data, errors


def _extract_cpp_function_body(text: str, symbol: str) -> str | None:
    m = re.search(rf"\b{re.escape(symbol)}\s*\([^;{{}}]*\)\s*\{{", text, re.S)
    if not m:
        return None
    start = m.end() - 1
    depth = 0
    for i in range(start, len(text)):
        ch = text[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[start : i + 1]
    return None


def check_l04_guarded_hooks(hijacks: dict, cpp_sources: dict[str, Path]) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warns: list[str] = []
    if not any(d.exists() and any(d.glob("*.cpp")) for d in cpp_sources.values()):
        warns.append("L04: skipped (gitignored build_plugin/ C++ sources absent in this checkout)")
        return errors, warns

    file_cache: dict[str, str] = {}
    for d in cpp_sources.values():
        if d.exists():
            for p in d.glob("*.cpp"):
                file_cache[p.name] = p.read_text(encoding="utf-8", errors="replace")

    for h in hijacks.get("hooks", []):
        if h.get("scope") != HijackScope.GUARDED.value:
            continue
        fname = (h.get("match") or {}).get("file", "")
        sym = (h.get("match") or {}).get("symbol", "")
        src = file_cache.get(fname)
        if not src:
            continue
        body = _extract_cpp_function_body(src, sym)
        if not body:
            continue
        # Strip comments and inspect lines before first ctx./memory mutation
        lines = [ln.split("//", 1)[0].strip() for ln in body.splitlines()[1:-1]]
        lines = [ln for ln in lines if ln]
        has_guard_or_delegate = False
        for ln in lines[:12]:
            if re.search(r"\bif\s*\(|Handle\w+\(|Should|IsArmed|IsOpen|Enabled|load\(", ln):
                has_guard_or_delegate = True
                break
            if re.search(r"\bctx\.\w+\s*=(?!=)", ln):
                errors.append(f"L04: guarded hook {h['id']} ({sym}) mutates ctx before any guard check")
                break
        if not has_guard_or_delegate and not errors:
            warns.append(f"L04: could not verify early guard in {h['id']} ({sym})")
    return errors, warns


def check_l05_pe_imports(root: Path) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warns: list[str] = []
    dll_candidates = [
        root / "仁王3妖怪技变身复活" / "releases" / "plugin" / "YokaiMorphRevival.dll",
        root / "仁王3武技槽位魔改" / "releases" / "plugin" / "UnrestrictedSkillSlots.dll",
    ]
    checked = 0
    for dll in dll_candidates:
        if not dll.exists():
            continue
        checked += 1
        imports = pe_imported_dlls(dll)
        non_k32 = [x for x in imports if x.upper() != "KERNEL32.DLL"]
        if non_k32:
            errors.append(f"L05: {dll.name} statically imports non-KERNEL32 DLLs: {non_k32}")
    if checked == 0:
        warns.append("L05: skipped (compiled .dll binaries absent in this checkout)")
    return errors, warns


def check_l06_archive_invariants(root: Path) -> list[str]:
    errors: list[str] = []
    manifest_order = tuple(layer for layer, _ in ARCHIVE_MANIFESTS)
    if manifest_order != EXPECTED_ARCHIVE_LAYERS:
        errors.append(f"L06: common.ARCHIVE_MANIFESTS order {manifest_order} != {EXPECTED_ARCHIVE_LAYERS}")
    # Check active build scripts never use FixedTable03 on CharacterParam 0970
    active_builders = [
        root / "仁王3武技槽位魔改" / "build_data" / "build_v3_archives.py",
        root / "仁王3冲A滑板鞋优化" / "build" / "build_dash_skates_mod.py",
        root / "仁王3妖怪技变身复活" / "re_yokai_v41" / "build_yokai_v41_archive_patch.py",
    ]
    for bp in active_builders:
        if not bp.exists():
            continue
        txt = bp.read_text(encoding="utf-8", errors="replace")
        if "FixedTable03" in txt and ("970" in txt or "0x3CA" in txt.upper()):
            errors.append(f"L06: {bp.relative_to(root).as_posix()} references FixedTable03 with a03[0970] (stride bug)")
    return errors


def check_l07_release_templates(root: Path) -> list[str]:
    errors: list[str] = []
    tpl_dir = root / "tools" / "release" / "templates"
    if not tpl_dir.exists():
        return errors
    for p in sorted(tpl_dir.iterdir()):
        if not p.is_file():
            continue
        txt = p.read_text(encoding="utf-8-sig", errors="replace")
        m = RE_LEAKED_PATH.search(txt)
        if m:
            errors.append(f"L07: release template '{p.name}' leaks local path '{m.group(0)}'")
    return errors


def check_l08_agent_doc_commands(root: Path) -> list[str]:
    errors: list[str] = []
    agent_docs = [root / "AGENTS.md"]
    skills_dir = root / ".agents" / "skills"
    if skills_dir.exists():
        agent_docs.extend(sorted(skills_dir.rglob("*.md")))
    for p in agent_docs:
        if not p.exists():
            continue
        for ln_no, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if RE_BARE_PYTHON_CMD.search(line):
                errors.append(
                    f"L08: {p.relative_to(root).as_posix()}:{ln_no} uses bare 'python tools/harness/...' "
                    "(fails under WindowsApps alias; use explicit interpreter path)"
                )
    return errors


def check_l09_hijack_report(generated: Path, hijacks: dict) -> list[str]:
    errors: list[str] = []
    rpt = generated / "hijack_report.md"
    if not rpt.exists():
        return ["L09: engine_db/generated/hijack_report.md missing"]
    txt = rpt.read_text(encoding="utf-8")
    if "**ERRORS: 0**" not in txt:
        errors.append("L09: engine_db/generated/hijack_report.md does not report ERRORS: 0")
    global_vanilla = [
        h["id"]
        for h in hijacks.get("hooks", [])
        if h.get("scope") == "global" and parse_shared_with_vanilla(h.get("shared_with_vanilla")) == SharedWithVanilla.YES
    ]
    for hid in global_vanilla:
        if f"- {hid} " not in txt:
            errors.append(f"L09: hijack_report.md missing global vanilla-shared hook {hid} (re-run check_hijacks.py)")
    return errors


def check_l10_no_duplicate_harness_parsers(root: Path) -> list[str]:
    """Prevent recurring ablation failure mode: duplicating log_stats.py RE_LINE/RE_TAG regexes."""
    errors: list[str] = []
    hdir = root / "tools" / "harness"
    if not hdir.exists():
        return errors
    dup_re = re.compile(r're\.compile\s*\(\s*r?["\']\^\\\[\(\\d\\d:\\d\\d:\\d\\d')
    for p in sorted(hdir.glob("*.py")):
        if p.name in ("log_stats.py", "lint_repo.py") or p.name.startswith("test_"):
            continue
        txt = p.read_text(encoding="utf-8", errors="replace")
        if dup_re.search(txt):
            errors.append(
                f"L10: {p.relative_to(root).as_posix()} duplicates log_stats.RE_LINE regex; import parse_yokai_log from log_stats"
            )
    return errors


def check_l11_no_stale_handoff_files(root: Path) -> list[str]:
    """Prevent resurrection of ablation-eliminated stale handoff/progress prose files."""
    errors: list[str] = []
    for fname in ("HANDOFF_FOR_NEXT_AGENT.md", "PROGRESS.md"):
        if (root / fname).exists():
            errors.append(f"L11: stale prose file '{fname}' was eliminated by ablation; use git log and log_stats.py instead")
    return errors


def run_lint(root: Path = ROOT, strict_docs: bool = True) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warns: list[str] = []
    errors.extend(check_l01_no_new_version_dirs(root))
    hijacks, db_errs = check_l02_l03_engine_db(root / "engine_db")
    errors.extend(db_errs)
    e4, w4 = check_l04_guarded_hooks(hijacks, CPP_SOURCES if root == ROOT else {})
    errors.extend(e4)
    warns.extend(w4)
    e5, w5 = check_l05_pe_imports(root)
    errors.extend(e5)
    warns.extend(w5)
    errors.extend(check_l06_archive_invariants(root))
    errors.extend(check_l07_release_templates(root))
    doc_issues = check_l08_agent_doc_commands(root)
    if strict_docs:
        errors.extend(doc_issues)
    else:
        warns.extend(doc_issues)
    errors.extend(check_l09_hijack_report(root / "engine_db" / "generated", hijacks))
    errors.extend(check_l10_no_duplicate_harness_parsers(root))
    errors.extend(check_l11_no_stale_handoff_files(root))
    return errors, warns


def main() -> int:
    import argparse

    ap = argparse.ArgumentParser()
    ap.add_argument("--warn-docs", action="store_true", help="Downgrade L08 doc command issues to warnings")
    args = ap.parse_args()
    errors, warns = run_lint(ROOT, strict_docs=not args.warn_docs)
    print(f"[lint_repo] ERRORS={len(errors)} WARNINGS={len(warns)}")
    for e in errors:
        print("  ERROR", e)
    for w in warns:
        print("  WARN ", w)
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
