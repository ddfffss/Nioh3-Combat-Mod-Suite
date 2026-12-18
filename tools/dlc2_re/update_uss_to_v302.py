#!/usr/bin/env python3
"""Update DLC2_v301/build/uss_v2/ from Steam v3.0.1.0 to Steam v3.0.2.0 with byte-level verification."""
from __future__ import annotations

from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
USS = ROOT / "build/uss_v2"
SRC = USS / "project/src"
TESTS = USS / "project/tests"
T301 = (ROOT / "runtime_code/text.bin").read_bytes()
T302 = (ROOT / "runtime_code_v302/text.bin").read_bytes()


def shift_for(rva: int) -> int:
    """Verified piecewise v3.0.1.0 -> v3.0.2.0 .text shift table."""
    if rva < 0x00A50000:
        return 0
    if rva < 0x01190000:
        return 0x6E0
    if rva < 0x02000000:
        return 0x1280
    if rva < 0x020F5000:
        return 0x150C
    return 0x152C


def fmt_bytes(b: bytes, per_line: int | None = None, indent: str = "    ") -> str:
    toks = [f"0x{x:02X}" for x in b]
    if per_line is None:
        return ",".join(toks)
    lines = []
    for i in range(0, len(toks), per_line):
        lines.append(indent + ", ".join(toks[i : i + per_line]))
    return ",\n".join(lines)


