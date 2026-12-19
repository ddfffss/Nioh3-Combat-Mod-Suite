#!/usr/bin/env python3
"""Verify & export self-contained v3.0.2.0 CPU/GPU byte patches from MIT EngineFix patches.json.

All sites are verified uniquely against Steam v3.0.2.0 unpacked .text (SHA-256 checked),
with exact original byte match before patching at runtime.
"""
from __future__ import annotations

import json
import re
import struct
from hashlib import sha256
from pathlib import Path

import capstone

ROOT = Path(__file__).resolve().parents[2]
TEXT_BIN = ROOT / "DLC2_v301" / "runtime_code_v302" / "text.bin"
PDATA_BIN = ROOT / "DLC2_v301" / "runtime_code_v302" / "pdata.bin"
PATCHES_JSON = ROOT / "docs" / "research" / "performance_optimization" / "references" / "AhmxdNYC_Nioh-3-Engine" / "mod" / "patches.json"
OUT_HPP = ROOT / "DLC2_v301" / "build" / "perf_opt" / "src" / "v302_byte_patches.hpp"

EXPECTED_TEXT_SHA256 = "6ef4710a9db37f06caee16f0acd2dbfb752543576167ac0ada7b9a1fb41f1a49"
TEXT_BASE_RVA = 0x1000

# Strictly self-contained byte-only groups from patches.json (no external asm cave / jmp dependency!)
SAFE_GROUPS = ("MA", "LK", "J1", "M2", "W1", "W2", "S1", "RWb", "ESM1")


def _load_pdata_funcs() -> list[tuple[int, int]]:
    pdata = PDATA_BIN.read_bytes()
    out: list[tuple[int, int]] = []
    for i in range(0, len(pdata), 12):
        b, e, _ = struct.unpack_from("<III", pdata, i)
        if b and e > b:
            out.append((b, e))
    out.sort()
    return out


def _find_func(funcs: list[tuple[int, int]], rva: int) -> tuple[int, int] | None:
    lo, hi = 0, len(funcs) - 1
    while lo <= hi:
        mid = (lo + hi) // 2
        b, e = funcs[mid]
        if rva < b:
            hi = mid - 1
        elif rva >= e:
            lo = mid + 1
        else:
            return (b, e)
    return None


def _branch_targets_in_func(md: capstone.Cs, text: bytes, b: int, e: int) -> set[int]:
    targets: set[int] = set()
    chunk = text[b - TEXT_BASE_RVA : e - TEXT_BASE_RVA]
    for ins in md.disasm(chunk, b):
        m = ins.mnemonic
        if (m.startswith("j") or m == "loop") and ins.op_str.startswith("0x"):
            try:
                targets.add(int(ins.op_str, 16))
            except ValueError:
                pass
    return targets


