#!/usr/bin/env python3
"""Comprehensive v3.0.1.0 -> v3.0.2.0 AOB/pin/RVA delta scanner for all 3 plugins."""
from __future__ import annotations

import json
from pathlib import Path
import re
import struct
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

ROOT = Path(__file__).resolve().parents[1]
T301 = (ROOT / "runtime_code/text.bin").read_bytes()
T302 = (ROOT / "runtime_code_v302/text.bin").read_bytes()
R301 = (ROOT / "runtime_code/rdata.bin").read_bytes()
R302 = (ROOT / "runtime_code_v302/rdata.bin").read_bytes()
MD = Cs(CS_ARCH_X86, CS_MODE_64)


def build_reloc_mask(text: bytes, rva: int, length: int) -> bytes:
    off = rva - 0x1000
    chunk = text[off : off + length + 16]
    mask = bytearray([0xFF] * length)
    for ins in MD.disasm(chunk, rva):
        rel_start = ins.address - rva
        if rel_start >= length:
            break
        raw = ins.bytes
        # Wildcard rel32 call/jmp/jcc
        if len(raw) == 5 and raw[0] in (0xE8, 0xE9):
            for k in range(1, 5):
                if rel_start + k < length:
                    mask[rel_start + k] = 0
        elif len(raw) == 6 and raw[0] == 0x0F and 0x80 <= raw[1] <= 0x8F:
            for k in range(2, 6):
                if rel_start + k < length:
                    mask[rel_start + k] = 0
        elif "[rip" in ins.op_str:
            # Wildcard RIP-relative disp32 (4 bytes before optional imm)
            # Heuristic: find disp32 via capstone or last 4 bytes if no immediate
            imm_bytes = 0
            if "," in ins.op_str:
                rhs = ins.op_str.split(",")[-1].strip()
                if rhs.startswith("0x") or rhs.isdigit() or rhs.startswith("-"):
                    # Guess imm size from opcode
                    if raw[0] in (0xC6, 0x80, 0x83, 0xF6) or (len(raw) >= 2 and raw[0] in range(0x40, 0x50) and raw[1] in (0xC6, 0x80, 0x83, 0xF6)):
                        imm_bytes = 1
                    elif raw[0] in (0xC7, 0x81, 0xF7) or (len(raw) >= 2 and raw[0] in range(0x40, 0x50) and raw[1] in (0xC7, 0x81, 0xF7)):
                        imm_bytes = 4
            disp_start = len(raw) - 4 - imm_bytes
            if disp_start >= 2:
                for k in range(disp_start, disp_start + 4):
                    if rel_start + k < length:
                        mask[rel_start + k] = 0
    return bytes(mask)


def scan_masked(haystack: bytes, base_rva: int, pat: bytes, mask: bytes) -> list[int]:
    n = len(pat)
    if n == 0:
        return []
    if all(b == 0xFF for b in mask):
        out = []
        pos = 0
        while True:
            i = haystack.find(pat, pos)
            if i < 0:
                break
            out.append(base_rva + i)
            pos = i + 1
        return out
    best_s, best_l = 0, 0
    cur_s = -1
    for i, m in enumerate(mask):
        if m == 0xFF:
            if cur_s < 0:
                cur_s = i
            if i - cur_s + 1 > best_l:
                best_s, best_l = cur_s, i - cur_s + 1
        else:
            cur_s = -1
    if best_l == 0:
        return []
    anchor = pat[best_s : best_s + best_l]
    out = []
    pos = best_s
    end = len(haystack) - n + best_s
    while pos <= end:
        i = haystack.find(anchor, pos)
        if i < 0:
            break
        start = i - best_s
        if start >= 0 and start + n <= len(haystack):
            ok = True
            for j in range(n):
                if mask[j] == 0xFF and haystack[start + j] != pat[j]:
                    ok = False
                    break
            if ok:
                out.append(base_rva + start)
        pos = i + 1
    return out


