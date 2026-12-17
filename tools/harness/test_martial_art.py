"""武技检查器的反例。使用小型内存记录，不依赖玩家包或游戏目录。"""
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
import check_martial_art as audit


def rule(idx, target, key=0xFFFF, edge=1, skill=-1, mode=0, flags=0):
    raw = bytearray(128)
    struct.pack_into("<H", raw, 0, target)
    struct.pack_into("<hhHHH", raw, 12, 0, 32767, key, 0xFFFF, 0xFFFF)
    raw[0x16], raw[0x19], raw[0x48] = edge, mode, flags
    struct.pack_into("<i", raw, 0x3C, skill)
    return SimpleNamespace(idx=idx, raw=bytes(raw), target_code=target, sk3c=skill,
                           fr_start=0, fr_end=32767, conds=(), inps=((key, edge),))


class TestMartialArt(unittest.TestCase):
    def setUp(self):
        self.guardian = rule(1, 0x0C43, 0xA3)
        self.seal = rule(2, 0x0C5E, 0x18, skill=0xEDC9)
        self.shift = rule(3, 0x6349, 0xA8, skill=0x5963)
        self.native = [self.guardian, self.seal, self.shift]

    def test_held_input_must_not_use_final_default(self):
        held = rule(4, 0x6F86, 210, edge=0, mode=1, flags=4)
        leave = rule(5, 0x6F88, mode=1, flags=4)
        self.assertTrue(audit.final_defaults([held]))
        self.assertTrue(audit.final_defaults([held, leave]))
        self.assertTrue(audit.final_defaults([leave, leave]))
        conditional = rule(6, 0x03F5, 5, edge=0, mode=1, flags=0x20)
        self.assertIsNone(audit.final_defaults([leave, conditional]))

    def test_same_row_number_with_passive_removed_and_item_substitution(self):
        for other in (rule(2, 0x0C5E, 0x18), rule(2, 0x0C39, 0x18),
                      rule(2, 0x0C5E, 0x18, edge=0, skill=0xEDC9)):
            self.assertTrue(audit.compare([self.guardian, other, self.shift], self.native))

    def test_three_routes_need_order_and_coverage(self):
        for seq in (self.native[::-1], self.native + [self.seal], self.native[1:], self.native[:-1]):
            self.assertTrue(audit.compare(seq, self.native))
        self.assertTrue(audit.compare([], []))
        renumbered = rule(99, 0x0C43, 0xA3)
        self.assertFalse(audit.compare([renumbered, self.seal, self.shift], self.native))

    def test_unconditional_return_before_cancels(self):
        resume = rule(4, 0x6F86)
        self.assertTrue(audit.compare([resume] + self.native, self.native))
        self.assertFalse(audit.compare(self.native + [resume], self.native))
        self.assertFalse(audit.compare([rule(5, 2, mode=1, flags=4)] + self.native, self.native))

    def test_overlapping_role_mapping_is_not_last_wins(self):
        with self.assertRaises(ValueError):
            audit.pairs(["6F81,6F82=62F7", "6F82=61C4"])


if __name__ == "__main__":
    unittest.main()