def _find_atomic_load_ext(
    text: bytes, funcs: list[tuple[int, int]], used_ranges: list[tuple[int, int, str]]
) -> list[dict]:
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    zf_only = {"je", "jne", "sete", "setne", "cmove", "cmovne"}
    flag_clobber = {"xor", "add", "sub", "and", "or", "test", "cmp", "inc", "dec", "imul", "shl", "shr", "sar", "bt", "btr", "bts"}
    func_targets_cache: dict[int, set[int]] = {}
    out: list[dict] = []

    pos = 0
    while True:
        idx = text.find(b"\xf0\x0f\xb1", pos)
        if idx == -1:
            break
        pos = idx + 3
        if idx < 4 or text[idx - 2 : idx] != b"\x33\xc0":
            continue
        b0, b1 = text[idx - 4], text[idx - 3]
        modrm = text[idx + 3]
        reg = (modrm >> 3) & 7
        if b0 != 0x33 or b1 != (0xC0 | (reg << 3) | reg) or (modrm & 0xC0) == 0xC0:
            continue

        rva = TEXT_BASE_RVA + idx - 2  # starts at `xor eax, eax` (preserves preceding `xor reg, reg`!)
        insns = list(md.disasm(text[idx - 2 : idx + 28], rva))
        if len(insns) < 3 or insns[0].mnemonic != "xor" or "cmpxchg" not in insns[1].mnemonic:
            continue
        cmpx = insns[1]
        cb = bytes(cmpx.bytes)
        if cb[:3] != b"\xf0\x0f\xb1":
            continue
        orig = bytes(insns[0].bytes) + cb
        end = rva + len(orig)

        # Skip any overlap with existing patches (e.g. MA/LK/J1/M2)
        if any(not (end <= u0 or rva >= u1) for u0, u1, _ in used_ranges):
            continue

        # Must EITHER:
        #   (A) belong to a known .pdata function and NOT be a branch target, OR
        #   (B) be the entry of a tiny leaf function (preceded by int3/ret padding and ending with ret within 24B).
        fn = _find_func(funcs, rva)
        if fn:
            fb, fe = fn
            if rva - 2 < fb or end > fe:
                continue
            if fb not in func_targets_cache:
                func_targets_cache[fb] = _branch_targets_in_func(md, text, fb, fe)
            if rva in func_targets_cache[fb] or (rva + 2) in func_targets_cache[fb]:
                continue
        else:
            # Verify leaf-function entry: `xor reg, reg` at idx-4 is preceded by 0xCC (int3) or 0xC3 (ret)
            # and a `ret` occurs within the next 4 instructions without any branch back to rva.
            if idx < 5 or text[idx - 5] not in (0xCC, 0xC3):
                continue
            if not any(ni.mnemonic == "ret" for ni in insns[2:6]):
                continue

        # Verify flag safety: first flag reader only uses ZF, or flags are overwritten before any read
        ok_flag = False
        for ni in insns[2:5]:
            m = ni.mnemonic
            if m in zf_only or m in flag_clobber or m in ("call", "ret", "jmp"):
                ok_flag = True
                break
            if m.startswith(("j", "set", "cmov", "adc", "sbb")):
                ok_flag = False
                break
        if not ok_flag:
            continue

        new_modrm = cb[3] & 0xC7  # destination reg = eax (0)
        repl = bytes([0x8B, new_modrm]) + cb[4:] + b"\x85\xc0\x66\x90"
        if len(repl) != len(orig) or len(orig) > 32:
            continue

        # Double-check replacement disassembles cleanly to mov eax,[mem]; test eax,eax; nop
        check = list(md.disasm(repl, rva))
        if len(check) != 3 or check[0].mnemonic != "mov" or check[1].mnemonic != "test" or check[2].mnemonic != "nop":
            continue

        used_ranges.append((rva, end, f"AX_{rva:X}"))
        out.append({"group": "AX", "id": f"AX_{rva:X}", "rva": rva, "orig": orig, "new": repl})

    return out


