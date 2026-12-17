#!/usr/bin/env python3
"""Hijack registry checker — the conflict gate for every mod build.

  1. Re-scans the in-game C++ sources (scan_sources.py).
  2. Every detected hook / ctx rewrite / game-memory write / native call must be
     registered in engine_db/hijacks.yaml, and native callers must be allowed owners.
  3. Reads all archive build manifests and reports every archive entry patched by more
     than one layer, plus entries that touch tables declared shared with vanilla.
  4. Reads loose-file manifests (and optionally the live mods/ dir) for KTID collisions.
  5. Writes engine_db/generated/hijack_report.md

Exit code 1 if anything is unregistered / disallowed (use in CI / before deploy).

Usage:
  python tools/harness/check_hijacks.py [--game-dir <NIOH3_GAME_DIR>]
"""
from __future__ import annotations

import argparse
import fnmatch
import re
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import (ARCHIVE_MANIFESTS, ENGINE_DB, GENERATED, LOOSE_MANIFESTS, ROOT, dump_json,  # noqa: E402
                    load_json, load_yaml, rel)
import scan_sources  # noqa: E402


def base(p: str) -> str:
    return p.replace("\\", "/").split("/")[-1]


def match_entry(entries, file: str, key: str, value: str, project: str | None = None):
    for e in entries:
        m = e.get("match", {})
        if not fnmatch.fnmatch(base(file), m.get("file", "*")):
            continue
        if project and m.get("project") and m["project"] != project:
            continue
        if m.get("project") and not project:
            continue
        if fnmatch.fnmatch(value or "", m.get(key, "*")):
            return e
    return None


def archive_patches() -> dict[tuple[str, int], list[str]]:
    """(archive, entry_index) -> [layer, ...] in stack order."""
    out: dict[tuple[str, int], list[str]] = defaultdict(list)
    for layer, path in ARCHIVE_MANIFESTS:
        if not path.exists():
            print(f"[warn] manifest missing: {rel(path)}")
            continue
        j = load_json(path)
        if layer == "uss":
            for w in (j.get("weapons") or {}).values():
                if isinstance(w, dict) and "archive_01_entry" in w:
                    out[("a01", int(w["archive_01_entry"]))].append("uss")
            for idx in (294, 917):
                out[("a03", idx)].append("uss")
        elif layer == "skates":
            for w in (j.get("weapons") or {}).values():
                if isinstance(w, dict) and "archive_01_idx" in w:
                    out[("a01", int(w["archive_01_idx"]))].append("skates")
        elif layer == "yokai":
            for e in j.get("patched_a01_entries", []):
                out[("a01", int(e["a01_idx"]))].append("yokai:" + e.get("track", "?"))
            a03 = j.get("patched_a03_entry")
            if a03:
                out[("a03", int(a03["entry_index"]))].append("yokai:a03_row%s" % a03.get("row_index"))
    return out


def loose_overrides(game_dir: Path | None):
    by_rid: dict[str, list[str]] = defaultdict(list)
    for owner, path in LOOSE_MANIFESTS:
        if path.exists():
            for f in load_json(path).get("files", []):
                by_rid[f["rid"].upper()].append(f"{owner}:{f.get('category', '')}")
    live = {}
    if game_dir:
        mods = game_dir / "mods"
        try:
            for p in [mods, *[d for d in mods.iterdir() if d.is_dir()]]:
                for f in p.iterdir():
                    m = re.match(r"^(?:0x)?([0-9A-Fa-f]{8})\.", f.name)
                    if f.is_file() and m:
                        live.setdefault("0X" + m.group(1).upper(), []).append(p.name)
        except OSError as ex:
            print(f"[warn] cannot read live mods dir ({ex}); skipping live KTID collision check")
    return by_rid, live


