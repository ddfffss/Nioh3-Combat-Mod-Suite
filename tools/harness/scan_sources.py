#!/usr/bin/env python3
"""Scan in-game C++ sources for every engine interception point.

Detects (heuristically, but deterministically):
  * hooks         : SafetyHook mid/inline hooks, WndProc subclassing
  * ctx_mutation  : mid-hook register rewrites (ctx.rax = ..., ctx.rip = ...)
  * mem_write     : raw writes to game memory through base+0xOFFSET casts, memset/memcpy
  * native_call   : calls through resolved native function pointers (fn_xxx(...))
  * hex_census    : hardcoded hex literals (offsets / IDs) per file

Output: engine_db/generated/source_index.json  (consumed by check_hijacks.py)

Usage:  python tools/harness/scan_sources.py
"""
from __future__ import annotations

import re
import sys
from collections import Counter, defaultdict

sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from common import CPP_SOURCES, FILE_OWNER, GENERATED, dump_json, enclosing_functions, rel  # noqa: E402

RE_INSTALL_MID = re.compile(
    r"Install(Optional)?MidHook\(\s*(\w+)\s*,\s*resolved\.Addr\(yokai::AobId::(\w+)\)\s*,\s*&(\w+)", re.S
)
RE_CREATE = re.compile(r"safetyhook::(MidHook|InlineHook)::create\(\s*([\w\.\->]+)\s*,\s*&?(\w+)")
RE_WNDPROC = re.compile(r"SetWindowLongPtrW\(\s*\w+\s*,\s*GWLP_WNDPROC\s*,\s*reinterpret_cast<LONG_PTR>\(&(\w+)\)")
RE_CTX = re.compile(r"\bctx\.(r[a-z0-9]{1,3}|rip|xmm\d+)\b\s*(=|\|=|&=|\+=|-=)(?!=)")
RE_MEMW = re.compile(
    r"\*\s*reinterpret_cast<\s*(?:volatile\s+)?([\w:]+)\s*\*\s*>\(\s*([\w\.\->]+)\s*\+\s*(0x[0-9A-Fa-f]+)[^)]*\)\s*(=|\|=|&=|\+=|-=|\^=)(?!=)"
)
RE_MEMSET = re.compile(r"\b(?:std::)?(memset|memcpy|memmove)\(\s*([^,]+),")
RE_NATIVE = re.compile(r"(?<![\w>])(?:[\w\.]+(?:\.|->))?(fn_\w+)\s*\(")
RE_HEX = re.compile(r"\b0x[0-9A-Fa-f]{3,8}\b")

SKIP_FILES = {"aob_patterns_generated.hpp", "soul_cores_84_default.hpp"}


def scan() -> dict:
    hooks, ctx_muts, mem_writes, native_calls = [], [], [], []
    hex_census: dict[str, dict[str, int]] = {}

    for project, src_dir in CPP_SOURCES.items():
        for path in sorted(list(src_dir.glob("*.cpp")) + list(src_dir.glob("*.hpp"))):
            if path.name in SKIP_FILES:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            lines = text.splitlines()
            funcs = enclosing_functions(lines)
            owner = FILE_OWNER.get(path.name, f"{project}.{path.stem}")
            file_rel = rel(path)

            def line_of(pos: int) -> int:
                return text.count("\n", 0, pos) + 1

            # ---- hooks (multi-line regexes on full text)
            for m in RE_INSTALL_MID.finditer(text):
                hooks.append(dict(project=project, file=file_rel, line=line_of(m.start()), kind="mid_hook",
                                  optional=bool(m.group(1)), handle=m.group(2), target=m.group(3),
                                  symbol=m.group(4), owner=owner))
            for m in RE_CREATE.finditer(text):
                if m.group(2) in ("addr",):  # generic InstallMidHook helper body, already covered
                    continue
                hooks.append(dict(project=project, file=file_rel, line=line_of(m.start()),
                                  kind="mid_hook" if m.group(1) == "MidHook" else "inline_hook",
                                  optional=False, handle="", target=m.group(2), symbol=m.group(3), owner=owner))
            for m in RE_WNDPROC.finditer(text):
                hooks.append(dict(project=project, file=file_rel, line=line_of(m.start()), kind="wndproc_subclass",
                                  optional=False, handle="", target="GWLP_WNDPROC", symbol=m.group(1), owner=owner))

            # ---- per-line detections
            census = Counter()
            for i, line in enumerate(lines):
                code = line.split("//", 1)[0]
                if not code.strip():
                    continue
                ln = i + 1
                for m in RE_CTX.finditer(code):
                    ctx_muts.append(dict(project=project, file=file_rel, line=ln, function=funcs[i],
                                         register=m.group(1), code=code.strip(), owner=owner))
                for m in RE_MEMW.finditer(code):
                    mem_writes.append(dict(project=project, file=file_rel, line=ln, function=funcs[i],
                                           base=m.group(2), offset=m.group(3).upper().replace("0X", "0x"),
                                           type=m.group(1), code=code.strip(), owner=owner))
                for m in RE_MEMSET.finditer(code):
                    mem_writes.append(dict(project=project, file=file_rel, line=ln, function=funcs[i],
                                           base=m.group(2).strip(), offset=m.group(1), type="bulk",
                                           code=code.strip(), owner=owner))
                if "Fn " not in code and "= nullptr" not in code and "reinterpret_cast<" not in code:
                    for m in RE_NATIVE.finditer(code):
                        native_calls.append(dict(project=project, file=file_rel, line=ln, function=funcs[i],
                                                 symbol=m.group(1), owner=owner))
                for m in RE_HEX.finditer(code):
                    census[m.group(0).upper().replace("0X", "0x")] += 1
            if census:
                hex_census[file_rel] = dict(census.most_common())

    # summary of native call fan-in (who calls what)
    fan_in: dict[str, set] = defaultdict(set)
    for c in native_calls:
        fan_in[c["symbol"]].add(c["owner"])
    shared_native = {k: sorted(v) for k, v in fan_in.items() if len(v) > 1}

    return dict(
        hooks=hooks,
        ctx_mutations=ctx_muts,
        mem_writes=mem_writes,
        native_calls=native_calls,
        native_calls_shared_by_subsystems=shared_native,
        hex_census=hex_census,
        counts=dict(hooks=len(hooks), ctx_mutations=len(ctx_muts), mem_writes=len(mem_writes),
                    native_calls=len(native_calls), native_symbols=len(fan_in)),
    )


def main() -> int:
    idx = scan()
    out = GENERATED / "source_index.json"
    dump_json(idx, out)
    c = idx["counts"]
    print(f"[scan] hooks={c['hooks']} ctx_mutations={c['ctx_mutations']} mem_writes={c['mem_writes']} "
          f"native_calls={c['native_calls']} (distinct {c['native_symbols']}) -> {rel(out)}")
    for sym, owners in sorted(idx["native_calls_shared_by_subsystems"].items()):
        print(f"  shared native call {sym}: {', '.join(owners)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