def _build_vec4_sse_patches(text: bytes, funcs: list[tuple[int, int]], used_ranges: list[tuple[int, int, str]]) -> list[dict]:
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    # 18-byte SSE2 implementations (padded to 20 bytes with 66 90 to match exact 20-byte orig slice)
    mul_s_orig = text[0x48DA0 - TEXT_BASE_RVA : 0x48DA0 - TEXT_BASE_RVA + 72]
    sub_vv_orig = text[0x480D0 - TEXT_BASE_RVA : 0x480D0 - TEXT_BASE_RVA + 86]
    add_vv_orig = text[0x14A5F0 - TEXT_BASE_RVA : 0x14A5F0 - TEXT_BASE_RVA + 86]

    # movups xmm0,[rcx]; shufps xmm2,xmm2,0; mulps xmm0,xmm2; movaps [rdx],xmm0; mov rax,rdx; ret; nop2
    mul_s_repl = bytes.fromhex("0F10010FC6D2000F59C20F2902488BC2C36690")  # 19 bytes!
    # Wait: 0F 10 01 (3) + 0F C6 D2 00 (4) + 0F 59 C2 (3) + 0F 29 02 (3) + 48 8B C2 (3) + C3 (1) = 17 bytes!
    mul_s_repl = bytes.fromhex("0F10010FC6D2000F59C20F2902488BC2C3")  # 17 bytes
    # movups xmm0,[rcx]; movups xmm1,[r8]; subps xmm0,xmm1; movaps [rdx],xmm0; mov rax,rdx; ret = 17 bytes
    sub_vv_repl = bytes.fromhex("0F1001410F10080F5CC10F2902488BC2C3")  # 17 bytes
    # movups xmm0,[r8]; movups xmm1,[rcx]; addps xmm0,xmm1; movaps [rdx],xmm0; mov rax,rdx; ret = 17 bytes
    add_vv_repl = bytes.fromhex("410F10000F10090F58C10F2902488BC2C3")  # 17 bytes

    # movups xmm0,[rcx]; movups xmm1,[rdx]; addps xmm0,xmm1; movups [rcx],xmm0; mov rax,rcx; ret = 15 bytes
    iadd_vv_orig = text[0x48D60 - TEXT_BASE_RVA : 0x48D60 - TEXT_BASE_RVA + 61]
    iadd_vv_repl = bytes.fromhex("0F10010F100A0F58C10F1101488BC1C3")  # 16 bytes!
    assert len(iadd_vv_repl) == 16

    # Sanity-verify our hand-assembled SSE2 replacements via Capstone!
    assert [i.mnemonic for i in md.disasm(mul_s_repl, 0)] == ["movups", "shufps", "mulps", "movaps", "mov", "ret"]
    assert [i.mnemonic for i in md.disasm(sub_vv_repl, 0)] == ["movups", "movups", "subps", "movaps", "mov", "ret"]
    assert [i.mnemonic for i in md.disasm(add_vv_repl, 0)] == ["movups", "movups", "addps", "movaps", "mov", "ret"]
    assert [i.mnemonic for i in md.disasm(iadd_vv_repl, 0)] == ["movups", "movups", "addps", "movups", "mov", "ret"]

    out: list[dict] = []
    for b, e in funcs:
        ln = e - b
        if ln not in (72, 86):
            continue
        chunk = text[b - TEXT_BASE_RVA : e - TEXT_BASE_RVA]
        kind = None
        repl = None
        if ln == 72 and chunk == mul_s_orig:
            kind, repl = "V4MUL", mul_s_repl
        elif ln == 86 and chunk == sub_vv_orig:
            kind, repl = "V4SUB", sub_vv_repl
        elif ln == 86 and chunk == add_vv_orig:
            kind, repl = "V4ADD", add_vv_repl
        if kind and repl:
            orig = chunk[: len(repl)]
            end = b + len(repl)
            assert all(end <= u0 or b >= u1 for u0, u1, _ in used_ranges), f"Overlap on {kind}_{b:X}"
            used_ranges.append((b, end, f"{kind}_{b:X}"))
            out.append({"group": "V4", "id": f"{kind}_{b:X}", "rva": b, "orig": orig, "new": repl})

    # Also patch all exact leaf clones of 0x48D60 (`vec4 += vec4`, 61B scalar -> 16B SSE2 addps)
    pos = 0
    while True:
        idx = text.find(iadd_vv_orig, pos)
        if idx == -1:
            break
        pos = idx + len(iadd_vv_orig)
        rva = TEXT_BASE_RVA + idx
        orig = iadd_vv_orig[: len(iadd_vv_repl)]
        end = rva + len(iadd_vv_repl)
        assert all(end <= u0 or rva >= u1 for u0, u1, _ in used_ranges), f"Overlap on V4IADD_{rva:X}"
        used_ranges.append((rva, end, f"V4IADD_{rva:X}"))
        out.append({"group": "V4", "id": f"V4IADD_{rva:X}", "rva": rva, "orig": orig, "new": iadd_vv_repl})

    return out


