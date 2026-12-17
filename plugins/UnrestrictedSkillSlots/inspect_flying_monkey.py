"""Inspect Spear 01[411] Flying Monkey (0xA6E1) in vanilla and modded v3.0.1.0 archives."""
import struct
import sys
from pathlib import Path

ROOT = Path(r"<REPO_ROOT>")
sys.path.insert(0, str(ROOT / "仁王3武技槽位魔改" / "verify"))
from independent_parsers import LfmbArchive, WeaponAction01

a3v = LfmbArchive(ROOT / "DLC2_v301/baseline/v301_vanilla/archive/archive_03.bin").decompress_entry(351)
a3m = LfmbArchive(ROOT / "DLC2_v301/build/arch_03_08_17/archive/archive_03.bin").decompress_entry(351)
for label, raw3 in [("VAN_03", a3v), ("MOD_03", a3m)]:
    n = struct.unpack_from("<I", raw3, 4)[0]
    for i in range(n):
        r = raw3[8 + i * 196 : 8 + (i + 1) * 196]
        if struct.unpack_from("<H", r, 0x18)[0] == 0xA6E1:
            cmd = struct.unpack_from("<H", r, 0x2C)[0]
            cmd2 = struct.unpack_from("<H", r, 0x30)[0]
            print(
                f"{label}: row={i} sid=0xA6E1 wep={r[0xAC]} cmd={cmd} (0x{cmd:02X}) cmd2={cmd2} "
                f"hi/mid/low={r[0xBA]}/{r[0xBB]}/{r[0xBC]} b8=0x{r[0xB8]:02X} b9={r[0xB9]}"
            )

for label, p in [
    ("VAN_01[411]", ROOT / "DLC2_v301/baseline/v301_vanilla/archive/archive_01.bin"),
    ("MOD_01[411]", ROOT / "DLC2_v301/build/arch_01_02_06/archive/archive_01.bin"),
]:
    g = WeaponAction01(LfmbArchive(p).decompress_entry(411), label)
    print(f"\n=== {label} rules with sk3c == 0xA6E1 ===")
    for st in g.actions:
        for list_id in range(len(g.state_lists[st.idx])):
            for ridx in g.state_lists[st.idx][list_id]:
                rl = g.rules[ridx]
                if rl.sk3c == 0xA6E1:
                    print(
                        f"  list={list_id} disp=0x{st.action_code:04X} mot={st.motion_id} "
                        f"owner=0x{st.owner_skill_id:08X} -> target=0x{rl.target_code:04X} inps={rl.inps} conds={rl.conds}"
                    )
    # Also check what callers point to 0x6370 and 0x6523 and 0x6507!
    print(f"=== {label} callers of 0x6370 / 0x6523 / 0x6507 ===")
    for target_disp in (0x6370, 0x6523, 0x6507):
        callers = []
        for st in g.actions:
            for ridx in g.state_lists[st.idx][1]:
                rl = g.rules[ridx]
                if rl.target_code == target_disp:
                    callers.append((f"0x{st.action_code:04X}", rl.inps))
        print(f"  -> 0x{target_disp:04X}: {len(callers)} callers, sample={callers[:6]}")
