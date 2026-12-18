#!/usr/bin/env python3
"""Update DLC2_v301/build/ymr_v2/ from Steam v3.0.1.0 to Steam v3.0.2.0 with full verification."""
from __future__ import annotations

import json
from pathlib import Path
import re
import struct
from capstone import Cs, CS_ARCH_X86, CS_MODE_64

ROOT = Path(__file__).resolve().parents[1]
YMR = ROOT / "build/ymr_v2"
SRC = YMR / "build_plugin/src"
T301 = (ROOT / "runtime_code/text.bin").read_bytes()
T302 = (ROOT / "runtime_code_v302/text.bin").read_bytes()
DELTA = json.loads((ROOT / "runtime_code_v302/v302_plugin_delta.json").read_text(encoding="utf-8"))

MD = Cs(CS_ARCH_X86, CS_MODE_64)
MD.detail = True


def build_reloc_mask(text: bytes, rva: int, length: int) -> bytes:
    off = rva - 0x1000
    chunk = text[off : off + length + 16]
    mask = bytearray([0xFF] * length)
    for ins in MD.disasm(chunk, rva):
        rel_start = ins.address - rva
        if rel_start >= length:
            break
        ilen = ins.size
        ib = ins.bytes
        if ilen >= 5 and ib[0] in (0xE8, 0xE9):
            for k in range(1, 5):
                if rel_start + k < length:
                    mask[rel_start + k] = 0x00
        elif ilen >= 6 and ib[0] == 0x0F and 0x80 <= ib[1] <= 0x8F:
            for k in range(2, 6):
                if rel_start + k < length:
                    mask[rel_start + k] = 0x00
        elif ins.disp_offset and ins.disp_size == 4 and "[rip" in ins.op_str:
            for k in range(ins.disp_offset, ins.disp_offset + 4):
                if rel_start + k < length:
                    mask[rel_start + k] = 0x00
    return bytes(mask)


def count_exact(text: bytes, pat: bytes) -> list[int]:
    hits = []
    pos = 0
    while True:
        idx = text.find(pat, pos)
        if idx < 0:
            break
        hits.append(0x1000 + idx)
        pos = idx + 1
    return hits


def count_masked(text: bytes, pat: bytes, mask: bytes) -> list[int]:
    if all(m == 0xFF for m in mask):
        return count_exact(text, pat)
    parts = [re.escape(bytes([b])) if m == 0xFF else b"." for b, m in zip(pat, mask)]
    rx = re.compile(b"".join(parts), re.DOTALL)
    return [0x1000 + m.start() for m in rx.finditer(text)]


def parse_existing_aobs(path: Path):
    txt = path.read_text(encoding="utf-8")
    rx = re.compile(
        r'\{AobId::([A-Za-z0-9_]+),\s*"([^"]+)",\s*"([^"]+)",\s*(0x[0-9A-Fa-f]+)u,\s*(\d+)u,\s*(\d+)u,\s*(true|false),\s*(true|false),'
    )
    out = []
    for m in rx.finditer(txt):
        out.append({
            "id": m.group(1),
            "name": m.group(2),
            "source": m.group(3),
            "v301_rva": int(m.group(4), 16),
            "optional": m.group(8) == "true",
        })
    assert len(out) == 132, f"Expected 132 AOB entries, got {len(out)}"
    return out


def c_hex_escape(b: bytes) -> str:
    return "".join(f"\\x{x:02x}" for x in b)