def locate_in_v302(v301_rva: int, window: int = 32, back: int = 0) -> list[int]:
    """Locate a v3.0.1.0 .text site in v3.0.2.0 using reloc-masked window."""
    start = v301_rva - back
    pat = T301[start - 0x1000 : start - 0x1000 + window]
    mask = build_reloc_mask(T301, start, window)
    hits = scan_masked(T302, 0x1000, pat, mask)
    return [h + back for h in hits]


def parse_ymr_aob_header(path: Path):
    txt = path.read_text(encoding="utf-8")
    entry_re = re.compile(
        r'\{AobId::([A-Za-z0-9_]+),\s*"([^"]+)",\s*"([^"]+)",\s*(0x[0-9A-Fa-f]+)u,\s*(\d+)u,\s*(\d+)u,\s*(true|false),\s*(true|false),\s*\{([^}]*)\},\s*\{([^}]*)\}\}',
        re.DOTALL,
    )
    entries = []
    for m in entry_re.finditer(txt):
        length = int(m.group(6))
        pbytes = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(9)))[:length]
        mbytes = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(10)))[:length]
        entries.append({
            "id": m.group(1),
            "name": m.group(2),
            "source": m.group(3),
            "v301_rva": int(m.group(4), 16),
            "aob_offset": int(m.group(5)),
            "length": length,
            "optional": m.group(8) == "true",
            "bytes": pbytes,
            "mask": mbytes,
        })
    return entries