def is_shared_with_vanilla(val) -> bool:
    if isinstance(val, bool):
        return val
    return str(val).strip().lower() in ("yes", "true", "1")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--game-dir", type=Path, default=None)
    ap.add_argument("--no-write", action="store_true", help="Check only; do not rewrite engine_db/generated/*")
    args = ap.parse_args()

    reg = load_yaml(ENGINE_DB / "hijacks.yaml")
    idx = scan_sources.scan()
    if not args.no_write:
        dump_json(idx, GENERATED / "source_index.json")
    errors: list[str] = []
    warns: list[str] = []
    used_ids: set[str] = set()

    has_cpp_sources = any(
        any(src_dir.glob("*.cpp")) or any(src_dir.glob("*.hpp"))
        for src_dir in scan_sources.CPP_SOURCES.values()
        if src_dir.exists()
    )

    # ---- hooks
    for h in idx["hooks"]:
        e = match_entry(reg["hooks"], h["file"], "symbol", h["symbol"], h["project"] if h["project"] != "yokai" else None)
        if not e:
            errors.append(f"UNREGISTERED HOOK {h['kind']} {h['symbol']} -> {h['target']} ({h['file']}:{h['line']})")
        else:
            used_ids.add(e["id"])
    if has_cpp_sources:
        for e in reg["hooks"]:
            if e["id"] not in used_ids:
                warns.append(f"STALE hook entry {e['id']} ({e['match']}) not found in sources")
    else:
        warns.append("CPP_SOURCES absent on disk (gitignored build_plugin/); skipped C++ hook/ctx/mem/native scan")

    # ---- ctx mutations
    for c in idx["ctx_mutations"]:
        e = match_entry(reg["ctx_mutations"], c["file"], "function", c["function"])
        if not e:
            errors.append(f"UNREGISTERED CTX REWRITE ctx.{c['register']} in {c['function']} ({c['file']}:{c['line']})")
        else:
            used_ids.add(e["id"])

    # ---- memory writes
    for m in idx["mem_writes"]:
        e = match_entry(reg["mem_writes"], m["file"], "function", m["function"])
        if not e:
            errors.append(f"UNREGISTERED MEM WRITE {m['base']}+{m['offset']} in {m['function']} ({m['file']}:{m['line']})")
        else:
            used_ids.add(e["id"])

    # ---- native calls
    mut = reg.get("native_mutating", {})
    ro = set(reg.get("native_readonly", []))
    callers: dict[str, set] = defaultdict(set)
    for c in idx["native_calls"]:
        s, owner = c["symbol"], c["owner"]
        callers[s].add(owner)
        if s in mut:
            allowed = mut[s].get("allowed_owners", [])
            if owner not in allowed and "*" not in allowed:
                errors.append(f"DISALLOWED NATIVE CALLER {owner} -> {s} ({c['file']}:{c['line']}); add to allowed_owners only after arbitration review")
        elif s not in ro:
            errors.append(f"UNCLASSIFIED NATIVE CALL {s} by {owner} ({c['file']}:{c['line']}); classify as native_mutating or native_readonly")

    # ---- archive patches
    patches = archive_patches()
    multi = {k: v for k, v in patches.items() if len({x.split(':')[0] for x in v}) > 1}

    # ---- loose overrides
    by_rid, live = loose_overrides(args.game_dir)
    rid_conflicts = {k: v for k, v in by_rid.items() if len(v) > 1}
    live_conflicts = {k: v for k, v in live.items() if len(v) > 1}
    for k, v in live_conflicts.items():
        errors.append(f"LIVE KTID COLLISION {k} provided by {v}")

    # ---- risk summary
    risky = [e for e in reg["hooks"] if e.get("scope") == "global" and is_shared_with_vanilla(e.get("shared_with_vanilla"))]
    unverified = [e for e in reg["hooks"] if not e.get("scope_verified")]
    shared_native = {s: sorted(o) for s, o in callers.items() if s in mut and len(o) > 1}

    # ---- report
    L = ["# Hijack report (auto-generated by tools/harness/check_hijacks.py — do not edit)", ""]
    L += [f"- hooks detected: **{len(idx['hooks'])}**, ctx rewrites: **{len(idx['ctx_mutations'])}**, "
          f"mem-write sites: **{len(idx['mem_writes'])}**, native call sites: **{len(idx['native_calls'])}**",
          f"- archive entries patched: **{len(patches)}**, by >1 layer: **{len(multi)}**",
          f"- loose overrides (manifests): **{len(by_rid)}**, live KTID collisions: **{len(live_conflicts)}**",
          f"- **ERRORS: {len(errors)}**, warnings: {len(warns)}", ""]
    if errors:
        L += ["## Errors (must fix before deploy)", ""] + [f"- {x}" for x in errors] + [""]
    if warns:
        L += ["## Warnings", ""] + [f"- {x}" for x in warns] + [""]
    L += ["## Global-scope hooks on vanilla-shared code (highest conflict risk)", ""]
    L += [f"- {e['id']} `{e['target']}` — {e['effect']} (owner {e['owner']})" for e in risky] + [""]
    L += [f"## Hooks whose guard is NOT yet verified: {len(unverified)} / {len(reg['hooks'])}", ""]
    L += ["## Mutating native functions called by several subsystems (need an arbiter)", ""]
    L += [f"- `{s}`: {', '.join(o)}" for s, o in sorted(shared_native.items())] + [""]
    L += ["## Archive entries patched by more than one layer", "", "| archive | entry | layers (bottom→top) |", "|---|---|---|"]
    L += [f"| {a} | {i} | {' → '.join(v)} |" for (a, i), v in sorted(multi.items())] + [""]
    L += ["## Declared vanilla-shared tables", ""]
    L += [f"- {t['table']} {t.get('index', t.get('range', ''))}: shared with {t['shared_with']} (risk {t['risk']})" for t in reg.get("shared_tables", [])] + [""]
    L += ["## Borrowed native IDs", ""]
    L += [f"- {i['id']} [{i['owner']}] {i['what']} (shared_with_vanilla: {i['shared_with_vanilla']})" for i in reg.get("id_reuse", [])] + [""]
    if rid_conflicts:
        L += ["## KTID declared by several manifests", ""] + [f"- {k}: {v}" for k, v in rid_conflicts.items()] + [""]
    yk = sorted(i for (a, i), v in patches.items() if a == "a01" and any(x.startswith("yokai") for x in v))
    L += ["## All archive entries by layer", ""]
    for layer in ("uss", "skates", "yokai"):
        ents = sorted(f"{a}[{i}]" for (a, i), v in patches.items() if any(x.split(':')[0] == layer for x in v))
        L += [f"- **{layer}** ({len(ents)}): {', '.join(ents)}"]
    out = GENERATED / "hijack_report.md"
    if not args.no_write:
        out.write_text("\n".join(L) + "\n", encoding="utf-8", newline="\n")

    print(f"[hijacks] hooks={len(idx['hooks'])} ctx={len(idx['ctx_mutations'])} memw={len(idx['mem_writes'])} "
          f"native={len(idx['native_calls'])} archive_entries={len(patches)} multi_layer={len(multi)} yokai_a01={len(yk)}")
    print(f"[hijacks] ERRORS={len(errors)} WARNINGS={len(warns)} -> {rel(out)}")
    for x in errors[:40]:
        print("  ERROR", x)
    for x in warns[:20]:
        print("  WARN ", x)
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