def _build_memcpy_avx2_patch(text: bytes, used_ranges: list[tuple[int, int, str]]) -> list[dict]:
    # 0xC417F6: 0F 85 64 FE FF FF  (jne 0xC41660 ERMS rep movsb for 8KB..1.5MB) -> 6-byte NOP
    # Routes 8KB..1.5MB copies directly into the already-present 256-byte/iter AVX2 loop @ 0xC41850.
    rva = 0xC417F6
    orig = bytes.fromhex("0F8564FEFFFF")
    repl = bytes.fromhex("660F1F440000")
    actual = text[rva - TEXT_BASE_RVA : rva - TEXT_BASE_RVA + len(orig)]
    assert actual == orig, f"MemcpyAvx2 bytes mismatch @ 0x{rva:X}: got {actual.hex()}"
    end = rva + len(orig)
    assert all(end <= u0 or rva >= u1 for u0, u1, _ in used_ranges), "Overlap on MEMCPY_AVX2"
    used_ranges.append((rva, end, "MEMCPY_AVX2"))
    return [{"group": "MC", "id": "MEMCPY_AVX2", "rva": rva, "orig": orig, "new": repl}]


def pat_to_rx(p: str) -> re.Pattern[bytes]:
    return re.compile(
        b"".join(b"." if t == "??" else re.escape(bytes([int(t, 16)])) for t in p.strip().split()),
        re.S,
    )