def main() -> int:
    report = {"ymr": {}, "uss": {}, "senshin": {}}

    # =========================================================================
    # 1. YMR 132 AOBs + RIP anchors + Call decoders + extra RVAs
    # =========================================================================
    ymr_entries = parse_ymr_aob_header(ROOT / "build/ymr_v2/build_plugin/src/aob_patterns_generated.hpp")
    print(f"=== 1. YMR ({len(ymr_entries)} AOBs) ===")
    exact_ok, masked_ok, shifted = 0, 0, 0
    ymr_map = {}
    ymr_fail = []
    for e in ymr_entries:
        em = scan_masked(T302, 0x1000, e["bytes"], bytes([0xFF] * e["length"]))
        mm = scan_masked(T302, 0x1000, e["bytes"], e["mask"])
        if len(em) == 1:
            exact_ok += 1
        if len(mm) == 1:
            masked_ok += 1
            r2 = mm[0] - e["aob_offset"]
            ymr_map[e["name"]] = r2
            if r2 != e["v301_rva"]:
                shifted += 1
        else:
            # Try wider 48B reloc-masked search around v301_rva
            w_hits = locate_in_v302(e["v301_rva"] - e["aob_offset"], 48, 0)
            ymr_fail.append((e["name"], e["optional"], e["v301_rva"], len(em), len(mm), [hex(x + e["aob_offset"]) for x in w_hits[:3]]))
    print(f"  exact_unique={exact_ok}/{len(ymr_entries)}, masked_unique={masked_ok}/{len(ymr_entries)}, shifted={shifted}, failed={len(ymr_fail)}")
    for f in ymr_fail:
        print(f"  [YMR_FAIL] {f}")
    report["ymr"]["aob_map"] = {k: hex(v) for k, v in ymr_map.items()}
    report["ymr"]["failed"] = ymr_fail

    RIP_ANCHORS = {
        "anchor_g_inventoryManager": (3, 7, 0x04EB3DA0),
        "anchor_g_ResManager": (3, 7, 0x048EB620),
        "anchor_g_UIManager": (3, 7, 0x048F9F90),
        "anchor_g_InputMgr": (3, 7, 0x04EC7790),
        "anchor_g_actorRoot": (3, 7, 0x04EA7BB8),
        "anchor_g_SaveData": (3, 7, 0x04EB40D0),
        "anchor_g_StatsMgr": (3, 7, 0x04EB40E8),
        "anchor_g_MouseMgr": (3, 7, 0x04F3E398),
        "anchor_g_HitMgr": (3, 7, 0x04EA7B50),
        "anchor_g_CollisionWorld": (3, 8, 0x048F8A08),
        "anchor_g_EffectManager": (3, 7, 0x048EB628),
    }
    print("  -- YMR RIP Anchors --")
    ymr_globals = {}
    for name, (doff, ilen, old_val) in RIP_ANCHORS.items():
        if name in ymr_map:
            r2 = ymr_map[name]
            disp = struct.unpack_from("<i", T302, r2 - 0x1000 + doff)[0]
            nv = r2 + ilen + disp
            ymr_globals[name] = hex(nv)
            tag = "SAME" if nv == old_val else f"SHIFT {nv - old_val:+#x}"
            print(f"    {name:28s} 0x{old_val:08X} -> 0x{nv:08X} [{tag}]")

    CALL_DECODERS = {
        "EnemyIter_Next_CallSite": (18, 0x00551B08),
        "EffectMgr_StopCallsite_2C8C36": (22, 0x0057E9F4),
        "EffectMgr_SpawnOnChar_2C6CE0": (0x4A, 0x00660E00),
    }
    print("  -- YMR Call Decoders --")
    for name, (coff, old_val) in CALL_DECODERS.items():
        if name in ymr_map:
            r2 = ymr_map[name]
            op = T302[r2 - 0x1000 + coff]
            disp = struct.unpack_from("<i", T302, r2 - 0x1000 + coff + 1)[0]
            nv = r2 + coff + 5 + disp
            ymr_globals[name] = hex(nv)
            tag = "SAME" if nv == old_val else f"SHIFT {nv - old_val:+#x}"
            print(f"    {name:34s} op=0x{op:02X} 0x{old_val:08X} -> 0x{nv:08X} [{tag}]")
    # Also check HitAcceptRejectEpilogue (0x0121CECE)
    ep_hits = locate_in_v302(0x0121CECE, 24, 8)
    print(f"    HitAcceptRejectEpilogue            0x0121CECE -> {[hex(x) for x in ep_hits]}")
    report["ymr"]["globals"] = ymr_globals

    # =========================================================================
    # 2. SenshinGP (10 pins + manager)
    # =========================================================================
    print("\n=== 2. SenshinGP (10 pins) ===")
    pins_txt = (ROOT / "build/senshin/buildA/pins.hpp").read_text(encoding="utf-8")
    pin_re = re.compile(r"constexpr\s+Location<(\d+)>\s+(\w+)\s*\{(0x[0-9A-Fa-f]+)u,\s*\{([^}]+)\}\};")
    senshin_out = {}
    for m in pin_re.finditer(pins_txt):
        n, name, rva_s, b_s = int(m.group(1)), m.group(2), m.group(3), m.group(4)
        rva1 = int(rva_s, 16)
        pb = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", b_s))
        mask = build_reloc_mask(T301, rva1, len(pb))
        em = scan_masked(T302, 0x1000, pb, bytes([0xFF] * len(pb)))
        mm = scan_masked(T302, 0x1000, pb, mask)
        r2 = mm[0] if len(mm) == 1 else (em[0] if len(em) == 1 else None)
        senshin_out[name] = {"v301": hex(rva1), "v302": hex(r2) if r2 else None, "exact": len(em), "masked": len(mm)}
        tag = f"0x{r2:08X} ({r2-rva1:+#x})" if r2 else f"MISS(em={len(em)},mm={len(mm)})"
        print(f"  {name:14s} 0x{rva1:08X} -> {tag}  exact={len(em)} masked={len(mm)}")
    report["senshin"] = senshin_out

    # =========================================================================
    # 3. USS (aob_scanner + skill_menu + skill_scroll + staff_ui + staff_sites)
    # =========================================================================
    print("\n=== 3. USS ===")
    uss_dir = ROOT / "build/uss_v2/project/src"

    # 3a. aob_scanner.hpp RVAs
    uss_rvas = {
        "Site1": 0x005F72BA,
        "Site2": 0x003D99BD,
        "IsSkillEquipped": 0x0020F3EC,
        "CheckSec3Rule": 0x006FC67C,
        "GetParentActor": 0x004EE000,
        "GetActorSkillComp": 0x00210FF8,
        "WeaponTypeToSkillWepId": 0x0031ACF8,
        "StanceToSkillStanceIdx": 0x0031ADD4,
        "GetEquippedSkillFromBuf": 0x0031AE68,
        "GetSkillData294": 0x00319E84,
        "IsSkillLearned": 0x0031A018,
    }
    print("  -- aob_scanner.hpp .text RVAs --")
    uss_out = {}
    for name, r1 in uss_rvas.items():
        hits = locate_in_v302(r1, 32, 0)
        if len(hits) != 1:
            hits = locate_in_v302(r1, 48, 12)
        r2 = hits[0] if len(hits) == 1 else None
        uss_out[name] = {"v301": hex(r1), "v302": hex(r2) if r2 else [hex(x) for x in hits[:4]]}
        tag = f"0x{r2:08X} ({r2-r1:+#x})" if r2 else f"MULTI/MISS({[hex(x) for x in hits[:4]]})"
        print(f"    {name:26s} 0x{r1:08X} -> {tag}")

    # Check PlayerActionFsmVtable in .rdata (v301 .rdata RVA = 0x03BEF000 or 0x03BF0000; check exact!)
    m302 = json.loads((ROOT / "runtime_code_v302/capture_manifest.json").read_text(encoding="utf-8"))
    rd_rva2 = m302["sections"][".rdata"]["rva"]
    # Find v301 .rdata RVA from capture_v301 manifest or scan R301 for PlayerActionFsmVtable pointers (e.g. CheckSec3Rule/ActionFSM)
    # In v301, .text was 0x1000 + 0x3BED91B -> next page aligned = 0x03BEF000!
    rd_rva1 = 0x03BEF000
    vtab_off1 = 0x03C0ECB8 - rd_rva1
    vtab_slice = R301[vtab_off1 : vtab_off1 + 64]
    # Note: vtable entries are absolute QWORDs (base=0x140000000 in disk, or runtime base in memory dump!)
    # Check low 12 bits of first 8 QWORDs in R301 vs R302!
    q1 = struct.unpack_from("<8Q", R301, vtab_off1)
    print(f"  -- PlayerActionFsmVtable check (rd_rva1=0x{rd_rva1:X}, rd_rva2=0x{rd_rva2:X}) --")
    print("    v301 qwords low16:", [hex(x & 0xFFFF) for x in q1])
    # Search R302 for matching low-12-bit function pointer sequence (since <0x1000000 .text functions didn't shift!)
    lows = [x & 0xFFF for x in q1]
    vtab_hits = []
    for off in range(0, len(R302) - 64, 8):
        if (struct.unpack_from("<Q", R302, off)[0] & 0xFFF) == lows[0]:
            q2 = struct.unpack_from("<8Q", R302, off)
            if all((q2[k] & 0xFFF) == lows[k] for k in range(8)):
                vtab_hits.append(rd_rva2 + off)
    print(f"    v302 PlayerActionFsmVtable candidates: {[hex(x) for x in vtab_hits]}")

    # 3b. skill_menu.cpp sites
    sm_txt = (uss_dir / "skill_menu.cpp").read_text(encoding="utf-8")
    print("  -- skill_menu.cpp --")
    for m in re.finditer(r"constexpr\s+(?:Site|DirectorySite)\s+(\w+)\{(0x[0-9A-Fa-f]+)(?:,\s*(0x[0-9A-Fa-f]+))?,\s*\{([^}]+)\}\}", sm_txt, re.DOTALL):
        name, r1_s, r1b_s, b_s = m.group(1), m.group(2), m.group(3), m.group(4)
        r1 = int(r1_s, 16)
        pb = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", b_s))
        mask = build_reloc_mask(T301, r1, len(pb))
        em = scan_masked(T302, 0x1000, pb, bytes([0xFF] * len(pb)))
        mm = scan_masked(T302, 0x1000, pb, mask)
        if len(mm) != 1:
            mm = locate_in_v302(r1, 36, 8)
        r2 = mm[0] if len(mm) == 1 else None
        extra = f" next=0x{int(r1b_s,16)+(r2-r1):08X}" if (r1b_s and r2) else ""
        tag = f"0x{r2:08X} ({r2-r1:+#x}){extra}" if r2 else f"MISS/MULTI(em={len(em)},mm={[hex(x) for x in mm[:3]]})"
        print(f"    {name:24s} 0x{r1:08X} -> {tag}")
        uss_out[f"menu.{name}"] = {"v301": hex(r1), "v302": hex(r2) if r2 else None}

    # kDirectoryRender
    dr = locate_in_v302(0x02155D74, 32, 0)
    print(f"    {'kDirectoryRender':24s} 0x02155D74 -> {[hex(x) for x in dr]}")

    # 3c. skill_scroll.cpp anchors
    sc_txt = (uss_dir / "skill_scroll.cpp").read_text(encoding="utf-8")
    print("  -- skill_scroll.cpp --")
    for m in re.finditer(r"constexpr\s+Anchor\s+(\w+)\{(0x[0-9A-Fa-f]+),\s*\{([^}]+)\}\}", sc_txt, re.DOTALL):
        name, r1_s, b_s = m.group(1), m.group(2), m.group(3)
        r1 = int(r1_s, 16)
        pb = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", b_s))
        mask = build_reloc_mask(T301, r1, len(pb))
        em = scan_masked(T302, 0x1000, pb, bytes([0xFF] * len(pb)))
        mm = scan_masked(T302, 0x1000, pb, mask)
        if len(mm) != 1:
            mm = locate_in_v302(r1, 36, 8)
        r2 = mm[0] if len(mm) == 1 else None
        tag = f"0x{r2:08X} ({r2-r1:+#x})" if r2 else f"MISS/MULTI(em={len(em)},mm={[hex(x) for x in mm[:3]]})"
        print(f"    {name:24s} 0x{r1:08X} -> {tag}")
        uss_out[f"scroll.{name}"] = {"v301": hex(r1), "v302": hex(r2) if r2 else None}

    # 3d. staff_sites.inc
    ss_txt = (uss_dir / "staff_sites.inc").read_text(encoding="utf-8")
    print("  -- staff_sites.inc --")
    s_ok, s_shift, s_fail = 0, 0, []
    for idx, m in enumerate(re.finditer(r"\{(0x[0-9A-Fa-f]+),\s*([^,]+),\s*\{([^}]+)\}\}", ss_txt)):
        r1 = int(m.group(1), 16)
        fn = m.group(2).strip()
        pb = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(3)))
        # Check exact at r1 first, then wider reloc-masked search
        if T302[r1 - 0x1000 : r1 - 0x1000 + len(pb)] == pb:
            r2 = r1
            s_ok += 1
        else:
            hits = locate_in_v302(r1, 32, 8)
            if len(hits) != 1:
                hits = locate_in_v302(r1, 48, 16)
            r2 = hits[0] if len(hits) == 1 else None
            if r2:
                s_ok += 1
                s_shift += 1
            else:
                s_fail.append((idx, hex(r1), fn, [hex(x) for x in hits[:3]]))
        if r2 != r1:
            print(f"    [{idx:02d}] {fn:40s} 0x{r1:08X} -> {hex(r2) if r2 else 'FAIL'} ({(r2-r1) if r2 else 0:+#x})")
        uss_out[f"staff[{idx:02d}]:{fn}"] = {"v301": hex(r1), "v302": hex(r2) if r2 else None}
    print(f"  staff_sites summary: ok={s_ok}/{idx+1}, shifted={s_shift}, failed={len(s_fail)}")
    for f in s_fail:
        print(f"    [STAFF_FAIL] {f}")

    # Also check the 8 ret (0xC3) pins in staff_ui.hpp
    print("  -- staff_ui.hpp 8 ret pins --")
    for r1 in [0x0121A0B5, 0x0031AD0D, 0x020DB9B3, 0x020EC6F8, 0x01184810, 0x020ED5CC, 0x020E9889, 0x00683400]:
        hits = locate_in_v302(r1 - 24, 25, 0)
        hits = [h + 24 for h in hits]
        print(f"    ret 0x{r1:08X} -> {[hex(x) for x in hits]} (byte={hex(T302[hits[0]-0x1000]) if len(hits)==1 else '?'})")

    report["uss"] = uss_out
    (ROOT / "runtime_code_v302/v302_plugin_delta.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("\nSaved DLC2_v301/runtime_code_v302/v302_plugin_delta.json")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
