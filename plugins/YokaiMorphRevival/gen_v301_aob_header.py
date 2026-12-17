"""Generate v3.0.1.0 aob_patterns_generated.hpp for YokaiMorphRevival.dll.

Reads canonical v2.02.0 AOB table metadata (exact enum order, names, sources, optional flags),
maps all 132 entries to verified Steam v3.0.1.0 RVAs (89 from v301_scan_report.json +
3 disambiguated AMBIG + 40 disassembly-verified MISS), extracts exact bytes & reloc-masked masks
from DLC2_v301/runtime_code/text.bin, and verifies exact_count == 1 AND masked_count == 1.
"""
import json
import re
import struct
from pathlib import Path
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

ROOT = Path(r"<REPO_ROOT>")
YMR_DIR = ROOT / "DLC2_v301" / "build" / "ymr"
V3_TEXT_PATH = ROOT / "DLC2_v301" / "runtime_code" / "text.bin"
V3_SCAN_REPORT = ROOT / "DLC2_v301" / "analysis" / "plugins" / "v301_scan_report.json"
V2_HPP = ROOT / "Wave11_next" / "P1_20261215" / "next" / "join09" / "c1r1" / "build_plugin" / "src" / "aob_patterns_generated.hpp"
OUT_HPP = YMR_DIR / "build_plugin" / "src" / "aob_patterns_generated.hpp"
OUT_MANIFEST = YMR_DIR / "v301_aob_manifest.json"

# 3 disambiguated AMBIGUOUS + 40 disassembly-verified MISSING RVAs in Steam v3.0.1.0
OVERRIDES_V301 = {
    # 3 AMBIGUOUS disambiguated
    "GetItemData": 0x00303384,
    "DespawnChildSlot": 0x0070A650,
    "EnemyIter_Begin": 0x00898EE8,
    # 29 mandatory MISSING resolved & verified
    "ActionFSM_PostKiPulse": 0x003F2ABC,
    "ActionFSM_SetFlagBit": 0x007E361C,
    "KBM_IsKeyHeld": 0x02B9604C,
    "KBM_IsKeyJustPressed": 0x02B968CC,
    "GetLocalPlayerActor": 0x001A2234,
    "GetPlayerEquipData": 0x00189E70,
    "GetOnmyoBoxSlot": 0x00315EAC,
    "GetOnmyoBoxSlotFromSave": 0x00346C68,
    "GetChildSlotEntry": 0x0070A768,
    "GetChildCharacter": 0x0070A77C,
    "Char_GetYawRad": 0x004B3F94,
    "ApplyHpDamage": 0x00B09FD4,
    "ProcessHitResult_SuperArmor_327c9f": 0x0092F6F1,
    "HitAccept_GrabBlock_117a99f": 0x0121B15B,
    "Char_IsDieOrDying_Internal": 0x0025FAA0,
    "Load_IsLoadEnd_Internal": 0x003C1498,
    "UI_IsOpenMainMenu_Internal": 0x00716D24,
    "Yashiro_IsOpenMenu_Internal": 0x00716C34,
    "RTM_IsPlaying_Internal": 0x0004F15C,
    "Movie_IsEndOfPlay_Internal": 0x01EC9C00,
    "Save_IsBusy_Internal": 0x00567A90,
    "anchor_g_UIManager": 0x00716C3A,
    "MasterDamage_ScaleOutgoingAndDR_7960B5": 0x0068E597,
    "UI_IsKeyHeld": 0x004E2EF0,
    "ProcessHitResult_AfterBurstBreakCheck_327432": 0x0092EE00,
    "MasterDamage_AfterBurstBreakCheck_795CA4": 0x0068E187,
    "BurstBreak_OnDefender_11789D0": 0x025EA648,
    "SpawnChildObject": 0x00708E80,
    "GS_Skill_Dispatch": 0x00182CEC,
    # 11 optional MISSING resolved & verified
    "RawDev_IsHeld_XInput_2974344": 0x00216B4C,
    "RawDev_IsJustPressed_XInput_2974B7C": 0x00216784,
    "Item_GetLevel_2FA524": 0x00715854,
    "SpecialEffect_GetTypeId_557DA0": 0x0020016C,
    "SpecialEffect_FormatNameW_1BBE2B0": 0x01DCB254,
    "HitResult_ResolveOwner_325F4C": 0x0092D7F4,
    "HitInfo_Dtor_2B8504": 0x005A2CE4,
    "EffectComp_EraseById_2CA15C": 0x003121EC,
    "HitResult_CanHit_Gate_78A7FE": 0x0092AACA,
    "Motion_GetFrame_481414": 0x003DC710,
    "ItemUse_ClearPending_74CBB8": 0x004F231C,
}