def main() -> int:
    # 1. aob_scanner.hpp
    p = SRC / "aob_scanner.hpp"
    txt = p.read_text(encoding="utf-8")
    txt = txt.replace("inline constexpr uint16_t kExpectedGamePatch = 1;", "inline constexpr uint16_t kExpectedGamePatch = 2;")
    txt = txt.replace("0x03C0ECB8u", "0x03C0FCB8u")
    txt = txt.replace("0x04EB40D0u", "0x04EB50D0u")
    txt = txt.replace("0x048EB620u", "0x048EC640u")
    txt = txt.replace("v3.0.1.0", "v3.0.2.0")
    p.write_text(txt, encoding="utf-8")
    print("Updated aob_scanner.hpp")

    # 2. skill_menu.cpp (all sites shift +0x152C; re-extract exact 16B bytes from T302 and assert opcode prefix matches)
    p = SRC / "skill_menu.cpp"
    txt = p.read_text(encoding="utf-8")
    txt = txt.replace("Steam v3.0.1.0", "Steam v3.0.2.0")
    txt = txt.replace("constexpr uintptr_t kDirectoryRender = 0x02155D74;", f"constexpr uintptr_t kDirectoryRender = 0x{0x02155D74 + 0x152C:08X};")

    def repl_site(m):
        kind, name, r1_s, r1b_s, b_s = m.group(1), m.group(2), m.group(3), m.group(4), m.group(5)
        r1 = int(r1_s, 16)
        d = shift_for(r1)
        assert d == 0x152C, f"Unexpected shift for {name}: {hex(d)}"
        r2 = r1 + d
        old_b = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", b_s))
        new_b = T302[r2 - 0x1000 : r2 - 0x1000 + len(old_b)]
        assert new_b[:6] == old_b[:6], f"{name} prefix mismatch at {hex(r2)}: {old_b.hex()} vs {new_b.hex()}"
        b_fmt = ", ".join(f"0x{x:02X}" for x in new_b)
        if r1b_s:
            r2b = int(r1b_s, 16) + d
            return f"constexpr {kind} {name}{{0x{r2:08X}, 0x{r2b:08X}, {{\n    {b_fmt}}}}}"
        return f"constexpr {kind} {name}{{0x{r2:08X}, {{\n    {b_fmt}}}}}"

    txt, cnt = re.subn(
        r"constexpr\s+(Site|DirectorySite)\s+(\w+)\{(0x[0-9A-Fa-f]+)(?:,\s*(0x[0-9A-Fa-f]+))?,\s*\{([^}]+)\}\}",
        repl_site,
        txt,
        flags=re.DOTALL,
    )
    assert cnt == 9, f"Expected 9 sites in skill_menu.cpp, got {cnt}"
    p.write_text(txt, encoding="utf-8")
    print(f"Updated skill_menu.cpp ({cnt} sites)")

    # 3. skill_scroll.cpp (all 7 anchors shift +0x152C; re-extract exact 24B bytes from T302)
    p = SRC / "skill_scroll.cpp"
    txt = p.read_text(encoding="utf-8")
    txt = txt.replace("Steam v3.0.1.0", "Steam v3.0.2.0")

    def repl_anchor(m):
        name, r1_s, b_s = m.group(1), m.group(2), m.group(3)
        r1 = int(r1_s, 16)
        d = shift_for(r1)
        assert d == 0x152C
        r2 = r1 + d
        old_b = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", b_s))
        new_b = T302[r2 - 0x1000 : r2 - 0x1000 + len(old_b)]
        assert new_b[:8] == old_b[:8], f"{name} prefix mismatch at {hex(r2)}"
        return f"constexpr Anchor {name}{{0x{r2:08X}, {{\n{fmt_bytes(new_b, 12)}}}}}"

    txt, cnt = re.subn(
        r"constexpr\s+Anchor\s+(\w+)\{(0x[0-9A-Fa-f]+),\s*\{([^}]+)\}\}",
        repl_anchor,
        txt,
        flags=re.DOTALL,
    )
    assert cnt == 7, f"Expected 7 anchors in skill_scroll.cpp, got {cnt}"
    p.write_text(txt, encoding="utf-8")
    print(f"Updated skill_scroll.cpp ({cnt} anchors)")

    # 4. staff_sites.inc (all 53 sites + template args)
    p = SRC / "staff_sites.inc"
    txt = p.read_text(encoding="utf-8")

    def repl_staff_site(m):
        r1 = int(m.group(1), 16)
        fn = m.group(2).strip()
        old_b = bytes(int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(3)))
        d = shift_for(r1)
        r2 = r1 + d
        new_b = T302[r2 - 0x1000 : r2 - 0x1000 + len(old_b)]
        # Verify at least first 3 opcode bytes match (handles RIP/rel32 disp changes!)
        assert new_b[:3] == old_b[:3], f"staff site {fn} @ {hex(r1)}->{hex(r2)} mismatch: {old_b.hex()} vs {new_b.hex()}"
        # Also shift any template RVA argument inside fn like ReadGroupRdi<0x02122009>
        fn2 = re.sub(r"<(0x[0-9A-Fa-f]+)>", lambda tm: f"<0x{int(tm.group(1), 16) + shift_for(int(tm.group(1), 16)):08X}>", fn)
        return f"{{0x{r2:08X},{fn2},{{{fmt_bytes(new_b)}}}}}"

    txt, cnt = re.subn(
        r"\{(0x[0-9A-Fa-f]+),\s*([^,]+),\s*\{([^}]+)\}\}",
        repl_staff_site,
        txt,
    )
    assert cnt == 53, f"Expected 53 staff sites, got {cnt}"
    p.write_text(txt, encoding="utf-8")
    print(f"Updated staff_sites.inc ({cnt} sites)")

    # 5. staff_ui.hpp (all jump targets, 8 ret pins, service pointer, end pointer, image_size)
    p = SRC / "staff_ui.hpp"
    txt = p.read_text(encoding="utf-8")
    txt = txt.replace("Nioh 3 v3.0.1.0", "Nioh 3 v3.0.2.0")
    txt = txt.replace("mod.image_size!=0x567A000", "mod.image_size!=0x567B000")
    txt = txt.replace("base+0x04E36620", "base+0x04E37620")
    txt = txt.replace("base + 0x03C93428", "base + 0x03C94428")

    # Map all code RVAs inside staff_ui.hpp (base+0x..., next==0x..., and the 8 ret list)
    code_rvas = [
        0x02123AA9, 0x020D79DE, 0x021C0DB4, 0x02121EFB, 0x020D153C,
        0x0121A0B5, 0x0031AD0D, 0x020DB9B3, 0x020EC6F8, 0x01184810,
        0x020ED5CC, 0x020E9889, 0x00683400, 0x0104CEEF,
        0x021240E3, 0x021240FB, 0x02181FB1, 0x0218203C, 0x0211530F,
        0x020E860B, 0x021A652C,
    ]
    for r1 in code_rvas:
        old_s = f"0x{r1:08X}"
        r2 = r1 + shift_for(r1)
        new_s = f"0x{r2:08X}"
        assert old_s in txt, f"Expected {old_s} in staff_ui.hpp"
        # Verify ret pins really point to 0xC3 in T302!
        if r1 in (0x0121A0B5, 0x0031AD0D, 0x020DB9B3, 0x020EC6F8, 0x01184810, 0x020ED5CC, 0x020E9889, 0x00683400):
            assert T302[r2 - 0x1000] == 0xC3, f"ret pin {hex(r2)} is {hex(T302[r2-0x1000])}, not 0xC3!"
        txt = txt.replace(old_s, new_s)
    p.write_text(txt, encoding="utf-8")
    print(f"Updated staff_ui.hpp ({len(code_rvas)} code RVAs + 2 data/rdata RVAs + image_size)")

    # 6. Tests & build_uss_v2.py
    for rel, pairs in [
        ("build_uss_v2.py", [
            (r'DLC2_v301\runtime_code\text.bin', r'DLC2_v301\runtime_code_v302\text.bin'),
            (r'DLC2_v301\runtime_code\rdata.bin', r'DLC2_v301\runtime_code_v302\rdata.bin'),
            ('"game_version": "3.0.1.0"', '"game_version": "3.0.2.0"'),
            ('"image_size": "0x567A000"', '"image_size": "0x567B000"'),
        ]),
        ("project/tests/check_layout.cpp", [
            ("0x567A000", "0x567B000"),
        ]),
        ("project/tests/test_staff_ui.cpp", [
            ("0x567A000", "0x567B000"),
        ]),
        ("project/tests/test_skill_scroll.cpp", [
            ("0x021D1793", f"0x{0x021D1793 + 0x152C:08X}"),
            ("v3.0.1.0", "v3.0.2.0"),
        ]),
        ("project/tests/test_slot_filter.cpp", [
            ("0x14567A000ULL", "0x14567B000ULL"),
            (r'DLC2_v301\\runtime_code\\text.bin', r'DLC2_v301\\runtime_code_v302\\text.bin'),
            (r'DLC2_v301\\runtime_code\\rdata.bin', r'DLC2_v301\\runtime_code_v302\\rdata.bin'),
            ("62839067u", "62844595u"),
            ("62,839,067 B", "62,844,595 B"),
            ("0x03BEF000u", "0x03BF0000u"),
            ("0x7FF60B2F0000ULL", "0x7FF794CD0000ULL"),
            ("0x03C0EEC8u", "0x03C0FEC8u"),
            ("bad_ver.game_version_patch = 2;", "bad_ver.game_version_patch = 1;"),
            ('bad_ver.game_version_string = "3.0.2.0";', 'bad_ver.game_version_string = "3.0.1.0";'),
            ("Future game version (3.0.2.0)", "Old game version (3.0.1.0)"),
            ("ok_ver.game_version_patch = 1;", "ok_ver.game_version_patch = 2;"),
            ('ok_ver.game_version_string = "3.0.1.0";', 'ok_ver.game_version_string = "3.0.2.0";'),
        ]),
    ]:
        fp = USS / rel
        s = fp.read_text(encoding="utf-8")
        for old, new in pairs:
            assert old in s, f"Missing {old!r} in {rel}"
            s = s.replace(old, new)
        fp.write_text(s, encoding="utf-8")
        print(f"Updated {rel}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
