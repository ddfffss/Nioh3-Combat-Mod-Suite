#!/usr/bin/env python3
"""Import / refresh engine_db/functions.yaml and engine_db/ids.yaml from the C++ sources.

engine_db is the SINGLE SOURCE OF TRUTH for engine knowledge (functions, globals, IDs).
This importer seeds it from what the code currently hardcodes, and on later runs only
ADDS new items / flags vanished ones. Curated fields (status, evidence, notes, aliases,
meaning) are never overwritten.

Usage:
  python tools/harness/import_engine_db.py            # seed or merge
"""
from __future__ import annotations

import copy
import re
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import CPP_SOURCES, ENGINE_DB, YOKAI, dump_yaml, load_yaml, rel  # noqa: E402

AOB_HPP = YOKAI / "build_plugin" / "src" / "aob_patterns_generated.hpp"
RE_AOB = re.compile(
    r'\{AobId::(\w+),\s*"(\w+)",\s*"(\w+)",\s*0x([0-9A-Fa-f]+)u,\s*(\d+)u,\s*(\d+)u,\s*(true|false),\s*(true|false),'
    r"\s*\{([^}]*)\},\s*\{([^}]*)\}\}"
)
RE_CONST = re.compile(r"constexpr\s+([\w:]+)\s+(k\w+)\s*=\s*(0x[0-9A-Fa-f]+)u?(?:LL|ULL)?\s*;(.*)$")

CURATED_FUNC_FIELDS = ("status", "evidence", "aliases", "notes", "meaning", "signature")
CURATED_ID_FIELDS = ("category", "meaning", "shared_with_vanilla", "status", "evidence", "notes")


def parse_aobs() -> list[dict]:
    text = AOB_HPP.read_text(encoding="utf-8")
    out = []
    for m in RE_AOB.finditer(text):
        name, _, source, rva, aob_off, length, masked, optional, bytes_s, mask_s = m.groups()
        n = int(length)
        b = [int(x, 16) for x in bytes_s.split(",")][:n]
        k = [int(x, 16) for x in mask_s.split(",")][:n]
        pattern = " ".join(f"{bb:02X}" if kk == 0xFF else "??" for bb, kk in zip(b, k))
        out.append(dict(name=name, rva=f"0x{int(rva, 16):08X}", source_spec=source, aob_offset=int(aob_off),
                        pattern=pattern, masked_unique=masked == "true", optional=optional == "true"))
    return out


def parse_consts() -> list[dict]:
    out = []
    for project, src in CPP_SOURCES.items():
        for path in sorted(list(src.glob("*.hpp")) + list(src.glob("*.cpp"))):
            if path.name == AOB_HPP.name:
                continue
            for i, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                m = RE_CONST.search(line)
                if m:
                    ctype, name, val, rest = m.groups()
                    comment = rest.split("//", 1)[1].strip() if "//" in rest else ""
                    out.append(dict(name=name, value=val.upper().replace("0X", "0x"), ctype=ctype,
                                    defined_in=f"{rel(path)}:{i}", code_comment=comment, project=project))
    return out


def guess_category(name: str) -> str:
    n = name.lower()
    for key, cat in (("rva", "global_rva"), ("action", "action_id"), ("anim", "action_id"), ("mot", "motion_id"),
                     ("vfx", "effect_id"), ("effect", "effect_id"), ("eff", "effect_id"), ("se", "sound_id"),
                     ("sound", "sound_id"), ("chara", "chara_id"), ("slot", "child_slot"), ("off", "struct_offset"),
                     ("item", "item_id"), ("gs", "guardian_spirit")):
        if key in n:
            return cat
    return "uncategorized"


def merge(existing: list[dict] | None, fresh: list[dict], key_fn, curated: tuple[str, ...], defaults: dict) -> list[dict]:
    old = {key_fn(e): e for e in (existing or [])}
    merged, seen = [], set()
    for f in fresh:
        fk = key_fn(f)
        e = copy.deepcopy(defaults)
        e.update(f)
        if fk in old:
            for c in curated:
                if c in old[fk]:
                    e[c] = copy.deepcopy(old[fk][c])
        merged.append(e)
        seen.add(fk)
    for k, e in old.items():
        if k not in seen:
            e = copy.deepcopy(e)
            if e.get("source_spec") != "re_db":
                e["status"] = "VANISHED_FROM_CODE"
            merged.append(e)
    return merged


def main() -> int:
    funcs = parse_aobs()
    by_rva = defaultdict(list)
    for f in funcs:
        by_rva[f["rva"]].append(f["name"])
    for f in funcs:
        others = [n for n in by_rva[f["rva"]] if n != f["name"]]
        if others:
            f["same_rva_as"] = others  # duplicate entry under another name -> needs consolidation

    fpath = ENGINE_DB / "functions.yaml"
    old = load_yaml(fpath)["functions"] if fpath.exists() else None
    merged = merge(old, funcs, lambda x: x["name"], CURATED_FUNC_FIELDS,
                   dict(status="imported_unreviewed", evidence=[], notes=""))
    dump_yaml(dict(
        _doc="Engine functions / hook sites for Nioh3.exe. status: verified | inferred | imported_unreviewed | wrong | VANISHED_FROM_CODE. "
             "evidence: list of file paths / Ghidra refs / log lines that prove the meaning.",
        game_build="2.0.2.0",
        functions=merged), fpath)

    consts = parse_consts()
    for c in consts:
        c["category"] = guess_category(c["name"])
    ipath = ENGINE_DB / "ids.yaml"
    old = load_yaml(ipath)["ids"] if ipath.exists() else None
    merged_ids = merge(old, consts, lambda x: (x.get("project", ""), x["name"]), CURATED_ID_FIELDS,
                       dict(meaning="", shared_with_vanilla="unknown", status="imported_unreviewed", evidence=[]))
    dump_yaml(dict(
        _doc="Constants hardcoded by the plugins (global RVAs, action/motion/effect/chara IDs, offsets). "
             "shared_with_vanilla: yes | no | unknown — whether vanilla game content also uses this ID.",
        game_build="2.0.2.0",
        ids=merged_ids), ipath)

    dups = {r: n for r, n in by_rva.items() if len(n) > 1}
    print(f"[engine_db] functions={len(funcs)} (duplicate RVAs: {len(dups)}) ids={len(consts)}")
    for r, n in sorted(dups.items()):
        print(f"  DUP {r}: {', '.join(n)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