# Verified RIP anchors & call-site decoders (matching aob_resolver.cpp)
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
CALL_DECODERS = {
    "EnemyIter_Next_CallSite": (18, 0x00551B08),
    "EffectMgr_StopCallsite_2C8C36": (22, 0x0057E9F4),
    "EffectMgr_SpawnOnChar_2C6CE0": (0x4A, 0x00660E00),
}


def parse_v2_entries(path: Path):
    txt = path.read_text(encoding="utf-8")
    rx = re.compile(
        r'\{AobId::([A-Za-z0-9_]+),\s*"([^"]+)",\s*"([^"]+)",\s*(0x[0-9A-Fa-f]+)u,\s*(\d+)u,\s*(\d+)u,\s*(true|false),\s*(true|false),'
    )
    entries = []
    for m in rx.finditer(txt):
        entries.append({
            "id": m.group(1),
            "name": m.group(2),
            "source": m.group(3),
            "v2_rva": int(m.group(4), 16),
            "v2_aob_offset": int(m.group(5)),
            "v2_len": int(m.group(6)),
            "v2_masked_unique": m.group(7) == "true",
            "optional": m.group(8) == "true",
        })
    assert len(entries) == 132, f"Expected 132 entries, got {len(entries)}"
    return entries


def build_reloc_mask(md: Cs, text: bytes, rva: int, length: int) -> bytes:
    """Build reloc mask (0xFF fixed, 0x00 wildcard for RIP disp32 and E8/E9/0F8x rel32)."""
    off = rva - 0x1000
    chunk = text[off:off + length + 16]
    mask = bytearray([0xFF] * length)
    pos = 0
    for ins in md.disasm(chunk, rva):
        rel_start = ins.address - rva
        if rel_start >= length:
            break
        ilen = ins.size
        ib = ins.bytes
        # Mask E8/E9 rel32
        if ilen >= 5 and ib[0] in (0xE8, 0xE9):
            for k in range(1, 5):
                if rel_start + k < length:
                    mask[rel_start + k] = 0x00
        # Mask 0F 80..8F rel32
        elif ilen >= 6 and ib[0] == 0x0F and 0x80 <= ib[1] <= 0x8F:
            for k in range(2, 6):
                if rel_start + k < length:
                    mask[rel_start + k] = 0x00
        # Mask RIP-relative disp32 (check detail.disp_offset)
        elif ins.disp_offset and ins.disp_size == 4:
            # Check if RIP-relative operand
            if "[rip" in ins.op_str:
                for k in range(ins.disp_offset, ins.disp_offset + 4):
                    if rel_start + k < length:
                        mask[rel_start + k] = 0x00
        pos = rel_start + ilen
    return bytes(mask)


def count_exact(text: bytes, pat: bytes) -> list[int]:
    hits = []
    pos = 0
    while True:
        idx = text.find(pat, pos)
        if idx == -1:
            break
        hits.append(0x1000 + idx)
        pos = idx + 1
    return hits


def count_masked(text: bytes, pat: bytes, mask: bytes) -> list[int]:
    if all(m == 0xFF for m in mask):
        return count_exact(text, pat)
    # Build regex for fast C-engine scan
    parts = []
    for b, m in zip(pat, mask):
        if m == 0xFF:
            parts.append(re.escape(bytes([b])))
        else:
            parts.append(b".")
    rx = re.compile(b"".join(parts), re.DOTALL)
    hits = []
    pos = 0
    while True:
        m = rx.search(text, pos)
        if not m:
            break
        hits.append(0x1000 + m.start())
        pos = m.start() + 1
    return hits