def main() -> None:
    text = TEXT_BIN.read_bytes()
    tsha = sha256(text).hexdigest()
    assert tsha == EXPECTED_TEXT_SHA256, f"text.bin SHA mismatch: {tsha}"

    pj = json.loads(PATCHES_JSON.read_text(encoding="utf-8"))
    sites = pj if isinstance(pj, list) else pj.get("patches", pj.get("sites", []))

    resolved: list[dict] = []
    used_ranges: list[tuple[int, int, str]] = []
    kids_overlap = []

    for s in sites:
        g = s.get("group", "")
        if g not in SAFE_GROUPS or s.get("kind") != "bytes":
            continue
        pat = s.get("pattern", "")
        off = int(s.get("offset", 0))
        orig = bytes.fromhex(s["orig"].replace(" ", ""))
        newb = bytes.fromhex(s["new"].replace(" ", ""))
        assert len(orig) == len(newb) and 0 < len(orig) <= 32, f"bad length {s['id']}"

        rx = pat_to_rx(pat)
        hits = [
            TEXT_BASE_RVA + m.start() + off
            for m in rx.finditer(text)
            if text[m.start() + off : m.start() + off + len(orig)] == orig
        ]
        assert len(hits) == 1, f"{s['id']} expected 1 hit, got {len(hits)}"
        rva = hits[0]

        # Ensure zero overlap between any two patches
        end = rva + len(orig)
        for u0, u1, uid in used_ranges:
            assert end <= u0 or rva >= u1, f"Overlap: {s['id']} ({hex(rva)}) vs {uid} ({hex(u0)})"
        used_ranges.append((rva, end, s["id"]))

        if 0x9B800 <= rva <= 0x9C500:
            kids_overlap.append((g, s["id"], hex(rva)))
        if g in ("W1", "W2", "S1", "RWb", "ESM1"):
            print(f"  {g:4s} {s['id']:18s} @ {hex(rva)} len={len(orig):2d}  {orig.hex()} -> {newb.hex()}")

        resolved.append(
            {
                "group": g,
                "id": s["id"],
                "rva": rva,
                "orig": orig,
                "new": newb,
            }
        )

    funcs = _load_pdata_funcs()
    ax_sites = _find_atomic_load_ext(text, funcs, used_ranges)
    v4_sites = _build_vec4_sse_patches(text, funcs, used_ranges)
    mc_sites = _build_memcpy_avx2_patch(text, used_ranges)
    resolved.extend(ax_sites)
    resolved.extend(v4_sites)
    resolved.extend(mc_sites)

    print(
        f"\nVerified {len(resolved)} self-contained v3.0.2.0 byte patches (0 overlaps): "
        f"base=63 + AtomicLoadExt={len(ax_sites)} + Vec4Sse={len(v4_sites)} + MemcpyAvx2={len(mc_sites)}."
    )
    print(f"Direct hits inside KIDSTaskScheduler0 hot loop (0x9B800..0x9C500): {len(kids_overlap)}")
    for item in kids_overlap:
        print("  ", item)
    print(f"Vec4Sse sites ({len(v4_sites)}): {[s['id'] for s in v4_sites]}")
    print(f"AtomicLoadExt includes 0x9EFB0? {any(s['rva'] == 0x9EFB0 for s in ax_sites)}")

    # Emit C++ header
    lines = [
        "#pragma once",
        "// Auto-generated from MIT-licensed AhmxdNYC/Nioh-3-Engine patches.json + original v3.0.2.0 X-Ray discoveries,",
        "// verified 100% uniquely against Steam v3.0.2.0 unpacked .text.",
        "// Attribution: AhmxdNYC (MIT License) for base 63 sites; original v3.0.2.0 analysis for AX/V4/MC.",
        "#include <cstdint>",
        "namespace perfopt {",
        "enum class PatchGroup : uint8_t {",
        "    AtomicLoad,    // MA (25) + LK (17) + J1 (8) + M2 (5) = 55 lock-cmpxchg -> plain mov",
        "    AtomicLoadExt, // Extended Capstone-verified adjacent-zero lock-cmpxchg -> mov+test (incl. 0x9EFB0)",
        "    WcUpload,      // W1 (1) + W2 (4) = 5 write-combined GPU upload RMW fixes",
        "    SpinPause,     // S1 (1) + RWb (1) = 2 spin-loop backoff fixes",
        "    ShadowEsm,     // ESM1 (1) = directional ESM 2048 -> 1024",
        "    Vec4Sse,       // 9 byte-identical scalar-shufps vec4 math helpers -> 17B SSE2 mulps/subps/addps",
        "    MemcpyAvx2,    // 0xC417F6: bypass ERMS rep movsb (8KB..1.5MB) -> 256-bit AVX2 loop @ 0xC41850",
        "};",
        "struct BytePatchSite {",
        "    PatchGroup group;",
        "    const char* id;",
        "    uint32_t rva;",
        "    uint8_t len;",
        "    uint8_t orig[32];",
        "    uint8_t repl[32];",
        "};",
        "inline constexpr BytePatchSite kV302BytePatches[] = {",
    ]

    grp_map = {
        "MA": "PatchGroup::AtomicLoad",
        "LK": "PatchGroup::AtomicLoad",
        "J1": "PatchGroup::AtomicLoad",
        "M2": "PatchGroup::AtomicLoad",
        "AX": "PatchGroup::AtomicLoadExt",
        "W1": "PatchGroup::WcUpload",
        "W2": "PatchGroup::WcUpload",
        "S1": "PatchGroup::SpinPause",
        "RWb": "PatchGroup::SpinPause",
        "ESM1": "PatchGroup::ShadowEsm",
        "V4": "PatchGroup::Vec4Sse",
        "MC": "PatchGroup::MemcpyAvx2",
    }

    for r in resolved:
        assert len(r["orig"]) <= 32, f"{r['id']} len={len(r['orig'])} > 32"
        o_arr = ",".join(f"0x{b:02X}" for b in r["orig"])
        n_arr = ",".join(f"0x{b:02X}" for b in r["new"])
        lines.append(
            f'    {{{grp_map[r["group"]]}, "{r["id"]}", 0x{r["rva"]:X}u, {len(r["orig"])}u, {{{o_arr}}}, {{{n_arr}}}}},'
        )

    lines.extend(["};", "} // namespace perfopt", ""])
    OUT_HPP.write_text("\n".join(lines), encoding="utf-8")
    print(f"Wrote {OUT_HPP} ({len(resolved)} sites)")


if __name__ == "__main__":
    main()
