#!/usr/bin/env python3
"""Offline AOB & RIP-relative target scanner for Nioh 3 split09 plugins (v2.02.0 / v3.0.1.0).

Loads extracted AOB patterns from plugin_inventory.json, scans a captured runtime-code directory
({text,rdata,pdata}.bin + optional capture.json), and outputs a structured JSON + table report.

Strictly read-only on runtime dumps and inventory files.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

DEFAULT_INVENTORY = Path(__file__).resolve().parent / "plugin_inventory.json"


def hex_rva(val: int | None) -> str | None:
    if val is None:
        return None
    if val < 0:
        return f"-0x{-val:X}"
    return f"0x{val:08X}"


def hex_delta(val: int | None) -> str | None:
    if val is None:
        return None
    return f"+0x{val:X}" if val >= 0 else f"-0x{-val:X}"


def best_contiguous_anchor(pat: bytes, mask: bytes) -> tuple[int, bytes]:
    """Find the longest contiguous non-wildcard run in (pat, mask) for C-speed bytes.find()."""
    best_start = -1
    best_len = 0
    cur_start = -1
    for i, m in enumerate(mask):
        if m != 0:
            if cur_start < 0:
                cur_start = i
            cur_len = i - cur_start + 1
            if cur_len > best_len:
                best_start = cur_start
                best_len = cur_len
        else:
            cur_start = -1
    if best_len <= 0:
        return -1, b""
    return best_start, pat[best_start : best_start + best_len]


def scan_buffer(
    haystack: bytes,
    section_rva: int,
    pat: bytes,
    mask: bytes,
    max_matches: int = 32,
) -> tuple[int, list[int]]:
    """Scan haystack for all matches of (pat, mask). Returns (total_count, sample_match_rvas)."""
    pat_len = len(pat)
    hay_len = len(haystack)
    if pat_len == 0 or pat_len != len(mask) or hay_len < pat_len:
        return 0, []

    anchor_start, anchor = best_contiguous_anchor(pat, mask)
    if anchor_start < 0:
        return 0, []

    is_exact = len(anchor) == pat_len
    check_indices = (
        ()
        if is_exact
        else tuple(
            i
            for i in range(pat_len)
            if mask[i] != 0 and not (anchor_start <= i < anchor_start + len(anchor))
        )
    )

    total = 0
    sample: list[int] = []
    search_pos = anchor_start
    max_anchor_pos = hay_len - (pat_len - anchor_start)

    while search_pos <= max_anchor_pos:
        idx = haystack.find(anchor, search_pos, max_anchor_pos + len(anchor))
        if idx < 0:
            break
        cand = idx - anchor_start
        matched = True
        if not is_exact:
            for j in check_indices:
                if haystack[cand + j] != pat[j]:
                    matched = False
                    break
        if matched:
            total += 1
            if len(sample) < max_matches:
                sample.append(section_rva + cand)
        search_pos = idx + 1

    return total, sample


def status_from_count(count: int) -> str:
    if count == 1:
        return "PASS"
    if count == 0:
        return "MISSING"
    return "AMBIGUOUS"


def decode_rip_target(
    haystack: bytes,
    section_rva: int,
    resolved_rva: int,
    rip_spec: dict[str, Any],
    image_size: int | None,
) -> dict[str, Any]:
    """Decode RIP-relative memory operand or E8 rel32 call target from resolved_rva."""
    insn_rva = resolved_rva + int(rip_spec["from_resolved_offset"])
    off = insn_rva - section_rva
    disp_off = int(rip_spec["disp_offset"])
    insn_len = int(rip_spec["insn_len"])
    kind = rip_spec["kind"]

    result: dict[str, Any] = {
        "target_name": rip_spec["target_name"],
        "kind": kind,
        "insn_rva": hex_rva(insn_rva),
        "expected_v202_target_rva": rip_spec["expected_target_rva"],
        "resolved_target_rva": None,
        "delta_from_v202": None,
        "opcode_ok": False,
        "in_image_bounds": None,
        "matches_v202_expected": False,
        "ok": False,
    }

    if off < 0 or off + insn_len > len(haystack):
        result["error"] = "instruction_out_of_section_bounds"
        return result

    opcode_ok = True
    if kind == "e8_call":
        opcode_ok = haystack[off] == 0xE8
    result["opcode_ok"] = opcode_ok
    if not opcode_ok:
        result["error"] = f"unexpected_opcode_0x{haystack[off]:02X}_expected_0xE8"
        return result

    disp = struct.unpack_from("<i", haystack, off + disp_off)[0]
    target_rva = insn_rva + insn_len + disp
    expected_target = int(rip_spec["expected_target_rva"], 16)
    in_bounds = (0 <= target_rva < image_size) if image_size is not None else True

    result["resolved_target_rva"] = hex_rva(target_rva)
    result["delta_from_v202"] = hex_delta(target_rva - expected_target)
    result["in_image_bounds"] = in_bounds
    result["matches_v202_expected"] = target_rva == expected_target
    result["ok"] = opcode_ok and in_bounds
    return result


def load_runtime_sections(
    runtime_dir: Path,
    text_rva_override: int | None,
    rdata_rva_override: int | None,
    pdata_rva_override: int | None,
) -> tuple[dict[str, tuple[int, bytes]], dict[str, Any]]:
    meta: dict[str, Any] = {"runtime_dir": str(runtime_dir), "capture_json_found": False}
    sections: dict[str, tuple[int, bytes]] = {}

    cap_path = runtime_dir / "capture.json"
    if cap_path.is_file():
        cap = json.loads(cap_path.read_text("utf-8"))
        meta["capture_json_found"] = True
        meta["exe_sha256"] = cap.get("exe_sha256")
        meta["module_base"] = cap.get("module_base")
        meta["image_size"] = int(cap["image_size"]) if cap.get("image_size") is not None else None
        meta["captured_at_utc"] = cap.get("captured_at_utc")
        for sec in cap.get("sections", []):
            name = sec["name"]
            fpath = runtime_dir / sec["file"]
            if fpath.is_file():
                rva = int(sec["rva"])
                if name == ".text" and text_rva_override is not None:
                    rva = text_rva_override
                elif name == ".rdata" and rdata_rva_override is not None:
                    rva = rdata_rva_override
                elif name == ".pdata" and pdata_rva_override is not None:
                    rva = pdata_rva_override
                sections[name] = (rva, fpath.read_bytes())
    else:
        meta["image_size"] = None
        defaults = [
            (".text", "text.bin", text_rva_override if text_rva_override is not None else 0x1000),
            (".rdata", "rdata.bin", rdata_rva_override),
            (".pdata", "pdata.bin", pdata_rva_override),
        ]
        for sec_name, fname, rva in defaults:
            fpath = runtime_dir / fname
            if fpath.is_file() and rva is not None:
                sections[sec_name] = (rva, fpath.read_bytes())

    if ".text" not in sections:
        raise FileNotFoundError(f"Could not load .text (text.bin) from {runtime_dir}")

    meta["loaded_sections"] = {
        k: {"rva": hex_rva(v[0]), "bytes": len(v[1])} for k, v in sections.items()
    }
    return sections, meta


def scan_entry(
    entry: dict[str, Any],
    sections: dict[str, tuple[int, bytes]],
    primary_mode: str,
    image_size: int | None,
) -> dict[str, Any]:
    sec_name = entry.get("section", ".text")
    sec_rva, buf = sections[sec_name]
    pat = bytes.fromhex(entry["bytes_hex"])
    src_mask = bytes.fromhex(entry["source_mask_hex"])
    reloc_mask = bytes.fromhex(entry["reloc_mask_hex"])
    exact_mask = bytes([0xFF] * len(pat))
    rva_delta = int(entry.get("rva_delta", 0))
    expected_rva = int(entry["expected_rva"], 16)

    def run_mode(mask: bytes) -> dict[str, Any]:
        cnt, hits = scan_buffer(buf, sec_rva, pat, mask)
        st = status_from_count(cnt)
        resolved = (hits[0] + rva_delta) if cnt == 1 else None
        return {
            "status": st,
            "match_count": cnt,
            "resolved_rva": hex_rva(resolved),
            "delta_from_v202": hex_delta(resolved - expected_rva) if resolved is not None else None,
            "matches_v202_expected_rva": (resolved == expected_rva) if resolved is not None else False,
            "sample_match_rvas": [hex_rva(h) for h in hits[:8]],
        }

    res_exact = run_mode(exact_mask)
    res_source = res_exact if src_mask == exact_mask else run_mode(src_mask)
    if reloc_mask == src_mask:
        res_reloc = res_source
    elif reloc_mask == exact_mask:
        res_reloc = res_exact
    else:
        res_reloc = run_mode(reloc_mask)

    mode_map = {
        "source_masked": res_source,
        "exact": res_exact,
        "reloc_masked": res_reloc,
    }
    primary = mode_map[primary_mode]

    rip_result = None
    if entry.get("rip_decode"):
        # Decode using primary mode if uniquely resolved; otherwise fall back to reloc_masked for diagnostics.
        chosen_rva_str = primary["resolved_rva"]
        chosen_via = primary_mode
        if chosen_rva_str is None and res_reloc["resolved_rva"] is not None:
            chosen_rva_str = res_reloc["resolved_rva"]
            chosen_via = "reloc_masked_fallback"
        if chosen_rva_str is not None:
            rip_result = decode_rip_target(
                buf, sec_rva, int(chosen_rva_str, 16), entry["rip_decode"], image_size
            )
            rip_result["decoded_via"] = chosen_via
        else:
            rip_result = {
                "target_name": entry["rip_decode"]["target_name"],
                "kind": entry["rip_decode"]["kind"],
                "expected_v202_target_rva": entry["rip_decode"]["expected_target_rva"],
                "resolved_target_rva": None,
                "ok": False,
                "decoded_via": None,
                "error": "anchor_not_uniquely_resolved",
            }

    return {
        "id": entry["id"],
        "name": entry["name"],
        "category": entry.get("category"),
        "scan_kind": entry.get("scan_kind"),
        "optional": bool(entry.get("optional", False)),
        "expected_v202_rva": entry["expected_rva"],
        "rva_delta": rva_delta,
        "status": primary["status"],
        "match_count": primary["match_count"],
        "resolved_rva": primary["resolved_rva"],
        "delta_from_v202": primary["delta_from_v202"],
        "matches_v202_expected_rva": primary["matches_v202_expected_rva"],
        "modes": {
            "source_masked": res_source,
            "exact": res_exact,
            "reloc_masked": res_reloc,
        },
        "rip_decode": rip_result,
    }


def summarize_results(results: list[dict[str, Any]]) -> dict[str, Any]:
    def counts_for(mode_key: str) -> dict[str, int]:
        p = sum(1 for r in results if r["modes"][mode_key]["status"] == "PASS")
        m = sum(1 for r in results if r["modes"][mode_key]["status"] == "MISSING")
        a = sum(1 for r in results if r["modes"][mode_key]["status"] == "AMBIGUOUS")
        ex_rva = sum(1 for r in results if r["modes"][mode_key]["matches_v202_expected_rva"])
        return {"pass": p, "missing": m, "ambiguous": a, "matched_v202_rva": ex_rva}

    rip_entries = [r["rip_decode"] for r in results if r["rip_decode"] is not None]
    return {
        "total": len(results),
        "pass": sum(1 for r in results if r["status"] == "PASS"),
        "missing": sum(1 for r in results if r["status"] == "MISSING"),
        "ambiguous": sum(1 for r in results if r["status"] == "AMBIGUOUS"),
        "mandatory_total": sum(1 for r in results if not r["optional"]),
        "mandatory_pass": sum(1 for r in results if not r["optional"] and r["status"] == "PASS"),
        "optional_total": sum(1 for r in results if r["optional"]),
        "optional_pass": sum(1 for r in results if r["optional"] and r["status"] == "PASS"),
        "rip_decoders_total": len(rip_entries),
        "rip_decoders_ok": sum(1 for x in rip_entries if x["ok"]),
        "rip_decoders_matched_v202": sum(1 for x in rip_entries if x.get("matches_v202_expected")),
        "by_mode": {
            "source_masked": counts_for("source_masked"),
            "exact": counts_for("exact"),
            "reloc_masked": counts_for("reloc_masked"),
        },
    }


def print_table(report: dict[str, Any], show_all_entries: bool = False) -> None:
    print(f"\n=== Nioh 3 Plugin AOB Scan Report (mode={report['primary_mode']}, elapsed={report['elapsed_sec']:.2f}s) ===")
    rt = report["runtime"]
    print(
        f"Runtime dir : {rt['runtime_dir']}\n"
        f"EXE SHA-256 : {rt.get('exe_sha256') or '<none>'} | ImageSize={hex_rva(rt.get('image_size')) or '<unknown>'}"
    )
    print("\nPlugin Summary (Canonical AOB / Unique-Pin Patterns):")
    hdr = f"{'Plugin':24s} | {'Total':>5s} | {'PASS':>5s} | {'MISS':>5s} | {'AMBIG':>5s} | {'RelocPASS':>9s} | {'RIP OK':>7s}"
    print(hdr)
    print("-" * len(hdr))
    for pname, pdata in report["plugins"].items():
        s = pdata["aob_summary"]
        rm = s["by_mode"]["reloc_masked"]["pass"]
        print(
            f"{pname:24s} | {s['total']:5d} | {s['pass']:5d} | {s['missing']:5d} | "
            f"{s['ambiguous']:5d} | {rm:5d}/{s['total']:<3d} | {s['rip_decoders_ok']:2d}/{s['rip_decoders_total']:<2d}"
        )
    gt = report["totals"]["aob_patterns"]
    print("-" * len(hdr))
    print(
        f"{'TOTAL':24s} | {gt['total']:5d} | {gt['pass']:5d} | {gt['missing']:5d} | "
        f"{gt['ambiguous']:5d} | {gt['by_mode']['reloc_masked']['pass']:5d}/{gt['total']:<3d} | "
        f"{gt['rip_decoders_ok']:2d}/{gt['rip_decoders_total']:<2d}"
    )

    if report.get("include_fixed_pins"):
        print("\nExtended Scan (Fixed-RVA memcmp Pins — style99 / living99 / USS staff_ui):")
        for pname, pdata in report["plugins"].items():
            fs = pdata.get("fixed_pin_summary")
            if fs and fs["total"]:
                rm = fs["by_mode"]["reloc_masked"]["pass"]
                print(
                    f"  {pname:24s}: total={fs['total']:2d} exact_unique={fs['by_mode']['exact']['pass']:2d} "
                    f"reloc_unique={rm:2d} missing(exact)={fs['by_mode']['exact']['missing']:2d} "
                    f"ambiguous(exact)={fs['by_mode']['exact']['ambiguous']:2d}"
                )

    # Print RIP / E8 decoded targets
    print("\nDecoded RIP-Relative Globals & E8 Call Targets:")
    print(f"{'Plugin':22s} | {'Anchor':30s} | {'Target':26s} | {'v2.02 RVA':>10s} | {'Resolved':>10s} | {'Delta':>10s} | OK")
    print("-" * 124)
    for pname, pdata in report["plugins"].items():
        for r in pdata["aob_results"]:
            rd = r.get("rip_decode")
            if not rd:
                continue
            print(
                f"{pname:22s} | {r['name'][:30]:30s} | {rd['target_name'][:26]:26s} | "
                f"{rd['expected_v202_target_rva']:>10s} | {str(rd['resolved_target_rva'] or 'NONE'):>10s} | "
                f"{str(rd.get('delta_from_v202') or '-'):>10s} | {'OK' if rd['ok'] else 'FAIL'}"
            )

    # Print any non-PASS patterns (or all patterns if requested)
    for pname, pdata in report["plugins"].items():
        rows = pdata["aob_results"] if show_all_entries else [r for r in pdata["aob_results"] if r["status"] != "PASS"]
        if not rows:
            continue
        label = "All Entries" if show_all_entries else "Non-PASS Entries"
        print(f"\n[{pname}] {label} ({len(rows)}):")
        for r in rows:
            rm = r["modes"]["reloc_masked"]
            print(
                f"  {r['status']:9s} cnt={r['match_count']:2d} {r['name']:42s} "
                f"v202={r['expected_v202_rva']} resolved={r['resolved_rva'] or 'NONE':10s} "
                f"reloc=({rm['status']}:{rm['match_count']}@{rm['resolved_rva'] or 'NONE'})"
            )


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--inventory", type=Path, default=DEFAULT_INVENTORY, help="Path to plugin_inventory.json")
    ap.add_argument("--runtime-dir", type=Path, required=True, help="Directory containing text.bin (+ rdata.bin, pdata.bin, capture.json)")
    ap.add_argument("--mode", choices=["source_masked", "exact", "reloc_masked"], default="source_masked", help="Primary scan mode")
    ap.add_argument("--include-fixed-pins", action="store_true", help="Also scan fixed-RVA memcmp pins (style99, living99, USS staff_sites.inc)")
    ap.add_argument("--verify-v202", action="store_true", help="Assert 100%% unique resolution matching v2.02 expected RVAs & RIP targets (exit 1 on any failure)")
    ap.add_argument("--show-all", action="store_true", help="Print every pattern row in the console table")
    ap.add_argument("--text-rva", type=lambda s: int(s, 0), default=None, help="Override .text base RVA (default from capture.json or 0x1000)")
    ap.add_argument("--rdata-rva", type=lambda s: int(s, 0), default=None, help="Override .rdata base RVA")
    ap.add_argument("--pdata-rva", type=lambda s: int(s, 0), default=None, help="Override .pdata base RVA")
    ap.add_argument("--out", type=Path, default=None, help="Optional path to write structured JSON report")
    args = ap.parse_args()

    t0 = time.perf_counter()
    inv = json.loads(args.inventory.read_text("utf-8"))
    sections, rt_meta = load_runtime_sections(
        args.runtime_dir, args.text_rva, args.rdata_rva, args.pdata_rva
    )
    image_size = rt_meta.get("image_size")

    plugin_reports: dict[str, Any] = {}
    all_aob_results: list[dict[str, Any]] = []
    all_fixed_results: list[dict[str, Any]] = []

    for pname, pdata in inv["plugins"].items():
        aob_results = [
            scan_entry(entry, sections, args.mode, image_size) for entry in pdata["aob_patterns"]
        ]
        all_aob_results.extend(aob_results)
        preport: dict[str, Any] = {
            "dll_filename": pdata["dll_filename"],
            "aob_summary": summarize_results(aob_results),
            "aob_results": aob_results,
        }
        if args.include_fixed_pins:
            fixed_results = [
                scan_entry(entry, sections, args.mode, image_size)
                for entry in pdata.get("fixed_rva_pins", [])
            ]
            all_fixed_results.extend(fixed_results)
            preport["fixed_pin_summary"] = summarize_results(fixed_results)
            preport["fixed_pin_results"] = fixed_results
        plugin_reports[pname] = preport

    elapsed = time.perf_counter() - t0
    report: dict[str, Any] = {
        "schema_version": "1.0.0",
        "scanned_at_utc": datetime.now(timezone.utc).isoformat(),
        "inventory_path": str(args.inventory),
        "primary_mode": args.mode,
        "include_fixed_pins": args.include_fixed_pins,
        "elapsed_sec": round(elapsed, 4),
        "runtime": rt_meta,
        "totals": {
            "aob_patterns": summarize_results(all_aob_results),
            **(
                {"fixed_rva_pins": summarize_results(all_fixed_results)}
                if args.include_fixed_pins
                else {}
            ),
        },
        "plugins": plugin_reports,
    }

    verify_errors: list[str] = []
    if args.verify_v202:
        for pname, preport in plugin_reports.items():
            for r in preport["aob_results"]:
                for mkey in ("source_masked", "exact"):
                    mr = r["modes"][mkey]
                    if mr["status"] != "PASS" or not mr["matches_v202_expected_rva"]:
                        verify_errors.append(
                            f"{pname}:{r['name']} [{mkey}] status={mr['status']} cnt={mr['match_count']} "
                            f"resolved={mr['resolved_rva']} expected={r['expected_v202_rva']}"
                        )
                rd = r.get("rip_decode")
                if rd and (not rd["ok"] or not rd["matches_v202_expected"]):
                    verify_errors.append(
                        f"{pname}:{r['name']} [rip_decode:{rd['target_name']}] ok={rd['ok']} "
                        f"resolved={rd['resolved_target_rva']} expected={rd['expected_v202_target_rva']}"
                    )
        report["v202_verification"] = {
            "passed": len(verify_errors) == 0,
            "error_count": len(verify_errors),
            "errors": verify_errors,
        }

    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print_table(report, show_all_entries=args.show_all)
    if args.out is not None:
        print(f"\nJSON report written to: {args.out}")

    if args.verify_v202:
        if verify_errors:
            print(f"\n[VERIFY-V202] FAILED ({len(verify_errors)} errors):", file=sys.stderr)
            for err in verify_errors[:30]:
                print("  -", err, file=sys.stderr)
            return 1
        gt = report["totals"]["aob_patterns"]
        print(
            f"\n[VERIFY-V202] PASSED: {gt['pass']}/{gt['total']} AOB patterns uniquely resolved to exact v2.02.0 RVAs "
            f"(exact={gt['by_mode']['exact']['pass']}/{gt['total']}, "
            f"source_masked={gt['by_mode']['source_masked']['pass']}/{gt['total']}, "
            f"RIP/E8 decoders={gt['rip_decoders_matched_v202']}/{gt['rip_decoders_total']})."
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