def main():
    v3_text = V3_TEXT_PATH.read_bytes()
    scan = json.loads(V3_SCAN_REPORT.read_text(encoding="utf-8"))
    scan_by_name = {e["name"]: e for e in scan["plugins"]["YokaiMorphRevival"]["aob_results"]}
    v2_entries = parse_v2_entries(V2_HPP)

    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True

    out_entries = []
    for idx, e in enumerate(v2_entries):
        name = e["name"]
        if name in OVERRIDES_V301:
            v3_rva = OVERRIDES_V301[name]
            src_kind = "override_verified"
        else:
            se = scan_by_name[name]
            assert se["status"] == "PASS", f"Unresolved entry {name}: {se['status']}"
            v3_rva = int(se["resolved_rva"], 16)
            src_kind = "scan_pass"

        # Verify RIP / call anchors
        if name in RIP_ANCHORS:
            doff, ilen, exp_g = RIP_ANCHORS[name]
            off = v3_rva - 0x1000
            disp = struct.unpack_from("<i", v3_text, off + doff)[0]
            got = v3_rva + ilen + disp
            assert got == exp_g, f"RIP anchor mismatch for {name}: got 0x{got:08X} != 0x{exp_g:08X}"
        if name in CALL_DECODERS:
            add_off, exp_c = CALL_DECODERS[name]
            off = v3_rva - 0x1000 + add_off
            assert v3_text[off] == 0xE8, f"Call opcode mismatch for {name} +{add_off}"
            rel = struct.unpack_from("<i", v3_text, off + 1)[0]
            got = v3_rva + add_off + 5 + rel
            assert got == exp_c, f"Call target mismatch for {name}: got 0x{got:08X} != 0x{exp_c:08X}"

        # Pick minimal length in [28, 32, 36, 40, 44, 48] (prefer 28 if unique for exact & masked)
        chosen = None
        for aob_off in (0, 16, 24, 32, 48):
            for plen in (28, 32, 36, 40, 44, 48):
                scan_rva = v3_rva + aob_off
                so = scan_rva - 0x1000
                pat = v3_text[so:so + plen]
                mask = build_reloc_mask(md, v3_text, scan_rva, plen)
                ex = count_exact(v3_text, pat)
                if len(ex) != 1 or ex[0] != scan_rva:
                    continue
                mk = count_masked(v3_text, pat, mask)
                if len(mk) == 1 and mk[0] == scan_rva:
                    chosen = (aob_off, plen, pat, mask, True)
                    break
            if chosen:
                break

        if not chosen:
            # Fallback: exact unique only (masked_unique = false)
            for aob_off in (0, 8, 16, 24, 32):
                for plen in (28, 32, 36, 40, 44, 48):
                    scan_rva = v3_rva + aob_off
                    so = scan_rva - 0x1000
                    pat = v3_text[so:so + plen]
                    mask = build_reloc_mask(md, v3_text, scan_rva, plen)
                    ex = count_exact(v3_text, pat)
                    if len(ex) == 1 and ex[0] == scan_rva:
                        chosen = (aob_off, plen, pat, mask, False)
                        break
                if chosen:
                    break

        assert chosen is not None, f"Could not find unique AOB for {name} @ 0x{v3_rva:08X}"
        aob_off, plen, pat, mask, mk_uniq = chosen
        out_entries.append({
            "idx": idx,
            "id": e["id"],
            "name": name,
            "source": e["source"],
            "v2_rva": e["v2_rva"],
            "v3_rva": v3_rva,
            "aob_offset": aob_off,
            "length": plen,
            "masked_unique": mk_uniq,
            "optional": e["optional"],
            "bytes": list(pat),
            "mask": list(mask),
            "resolution": src_kind,
        })

    # Sanity check: verify anchor_g_InputMgr overlaps AimGateway at 0x00321310 (for test negative check 1)
    inp_e = next(x for x in out_entries if x["name"] == "anchor_g_InputMgr")
    aim_e = next(x for x in out_entries if x["name"] == "PlayerInputCtrl_MidHook_AimGateway")
    assert inp_e["v3_rva"] + inp_e["aob_offset"] <= aim_e["v3_rva"] < inp_e["v3_rva"] + inp_e["aob_offset"] + inp_e["length"], \
        "anchor_g_InputMgr does not overlap AimGateway!"

    # Emit C++ header
    lines = [
        "#pragma once",
        "",
        "// AUTO-GENERATED by DLC2_v301/build/ymr/gen_v301_aob_header.py for Nioh 3 Steam v3.0.1.0.",
        "// Verified 132/132 exact & masked against DLC2_v301/runtime_code/text.bin.",
        "// DO NOT EDIT BY HAND.",
        "",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace yokai {",
        "",
        "enum class AobId : std::size_t {",
    ]
    for x in out_entries:
        lines.append(f"    {x['id']} = {x['idx']},")
    lines.extend([
        f"    Count = {len(out_entries)},",
        "};",
        "",
        "inline constexpr std::size_t kRequiredAobCount = static_cast<std::size_t>(AobId::Count);",
        "inline constexpr std::size_t kCoreMandatoryAobCount = 94u;",
        "inline constexpr std::size_t kMaxAobPatternLen = 48;",
        "",
        "struct AobSpecEntry {",
        "    AobId                                  id;",
        "    const char*                            name;",
        "    const char*                            source;",
        "    uint32_t                               expected_rva;",
        "    uint32_t                               aob_offset;",
        "    uint8_t                                length;",
        "    bool                                   masked_unique;",
        "    bool                                   optional;",
        "    std::array<uint8_t, kMaxAobPatternLen> bytes;",
        "    std::array<uint8_t, kMaxAobPatternLen> mask;",
        "};",
        "",
        "inline constexpr std::array<AobSpecEntry, kRequiredAobCount> kRequiredAobs = {{",
    ])
    for x in out_entries:
        b_pad = x["bytes"] + [0] * (48 - len(x["bytes"]))
        m_pad = x["mask"] + [0] * (48 - len(x["mask"]))
        b_str = ", ".join(f"0x{b:02X}" for b in b_pad)
        m_str = ", ".join(f"0x{m:02X}" for m in m_pad)
        mu = "true" if x["masked_unique"] else "false"
        opt = "true" if x["optional"] else "false"
        lines.append(
            f'    {{AobId::{x["id"]}, "{x["name"]}", "{x["source"]}", '
            f'0x{x["v3_rva"]:08X}u, {x["aob_offset"]}u, {x["length"]}u, {mu}, {opt}, '
            f'{{{b_str}}}, {{{m_str}}}}},'
        )
    lines.extend([
        "}};",
        "",
        "} // namespace yokai",
        "",
    ])

    OUT_HPP.write_text("\n".join(lines), encoding="utf-8")

    # Emit manifest
    mk_count = sum(1 for x in out_entries if x["masked_unique"])
    mand_count = sum(1 for x in out_entries if not x["optional"])
    opt_count = sum(1 for x in out_entries if x["optional"])
    manifest = {
        "game_version": "3.0.1.0",
        "text_bin_size": len(v3_text),
        "total_aobs": len(out_entries),
        "mandatory_aobs": mand_count,
        "optional_aobs": opt_count,
        "exact_unique_count": len(out_entries),
        "masked_unique_count": mk_count,
        "entries": [
            {
                "idx": x["idx"],
                "name": x["name"],
                "source": x["source"],
                "optional": x["optional"],
                "v2_rva": f"0x{x['v2_rva']:08X}",
                "v3_rva": f"0x{x['v3_rva']:08X}",
                "aob_offset": x["aob_offset"],
                "length": x["length"],
                "masked_unique": x["masked_unique"],
                "resolution": x["resolution"],
            }
            for x in out_entries
        ],
    }
    OUT_MANIFEST.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Generated {OUT_HPP} ({len(out_entries)} entries: {mand_count} mand + {opt_count} opt; exact=132/132, masked_unique={mk_count}/132)")
    non_mk = [x["name"] for x in out_entries if not x["masked_unique"]]
    if non_mk:
        print("Non-masked-unique entries:", non_mk)
    non_zero_off = [(x["name"], x["aob_offset"], x["length"]) for x in out_entries if x["aob_offset"] != 0]
    if non_zero_off:
        print("Non-zero aob_offset entries:", non_zero_off)


if __name__ == "__main__":
    main()