def main() -> int:
    # 1. Verify liv_262b109 (0x0262C6A1) and all 7 fee_layout call/jmp sites first!
    assert T302[0x0262C6A1 - 0x1000 : 0x0262C6A1 - 0x1000 + 10] == T301[0x0262B109 - 0x1000 : 0x0262B109 - 0x1000 + 10]
    assert T302[0x0262C6A1 - 0x1000 - 12 : 0x0262C6A1 - 0x1000] == T301[0x0262B109 - 0x1000 - 12 : 0x0262B109 - 0x1000], "liv_262b109 context mismatch!"
    print("Verified liv_262b109 -> 0x0262C6A1 (+0x1598) with 22B exact context!")

    # Verify the 7 fee_layout call/jmp sites
    fee_checks = [
        (0x1CBA03C, 0x1CBA03C + 0x1280, 0xE8),
        (0x1CBA0FC, 0x1CBA0FC + 0x1280, 0xE8),
        (0x1CBA0D4, 0x1CBA0D4 + 0x1280, 0xE9),
        (0x0B0A216, 0x0B0A216, 0xE8),
        (0x0931397, 0x0931397, 0xE8),
        (0x09313C9, 0x09313C9, 0xE8),
        (0x0B0A20C, 0x0B0A20C, 0xE8),
    ]
    fee_new_bytes = {}
    for r1, r2, op in fee_checks:
        b1 = T301[r1 - 0x1000 : r1 - 0x1000 + 5]
        b2 = T302[r2 - 0x1000 : r2 - 0x1000 + 5]
        assert b1[0] == op and b2[0] == op, f"Opcode mismatch at {hex(r1)}->{hex(r2)}: {b1.hex()} vs {b2.hex()}"
        t1 = r1 + 5 + struct.unpack_from("<i", b1, 1)[0]
        t2 = r2 + 5 + struct.unpack_from("<i", b2, 1)[0]
        # Verify surrounding bytes before the call match identically!
        assert T301[r1 - 0x1000 - 4 : r1 - 0x1000] == T302[r2 - 0x1000 - 4 : r2 - 0x1000], f"Pre-context mismatch at {hex(r1)}->{hex(r2)}"
        # Verify call target either stayed identical (if <0xA50000) or shifted +0x1280 (if >0x1000000)
        assert t2 == t1 or t2 == t1 + 0x1280, f"Unexpected target shift at {hex(r1)}: {hex(t1)}->{hex(t2)}"
        fee_new_bytes[r1] = (r2, b1, b2)
        print(f"Verified fee site 0x{r1:08X}->0x{r2:08X} target 0x{t1:08X}->0x{t2:08X} bytes {b1.hex()}->{b2.hex()}")

    # 2. Regenerate aob_patterns_generated.hpp for v3.0.2.0 (132/132)
    aob_hdr_path = SRC / "aob_patterns_generated.hpp"
    existing = parse_existing_aobs(aob_hdr_path)
    aob_map = {k: int(v, 16) for k, v in DELTA["ymr"]["aob_map"].items()}
    aob_map["SoulCore_CalcAttack"] = 0x00A55E78
    aob_map["SoulCore_CalcDefense"] = 0x00A55D94

    RIP_ANCHORS_V302 = {
        "anchor_g_inventoryManager": (3, 7, 0x04EB4DA0),
        "anchor_g_ResManager": (3, 7, 0x048EC640),
        "anchor_g_UIManager": (3, 7, 0x048FAFA0),
        "anchor_g_InputMgr": (3, 7, 0x04EC8790),
        "anchor_g_actorRoot": (3, 7, 0x04EA8BB8),
        "anchor_g_SaveData": (3, 7, 0x04EB50D0),
        "anchor_g_StatsMgr": (3, 7, 0x04EB50E8),
        "anchor_g_MouseMgr": (3, 7, 0x04F3F398),
        "anchor_g_HitMgr": (3, 7, 0x04EA8B50),
        "anchor_g_CollisionWorld": (3, 8, 0x048F9A18),
        "anchor_g_EffectManager": (3, 7, 0x048EC648),
    }
    CALL_DECODERS_V302 = {
        "EnemyIter_Next_CallSite": (18, 0x00551B08),
        "EffectMgr_StopCallsite_2C8C36": (22, 0x0057E9F4),
        "EffectMgr_SpawnOnChar_2C6CE0": (0x4A, 0x00660E00),
    }

    out_entries = []
    for idx, e in enumerate(existing):
        name = e["name"]
        rva = aob_map[name]
        if name in RIP_ANCHORS_V302:
            doff, ilen, exp_g = RIP_ANCHORS_V302[name]
            disp = struct.unpack_from("<i", T302, rva - 0x1000 + doff)[0]
            got = rva + ilen + disp
            assert got == exp_g, f"RIP anchor {name}: 0x{got:08X} != 0x{exp_g:08X}"
        if name in CALL_DECODERS_V302:
            coff, exp_c = CALL_DECODERS_V302[name]
            assert T302[rva - 0x1000 + coff] == 0xE8
            rel = struct.unpack_from("<i", T302, rva - 0x1000 + coff + 1)[0]
            got = rva + coff + 5 + rel
            assert got == exp_c, f"Call decoder {name}: 0x{got:08X} != 0x{exp_c:08X}"

        chosen = None
        for aob_off in (0, 16, 24, 32, 48):
            for plen in (28, 32, 36, 40, 44, 48):
                sr = rva + aob_off
                pat = T302[sr - 0x1000 : sr - 0x1000 + plen]
                mask = build_reloc_mask(T302, sr, plen)
                ex = count_exact(T302, pat)
                if len(ex) != 1 or ex[0] != sr:
                    continue
                mk = count_masked(T302, pat, mask)
                if len(mk) == 1 and mk[0] == sr:
                    chosen = (aob_off, plen, pat, mask, True)
                    break
            if chosen:
                break
        assert chosen is not None, f"Failed to find unique masked AOB for {name} @ 0x{rva:08X}"
        aob_off, plen, pat, mask, mk_uniq = chosen
        out_entries.append({
            "idx": idx,
            "id": e["id"],
            "name": name,
            "source": e["source"],
            "v301_rva": e["v301_rva"],
            "v302_rva": rva,
            "aob_offset": aob_off,
            "length": plen,
            "masked_unique": mk_uniq,
            "optional": e["optional"],
            "bytes": pat,
            "mask": mask,
        })

    # Write aob_patterns_generated.hpp preserving exact structure
    lines = [
        "#pragma once",
        "",
        "// AUTO-GENERATED by DLC2_v301/tools/update_ymr_to_v302.py for Nioh 3 Steam v3.0.2.0.",
        "// Verified 132/132 exact & masked against DLC2_v301/runtime_code_v302/text.bin.",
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
    for e in out_entries:
        lines.append(f"    {e['id']} = {e['idx']},")
    lines.extend([
        "    Count = 132,",
        "};",
        "",
        "inline constexpr std::size_t kRequiredAobCount = static_cast<std::size_t>(AobId::Count);",
        "inline constexpr std::size_t kCoreMandatoryAobCount = 94u;",
        "inline constexpr std::size_t kMaxAobPatternLen = 48u;",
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
    for e in out_entries:
        pb = list(e["bytes"]) + [0] * (48 - e["length"])
        mb = list(e["mask"]) + [0] * (48 - e["length"])
        pb_s = ", ".join(f"0x{x:02X}" for x in pb)
        mb_s = ", ".join(f"0x{x:02X}" for x in mb)
        mu = "true" if e["masked_unique"] else "false"
        op = "true" if e["optional"] else "false"
        lines.append(
            f'    {{AobId::{e["id"]}, "{e["name"]}", "{e["source"]}", 0x{e["v302_rva"]:08X}u, {e["aob_offset"]}u, {e["length"]}u, {mu}, {op}, {{{pb_s}}}, {{{mb_s}}}}},'
        )
    lines.extend(["}};", "", "} // namespace yokai", ""])
    aob_hdr_path.write_text("\n".join(lines), encoding="utf-8")
    print("Regenerated aob_patterns_generated.hpp (132/132 exact & masked unique on v3.0.2.0!)")

    # Write v302_aob_manifest.json
    manifest = {
        "game_version": "3.0.2.0",
        "text_bin_size": len(T302),
        "total_aobs": 132,
        "mandatory_aobs": sum(1 for e in out_entries if not e["optional"]),
        "optional_aobs": sum(1 for e in out_entries if e["optional"]),
        "exact_unique_count": 132,
        "masked_unique_count": 132,
        "entries": [
            {
                "idx": e["idx"],
                "name": e["name"],
                "source": e["source"],
                "optional": e["optional"],
                "v301_rva": f"0x{e['v301_rva']:08X}",
                "v302_rva": f"0x{e['v302_rva']:08X}",
                "aob_offset": e["aob_offset"],
                "length": e["length"],
                "masked_unique": e["masked_unique"],
            }
            for e in out_entries
        ],
    }
    (YMR / "v302_aob_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    # 3. Update aob_resolver.hpp
    p = SRC / "aob_resolver.hpp"
    s = p.read_text(encoding="utf-8")
    for old, new in [
        ("v3.0.1.0", "v3.0.2.0"),
        ("inline constexpr uint16_t kExpectedGamePatch = 1;", "inline constexpr uint16_t kExpectedGamePatch = 2;"),
        ("0x04EC7790u", "0x04EC8790u"),
        ("0x04F3E398u", "0x04F3F398u"),
        ("0x048EB620u", "0x048EC640u"),
        ("0x048EB628u", "0x048EC648u"),
        ("0x048EB640u", "0x048EC660u"),
        ("0x048EB648u", "0x048EC668u"),
        ("0x048F8A08u", "0x048F9A18u"),
        ("0x048F9F40u", "0x048FAF50u"),
        ("0x048F9F90u", "0x048FAFA0u"),
        ("0x04EA7B50u", "0x04EA8B50u"),
        ("0x04EA7BB8u", "0x04EA8BB8u"),
        ("0x04EB3DA0u", "0x04EB4DA0u"),
        ("0x04EB40D0u", "0x04EB50D0u"),
        ("0x04EB40E8u", "0x04EB50E8u"),
        ("0x0121CECEu", "0x0121E14Eu"),
    ]:
        assert old in s, f"Missing {old} in aob_resolver.hpp"
        s = s.replace(old, new)
    p.write_text(s, encoding="utf-8")
    print("Updated aob_resolver.hpp")

    # 4. Update plugin_main.cpp (session slot 0x4A3BB80 -> 0x4A3CB80)
    p = SRC / "plugin_main.cpp"
    s = p.read_text(encoding="utf-8")
    assert s.count("0x4A3BB80") == 3
    s = s.replace("0x4A3BB80", "0x4A3CB80")
    p.write_text(s, encoding="utf-8")
    print("Updated plugin_main.cpp")

    # 5. Update style99/c1_observer.hpp
    p = SRC / "style99/c1_observer.hpp"
    s = p.read_text(encoding="utf-8")
    for old, new in [
        ("v3.0.1.0", "v3.0.2.0"),
        ("0x48,0x83,0xec,0x28,0x48,0x8b,0x05,0xf5,0x96,0x71,0x04", "0x48,0x83,0xec,0x28,0x48,0x8b,0x05,0xf5,0xa6,0x71,0x04"),
        ("0x48,0x8b,0x05,0x29,0xfd,0x70,0x04", "0x48,0x8b,0x05,0x29,0x0d,0x71,0x04"),
        ("0x4A3BB80", "0x4A3CB80"),
    ]:
        assert old in s, f"Missing {old} in c1_observer.hpp"
        s = s.replace(old, new)
    p.write_text(s, encoding="utf-8")
    print("Updated style99/c1_observer.hpp")

    # 6. Update living99/probe.hpp
    p = SRC / "living99/probe.hpp"
    s = p.read_text(encoding="utf-8")
    for old, new in [
        ("0x567a000u", "0x567b000u"),
        ("base+0x262b109", "base+0x262c6a1"),
        (r'"\x48\x8b\x05\xf5\x96\x71\x04"', r'"\x48\x8b\x05\xf5\xa6\x71\x04"'),
        (r'"\x48\x8b\x05\x29\xfd\x70\x04"', r'"\x48\x8b\x05\x29\x0d\x71\x04"'),
    ]:
        assert old in s, f"Missing {old} in living99/probe.hpp"
        s = s.replace(old, new)
    p.write_text(s, encoding="utf-8")
    print("Updated living99/probe.hpp")

    # 7. Update living99/fee_layout.hpp
    p = SRC / "living99/fee_layout.hpp"
    s = p.read_text(encoding="utf-8")
    for r1, (r2, b1, b2) in fee_new_bytes.items():
        old_line = f'base+0x{r1:X}),"{c_hex_escape(b1)}"'
        new_line = f'base+0x{r2:X}),"{c_hex_escape(b2)}"'
        assert old_line in s, f"Missing {old_line} in fee_layout.hpp"
        s = s.replace(old_line, new_line)
    p.write_text(s, encoding="utf-8")
    print("Updated living99/fee_layout.hpp")

    # 8. Update living99/balance.hpp
    p = SRC / "living99/balance.hpp"
    s = p.read_text(encoding="utf-8")
    for old, new in [
        ("0x1cba041", "0x1cbb2c1"),
        ("0x1cba101", "0x1cbb381"),
    ]:
        assert old in s, f"Missing {old} in living99/balance.hpp"
        s = s.replace(old, new)
    p.write_text(s, encoding="utf-8")
    print("Updated living99/balance.hpp")

    # 9. Update test_joint.cpp, test_yokai_morph.cpp, build_ymr_v2.py
    p = YMR / "test_joint.cpp"
    s = p.read_text(encoding="utf-8")
    for old, new in [
        ("0x4A3BB80", "0x4A3CB80"),
        ("0x4A3BB88u", "0x4A3CB88u"),
        ("0x4A3BB87u", "0x4A3CB87u"),
        ("0x567a000u", "0x567b000u"),
        (r'DLC2_v301\runtime_code\text.bin', r'DLC2_v301\runtime_code_v302\text.bin'),
        ("0x262b109u", "0x262c6a1u"),
        ("0x1cba03cu", "0x1cbb2bcu"),
        ("0x1cba0fcu", "0x1cbb37cu"),
        ("0x1cba0d4u", "0x1cbb354u"),
        ("0x1cba041", "0x1cbb2c1"),
        ("0x1cba101", "0x1cbb381"),
        ("v3.0.1.0", "v3.0.2.0"),
    ]:
        if old in s:
            s = s.replace(old, new)
    p.write_text(s, encoding="utf-8")
    print("Updated test_joint.cpp")

    p = YMR / "build_plugin/tests/test_yokai_morph.cpp"
    s = p.read_text(encoding="utf-8")
    for old, new in [
        (r'DLC2_v301\runtime_code\text.bin', r'DLC2_v301\runtime_code_v302\text.bin'),
        ("0x0567A000u", "0x0567B000u"),
        ('Nioh3PluginInitializeParam bad_api{99u, 3, 0, 1, 0, "3.0.1.0", "", ""};', 'Nioh3PluginInitializeParam bad_api{99u, 3, 0, 2, 0, "3.0.2.0", "", ""};'),
        ('Nioh3PluginInitializeParam good{NIOH3_PLUGIN_API_VERSION, 3, 0, 1, 0, "3.0.1.0", "", ""};', 'Nioh3PluginInitializeParam good{NIOH3_PLUGIN_API_VERSION, 3, 0, 2, 0, "3.0.2.0", "", ""};'),
        ("v3.0.1.0", "v3.0.2.0"),
        ("3.0.1.0", "3.0.2.0"),
    ]:
        if old in s:
            s = s.replace(old, new)
    p.write_text(s, encoding="utf-8")
    print("Updated test_yokai_morph.cpp")

    p = YMR / "build_ymr_v2.py"
    s = p.read_text(encoding="utf-8")
    s = s.replace("3.0.1.0", "3.0.2.0").replace("0x0567A000", "0x0567B000")
    p.write_text(s, encoding="utf-8")
    print("Updated build_ymr_v2.py")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
