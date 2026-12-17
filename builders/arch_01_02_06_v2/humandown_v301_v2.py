"""Nioh 3 Steam v3.0.1.0 (DLC2) HumanDown v5 builder across all 45 combat human tables.

Clean, structural (zero hardcoded v2.02 rule/state indices) port of the full HumanDown v5 chain
(nioh2loop + allhuman + bossbreak + nioh2boss) onto v3.0.1.0 vanilla archive_01.bin:
  - Relocates ALL custom HumanDown state codes into the verified collision-free block 0x5300..0x53FF:
      * 0x5300..0x532B: Per-table local states on the 32 shifted ACT32 tables (pull-up routers FA2..FA4,
        29 localized standing pull-up staggers with ki-regen pause / +0x39 -0x95 / Option A H4,
        M30022 slow knockdown fall, M30210 prone with 200% ki regen & f=100 getup, M30211/M30201
        lowR/lowL with ki-regen pause & unlocked +D2 pull-ups, H2 router, H1 gate, getup clones,
        and indirect cloned winded roots — zero collisions with DLC2 0x4Exx/0x4Fxx codes!).
      * 0x5340..0x5365: [302 -> 332] Universal Green-Ki Human NPC Layer (38 states, +0xA3 +0xD2
        double-locked on C0FA0 & C102D so Player (-D2) and Yokai (-A3) stay 100% vanilla,
        preserving all 6 new DLC2 grapple rules C1BC1/C1BC2 on C0FA0, and zero collisions with
        01[380] Joseph's 0x5000..0x518F vanilla range!).
  - Handles [78 -> 84] Yagyu Jubei's newly native v3.0.1.0 C102D (with b7=5 cap & -95 R7953 guard)
    and burst-counter stun C4E50 (EA7 clear).
  - Applies full BossBreak v4 + Nioh2Boss v5 fixes across ALL 10 shifted story human bosses
    (19->20, 41->44, 62->67, 70->75, 72->77, 78->84, 97->106, 198->214, 232->249, 315->345)
    AND ALL 10 new DLC2 combat human tables (131, 183, 187, 305, 366, 380, 443, 449, 466, 564):
      * 01[380] Joseph (Boss, u0e=64,529 -> delegates cleanly to [332] 0x5365 with only +12 list1
        refs, keeping 993 margin below 65,534!): caps b7=5 on C102D & all 7 C03F7 guard-break
        states, clears EA7 on C50C8 burst-counter stun, clears b7=5 on all 3 C0473 panting states,
        and hooks H1 -> 0x5365.
      * 01[564] Amakusa Shiro (Boss): caps b7=5 on C102D & C61C5 guard-break, clears b7=5 on
        C0473 & C63F1 panting, and hooks H1 -> 0x5365.
      * 01[366] Alchemist Soldier: hooks H1 -> 0x5365 on C61C5 (f>=6), C0473, C63F1 (C102D via [332]).
      * 01[131] Tachibana Muneshige: hooks bow-mode stagger C4E5E/C4E5F/C4E60 (+26 +95 f>=6 -> 0x5365,
        -95 guard on self-loop), mirroring [367 -> 406] Nasu no Yoichi; sword mode covered by [332].
      * 01[183, 187, 305, 443, 449, 466]: weapon-table DLC2 human NPCs (22C=190), audited 0 b7=5/EA7/
        EA5/kneeling issues and covered natively by [332] universal green-ki human layer.

Read-only on archive_01.bin. Does NOT write archive_01.bin; exposes build_humandown_45(v301_a01_path).
"""
from __future__ import annotations

from copy import deepcopy
from pathlib import Path
import struct
import sys

REPO_ROOT = Path(r"<REPO_ROOT>")
_VERIFY_DIR = str(REPO_ROOT / "仁王3武技槽位魔改" / "verify")
_CODEC_DIR = str(REPO_ROOT / "仁王3武技槽位魔改" / "re_archive" / "scripts")
for _d in (_VERIFY_DIR, _CODEC_DIR):
    if _d not in sys.path:
        sys.path.insert(0, _d)

from independent_parsers import LfmbArchive, WeaponAction01
from a01_a03_codec import WeaponActionFile, StateSublists

# ---------------------------------------------------------------------------
# Pinned v3.0.1.0 table indices & LFMO mapping for all 45 combat human tables
# ---------------------------------------------------------------------------
GLOBAL_SEC5_IDX_V301 = 384   # v2.02 347 -> v3.0.1.0 384 (630 x 208B records)
COMMON_HUMAN_IDX_V301 = 332  # v2.02 302 -> v3.0.1.0 332 (Human Common)

ACT35_OLD_TO_NEW: dict[int, int] = {
    19: 20,    # Takasugi Shinsaku (Boss, indirect)
    41: 44,    # Honda Tadakatsu (Boss, indirect)
    51: 56,
    62: 67,    # Red Woman (Boss, delegate -> [332])
    70: 75,    # Kajiwara Kagetoki (Boss, indirect)
    72: 77,    # Okita Soji (Boss, direct, kneeling->standing)
    78: 84,    # Yagyu Jubei (Boss, indirect, NEW native 0x102D in v3.0.1.0!)
    97: 106,   # Hiruko human (Boss, direct, kneeling->standing)
    122: 132,
    124: 135,  # 0x0BCC / 0x0BB9 soldier
    144: 155,
    148: 159,
    160: 172,
    198: 214,  # Takeda Shingen (Boss, direct, kneeling->standing)
    199: 215,
    202: 218,  # Training Ninja
    205: 221,
    218: 234,
    223: 240,
    224: 241,
    231: 248,
    232: 249,  # Yamagata Masakage (Boss, direct, kneeling->standing)
    281: 306,
    302: 332,  # Human Common (Universal Green-Ki Human Layer)
    315: 345,  # Tokugawa Kunimatsu (Boss, direct, split 0x0473/0x102D)
    334: 367,
    335: 368,
    361: 400,
    367: 406,  # Nasu no Yoichi (delegate -> [332])
    384: 425,
    413: 456,
    448: 496,
    488: 539,
    491: 542,  # Samurai soldier (-290)
    503: 554,
}
ACT35_NEW_TO_OLD: dict[int, int] = {v: k for k, v in ACT35_OLD_TO_NEW.items()}

ACT32_OLD: tuple[int, ...] = tuple(sorted(k for k in ACT35_OLD_TO_NEW if k not in (302, 62, 367)))
ACT32_V301: tuple[int, ...] = tuple(sorted(ACT35_OLD_TO_NEW[k] for k in ACT32_OLD))
EXTRA_INDIRECT_OLD: frozenset[int] = frozenset({19, 41, 70, 78})
EXTRA_INDIRECT_V301: frozenset[int] = frozenset(ACT35_OLD_TO_NEW[k] for k in EXTRA_INDIRECT_OLD)

STORY_BOSSES_OLD: tuple[int, ...] = (19, 41, 62, 70, 72, 78, 97, 198, 232, 315)
STORY_BOSSES_V301: tuple[int, ...] = tuple(ACT35_OLD_TO_NEW[k] for k in STORY_BOSSES_OLD)
KNEEL_BOSSES_V301: tuple[int, ...] = (67, 77, 106, 214, 249)  # 62, 72, 97, 198, 232

DLC2_NEW10_V301: tuple[int, ...] = (131, 183, 187, 305, 366, 380, 443, 449, 466, 564)
DLC2_WEAPON_NPC_V301: frozenset[int] = frozenset({183, 187, 305, 443, 449, 466})
DLC2_DELEGATE_EDIT_V301: frozenset[int] = frozenset({131, 366, 380, 564})
HUMANDOWN_45_V301: tuple[int, ...] = tuple(sorted(set(ACT35_OLD_TO_NEW.values()) | set(DLC2_NEW10_V301)))
assert len(HUMANDOWN_45_V301) == 45

# ---------------------------------------------------------------------------
# Relocated collision-free state codes inside 0x5300..0x53FF
# ---------------------------------------------------------------------------
PULL_8D_SRC: tuple[int, ...] = (
    0x8D0F, 0x8D11, 0x8D12, 0x8D13, 0x8D15,
    0x8D18, 0x8D1A, 0x8D1B, 0x8D1C, 0x8D1E,
    0x8D21, 0x8D23, 0x8D24, 0x8D25, 0x8D27,
    0x8D2A, 0x8D2C, 0x8D2D, 0x8D2E, 0x8D30,
    0x8D5E, 0x8D5F, 0x8D60,
    0x8D75, 0x8D76, 0x8D77, 0x8D78, 0x8D79,
    0x8DB5,
)
assert len(PULL_8D_SRC) == 29

# Per-table local block: 0x5300..0x533F
LOCAL_FA2 = 0x5300
LOCAL_FA3 = 0x5301
LOCAL_FA4 = 0x5302
LOCAL_MAP_8D: dict[int, int] = {src: 0x5303 + i for i, src in enumerate(PULL_8D_SRC)}
assert min(LOCAL_MAP_8D.values()) == 0x5303 and max(LOCAL_MAP_8D.values()) == 0x531F
LOCAL_FALL = 0x5320
LOCAL_PRONE = 0x5321
LOCAL_LOWR = 0x5322
LOCAL_LOWL = 0x5323
LOCAL_H2_ROUTER = 0x5324
LOCAL_H1_GATE = 0x5325
LOCAL_GETUP_R = 0x5326
LOCAL_GETUP_L = 0x5327
LOCAL_ROOT_0473 = 0x5329
LOCAL_ROOT_4F97 = 0x532A
LOCAL_ROOT_4F98 = 0x532B
LOCAL_ALL_CODES: frozenset[int] = frozenset(range(0x5300, 0x5340))

# [332] Universal Green-Ki Human NPC Layer block: 0x5340..0x5365 (38 states)
CODE332_FA2 = 0x5340
CODE332_FA3 = 0x5341
CODE332_FA4 = 0x5342
MAP332_8D: dict[int, int] = {src: 0x5343 + i for i, src in enumerate(PULL_8D_SRC)}
assert min(MAP332_8D.values()) == 0x5343 and max(MAP332_8D.values()) == 0x535F
CODE332_FALL = 0x5360
CODE332_PRONE = 0x5361
CODE332_LOWR = 0x5362
CODE332_LOWL = 0x5363
CODE332_H2_ROUTER = 0x5364
CODE332_H1_GATE = 0x5365
CODES_332_NEW: frozenset[int] = frozenset(range(0x5340, 0x5366))
assert len(CODES_332_NEW) == 38

# Motion keys for bank 0 (0x473B0BBE) verification & kneeling->standing conversion
PK_30350 = bytes.fromhex("6a803561")
R284_30350 = bytes.fromhex("12edc059")
PK_4 = bytes.fromhex("4d881b8a")
R284_4 = bytes.fromhex("65f9fdc3")

# The 8 standard hit/stagger condition IDs moved BELOW H1/H2 (so H1/H2 take priority over them)
MOVED_BELOW_H1_CONDS: tuple[int, ...] = (0x3FC, 0x31A, 0x403, 0xB8, 0x1B, 0x3A, 0x1A, 0x25)
MOVED_BELOW_H1_SET: frozenset[int] = frozenset(MOVED_BELOW_H1_CONDS)

# Exact structural signatures of the 49 C0FA0 guard templates (matched directly from [332] C0FA0)
# Each entry: (dst_action_code, required_term_frozenset, is_40e_special)
PRIORITY_GUARD_PATTERNS: tuple[tuple[int, frozenset[tuple[tuple[int, int], bool]]], ...] = (
    (0x1B9A, frozenset({((0x26, 0), True), ((0x2C0, 1), True), ((0x4CE, 0x6633), True)})),
    (0x1BC1, frozenset({((0x26, 0), True), ((0x2C0, 1), True), ((0x634, 0x17C20), True), ((0xDB, 0), True)})),
    (0x1BB2, frozenset({((0x26, 0), True), ((0x2C0, 1), True), ((0x4CE, 0x7AB), True)})),
    (0x0FB2, frozenset({((0x26, 0), True), ((0x33, 0), True)})),
    (0x0FDB, frozenset({((0x26, 0), True), ((0x40B, 0), True), ((0x81, 0), True), ((0xA3, 0), True)})),
    (0x8D1E, frozenset({((0x26, 0), True), ((0x40B, 0), True), ((0x81, 0), False), ((0xA3, 0), True)})),
    (0x0FA7, frozenset({((0x26, 0), True), ((0x40A, 0), True), ((0x81, 0), True), ((0xA3, 0), True)})),
    (0x8D18, frozenset({((0x26, 0), True), ((0x40A, 0), True), ((0x81, 0), False), ((0xA3, 0), True)})),
    (0x0FF8, frozenset({((0x26, 0), True), ((0xE9, 0), True), ((0x81, 0), True), ((0xA3, 0), True)})),
    (0x8DA9, frozenset({((0x26, 0), True), ((0x402, 0), True)})),
    (0x1739, frozenset({((0x26, 0), True), ((0x400, 0), True)})),
    (0x8DA6, frozenset({((0x26, 0), True), ((0x401, 0), True)})),
    (0x16F7, frozenset({((0x26, 0), True), ((0x3FE, 0), True)})),
    (0x8E67, frozenset({((0x26, 0), True), ((0x40D, 0), True)})),
    (0x8DEE, frozenset({((0x26, 0), True), ((0x407, 0), True), ((0x81, 0), True), ((0x3D7, 0), True)})),
    (0x8DEE, frozenset({((0x26, 0), True), ((0x408, 0), True), ((0x81, 0), True), ((0x3D7, 0), True)})),
    (0x8D70, frozenset({((0x26, 0), True), ((0x407, 0), True), ((0x3D7, 0), True), ((0xE0, 0), True)})),
    (0x8D70, frozenset({((0x26, 0), True), ((0x408, 0), True), ((0x3D7, 0), True), ((0xE0, 0), True)})),
    (0x8D72, frozenset({((0x26, 0), True), ((0x407, 0), True), ((0x3D7, 0), True), ((0xE0, 0), False)})),
    (0x8D72, frozenset({((0x26, 0), True), ((0x408, 0), True), ((0x3D7, 0), True), ((0xE0, 0), False)})),
    (0x8D8C, frozenset({((0x26, 0), True), ((0x3FD, 0), True)})),
    (0x0FA7, frozenset({((0x26, 0), True), ((0x23, 0), True), ((0xCD, 0), True)})),
    (0x0FA7, frozenset({((0x26, 0), True), ((0x19, 0), True)})),
    (0x0FA5, frozenset({((0x26, 0), True), ((0x7E, 0), True)})),
    (0x0FAF, frozenset({((0x26, 0), True), ((0x21, 0), True)})),
    (0x0FB0, frozenset({((0x26, 0), True), ((0x22, 0), True)})),
    (0x0FB0, frozenset({((0x26, 0), True), ((0x40C, 0), True)})),
    (0x0FC3, frozenset({((0x26, 0), True), ((0xA1, 0), True)})),
    (0x8DC6, frozenset({((0x26, 0), True), ((0x405, 0), True), ((0x81, 0), True), ((0xA3, 0), True)})),
    (0x0FAD, frozenset({((0x26, 0), True), ((0x1C, 0), True)})),
    (0x0FB1, frozenset({((0x26, 0), True), ((0x32, 0), True)})),
    (0x0FAA, frozenset({((0x26, 0), True), ((0x1D, 0), True)})),
    (0x0FAE, frozenset({((0x26, 0), True), ((0xDC, 0), True)})),
    (0x0FA5, frozenset({((0x26, 0), True), ((0x1E, 0), True)})),
    (0x0FAB, frozenset({((0x26, 0), True), ((0x3FA, 0), True)})),
    (0x0FF8, frozenset({((0x26, 0), True), ((0xB5, 0), True)})),
    (0x8DB5, frozenset({((0x26, 0), True), ((0xB9, 0), True)})),
    (0x0FAC, frozenset({((0x26, 0), True), ((0x3FB, 0), True)})),
    (0x0FA9, frozenset({((0x26, 0), True), ((0x1F, 0), True)})),
    (0x8D91, frozenset({((0x26, 0), True), ((0x3FF, 0), True)})),
    (0x8DBD, frozenset({((0x26, 0), True), ((0x404, 0), True), ((0x2F2, 0), True)})),
    (0x8E1A, frozenset({((0x40E, 0), True), ((0x0F, 0), False), ((0x10, 0), False), ((0x00, 0), True)})),
)

BELOW_H1_GUARD_PATTERNS: tuple[tuple[int, frozenset[tuple[tuple[int, int], bool]]], ...] = (
    (0x8D18, frozenset({((0x26, 0), True), ((0x3FC, 0), True)})),
    (0x8D5C, frozenset({((0x26, 0), True), ((0x31A, 0), True)})),
    (0x8DB1, frozenset({((0x26, 0), True), ((0x403, 0), True)})),
    (0x0FA4, frozenset({((0x26, 0), True), ((0xB8, 0), True)})),
    (0x0FA8, frozenset({((0x26, 0), True), ((0x1B, 0), True)})),
    (0x0FA4, frozenset({((0x26, 0), True), ((0x3A, 0), True)})),
    (0x0FA4, frozenset({((0x26, 0), True), ((0x1A, 0), True)})),
    (0x0FA2, frozenset({((0x26, 0), True), ((0x25, 0), True)})),
)


# ---------------------------------------------------------------------------
# Low-level binary helpers (100% structural, zero hardcoded rule indices)
# ---------------------------------------------------------------------------
def u16(buf: bytes | bytearray, off: int = 0) -> int:
    return struct.unpack_from("<H", buf, off)[0]


def i16(buf: bytes | bytearray, off: int = 0) -> int:
    return struct.unpack_from("<h", buf, off)[0]


def u32(buf: bytes | bytearray, off: int = 0) -> int:
    return struct.unpack_from("<I", buf, off)[0]


def i32(buf: bytes | bytearray, off: int = 0) -> int:
    return struct.unpack_from("<i", buf, off)[0]


def rule_dst(r: bytes | bytearray) -> int:
    return struct.unpack_from("<H", r, 0)[0]


def rule_terms(r: bytes | bytearray) -> frozenset[tuple[tuple[int, int], bool]]:
    out = []
    cids = struct.unpack_from("<5H", r, 32)
    neg_mask = r[42]
    for i, cid in enumerate(cids):
        if cid == 0xFFFF:
            continue
        p = struct.unpack_from("<I", r, 96 + 4 * i)[0]
        arg = 0 if p in (0, 0xFFFFFFFF) else p
        out.append(((cid, arg), not bool(neg_mask & (1 << i))))
    return frozenset(out)


def has_cond(r: bytes | bytearray, cid: int, positive: bool | None = None) -> bool:
    cids = struct.unpack_from("<5H", r, 32)
    if cid not in cids:
        return False
    if positive is None:
        return True
    slot = cids.index(cid)
    is_neg = bool(r[42] & (1 << slot))
    return is_neg == (not positive)


def drop_cond_bytes(raw128: bytes | bytearray, cid: int) -> bytearray:
    r = bytearray(raw128)
    cids = list(struct.unpack_from("<5H", r, 32))
    assert cid in cids, (hex(cid), [hex(x) for x in cids])
    slot = cids.index(cid)
    struct.pack_into("<H", r, 32 + slot * 2, 0xFFFF)
    struct.pack_into("<I", r, 96 + slot * 4, 0)
    r[42] &= ~(1 << slot)
    return r


def add_cond_bytes(raw128: bytes | bytearray, cid: int, positive: bool, arg: int = 0) -> bytearray:
    r = bytearray(raw128)
    cids = list(struct.unpack_from("<5H", r, 32))
    assert cid not in cids and 0xFFFF in cids, (hex(cid), [hex(x) for x in cids])
    slot = cids.index(0xFFFF)
    struct.pack_into("<H", r, 32 + slot * 2, cid)
    struct.pack_into("<I", r, 96 + slot * 4, arg)
    if positive:
        r[42] &= ~(1 << slot)
    else:
        r[42] |= 1 << slot
    return r


def join_rule_conds(anchor: bytes | bytearray, donor: bytes | bytearray, dst: int) -> bytearray:
    """Intersect anchor's conditions with donor's conditions (preserving anchor's metadata & extra conds)."""
    assert anchor[25] == 0 and anchor[56] == 0 and donor[56] == 0
    b = bytearray(anchor)
    struct.pack_into("<H", b, 0, dst)
    b[32:43] = donor[32:43]
    b[96:116] = donor[96:116]
    # Note: for +40E special rule in C0FA0, normalize to clean +26 +40E (matching fixture205.py)
    d_terms = rule_terms(donor)
    if ((0x40E, 0), True) in d_terms and ((0x26, 0), True) not in d_terms:
        struct.pack_into("<5H", b, 32, 0x26, 0x40E, 0xFFFF, 0xFFFF, 0xFFFF)
        b[42] = 0
        b[96:116] = bytes(20)
    cur_terms = rule_terms(b)
    for (tok, arg), pos in sorted(rule_terms(anchor) - cur_terms):
        cids = list(struct.unpack_from("<5H", b, 32))
        assert 0xFFFF in cids, (hex(tok), [hex(x) for x in cids])
        slot = cids.index(0xFFFF)
        struct.pack_into("<H", b, 32 + slot * 2, tok)
        struct.pack_into("<I", b, 96 + slot * 4, arg)
        if not pos:
            b[42] |= 1 << slot
    return b


def sec1_slots(body: bytes | bytearray, end_off: int = 160):
    for off in range(64, end_off, 6):
        ev = u16(body, off)
        if ev != 0xFFFF:
            yield off, ev, i16(body, off + 2), i16(body, off + 4)


def sec5_record(wf: WeaponActionFile, idx: int) -> bytes:
    n5 = u16(wf.s0_header, 22)
    assert u16(wf.s0_header, 24) == 208 and idx < n5, (idx, n5)
    return bytes(wf.raw_sections[5][208 * idx : 208 * (idx + 1)])


def ev_ki_mode(wf: WeaponActionFile, sec5_global: bytes, ev: int) -> tuple[int | None, int | None]:
    if ev >= 10000:
        idx = ev - 10000
        if (idx + 1) * 208 > len(sec5_global):
            return None, None
        rec = sec5_global[idx * 208 : (idx + 1) * 208]
    else:
        rec = sec5_record(wf, ev)
    return struct.unpack_from("<HB", rec, 4)


def ev_b7(wf: WeaponActionFile, sec5_global: bytes, ev: int) -> int:
    if ev == 0xFFFF:
        return 0xFF
    if ev >= 10000:
        idx = ev - 10000
        if idx * 208 + 7 >= len(sec5_global):
            return 0xFF
        return sec5_global[idx * 208 + 7]
    if ev * 208 + 7 >= len(wf.raw_sections[5]):
        return 0xFF
    return wf.raw_sections[5][ev * 208 + 7]


def scan_b7_slots(wf: WeaponActionFile, sec5_global: bytes, body: bytes | bytearray) -> list[tuple[int, int, int, int, int]]:
    out = []
    for off in range(64, 184, 6):
        ev, s, e = struct.unpack_from("<HHH", body, off)
        if ev == 0xFFFF:
            continue
        b7 = ev_b7(wf, sec5_global, ev)
        if b7 != 0xFF:
            out.append((off, ev, s, e, b7))
    return out


def state_index_map(wf: WeaponActionFile) -> dict[int, int]:
    return {wf.get_state_action_id(i): i for i in range(len(wf.sec1_records))}


def as_bytes(wf: WeaponActionFile) -> bytes:
    return wf.to_bytes(preserve_state_blen=True, update_sum_list1=True)


class RuleBuilder:
    """Append-only deduplicating transition rule allocator for a WeaponActionFile."""

    def __init__(self, wf: WeaponActionFile):
        self.wf = wf
        tags = [u16(r, 94) for r in wf.sec3_records if u16(r, 92) == 1]
        self.next_tag = (max(tags) + 1) if tags else 0
        self._cache: dict[bytes, int] = {}

    def add_raw(self, raw128: bytes | bytearray) -> int:
        key = bytes(raw128[:92]) + bytes(raw128[96:])
        if key in self._cache:
            return self._cache[key]
        r = bytearray(raw128)
        struct.pack_into("<HH", r, 92, 1, self.next_tag)
        self.next_tag += 1
        ri = self.wf.append_transition(bytes(r))
        self._cache[key] = ri
        return ri

    def clone(
        self,
        raw128: bytes | bytearray,
        *,
        dst: int | None = None,
        fmin: int | None = None,
        fmax: int | None = None,
        b24: int | None = None,
        r25: int | None = None,
        drop_conds: tuple[int, ...] = (),
        add_conds: tuple[tuple[int, bool], ...] = (),
        set_conds: list[tuple[int, bool]] | None = None,
    ) -> int:
        r = bytearray(raw128)
        if dst is not None:
            struct.pack_into("<H", r, 0, dst)
        if fmin is not None:
            struct.pack_into("<h", r, 12, fmin)
        if fmax is not None:
            struct.pack_into("<h", r, 14, fmax)
        if b24 is not None:
            struct.pack_into("<H", r, 24, b24)
        if r25 is not None:
            r[25] = r25
        if set_conds is not None:
            assert len(set_conds) <= 5
            neg_mask = 0
            for i in range(5):
                if i < len(set_conds):
                    cid, pos = set_conds[i]
                    struct.pack_into("<H", r, 32 + 2 * i, cid)
                    if not pos:
                        neg_mask |= 1 << i
                else:
                    struct.pack_into("<H", r, 32 + 2 * i, 0xFFFF)
                struct.pack_into("<I", r, 96 + 4 * i, 0)
            r[42] = neg_mask
        else:
            for cid in drop_conds:
                r = drop_cond_bytes(r, cid)
            for cid, pos in add_conds:
                r = add_cond_bytes(r, cid, pos)
        return self.add_raw(r)


def ensure_sec5_bytes(wf: WeaponActionFile, want208: bytes) -> int:
    assert len(want208) == 208
    n5 = u16(wf.s0_header, 22)
    for m in range(n5):
        if sec5_record(wf, m) == want208:
            return m
    wf.raw_sections[5].extend(want208)
    struct.pack_into("<H", wf.s0_header, 22, n5 + 1)
    assert sec5_record(wf, n5) == want208
    return n5


def make_sec5_0x28_zero(src332: WeaponActionFile) -> bytes:
    raw = bytearray(sec5_record(src332, 0x28))
    assert struct.unpack_from("<HB", raw, 4) == (50, 0)
    assert struct.unpack_from("<Q", raw, 8)[0] == 0x2000
    struct.pack_into("<H", raw, 4, 0)
    return bytes(raw)


def cap_b7_5_to_6(wf: WeaponActionFile, sec5_global: bytes, code: int) -> int:
    cmap = state_index_map(wf)
    si = cmap[code]
    body = wf.sec1_records[si]
    found = [(off, ev, s, e) for off, ev, s, e, b7 in scan_b7_slots(wf, sec5_global, body) if b7 == 5 and e > 6]
    assert found, f"No b7=5 (e>6) found on C{code:04X}"
    for off, ev, s, e in found:
        assert s == 0, (hex(code), off, hex(ev), s, e)
        struct.pack_into("<H", body, off + 4, 6)
    return len(found)


def clear_b7_5(wf: WeaponActionFile, sec5_global: bytes, code: int) -> int:
    cmap = state_index_map(wf)
    si = cmap[code]
    body = wf.sec1_records[si]
    found = [(off, ev, s, e) for off, ev, s, e, b7 in scan_b7_slots(wf, sec5_global, body) if b7 == 5]
    assert found, f"No b7=5 found on C{code:04X}"
    for off, ev, s, e in found:
        struct.pack_into("<HHH", body, off, 0xFFFF, 0, 0xFFFF)
    return len(found)


def clear_ea7(wf: WeaponActionFile, code: int) -> None:
    si = state_index_map(wf)[code]
    rec = wf.sec1_records[si]
    assert rec[4] & 0x04, f"Expected EA7 set on C{code:04X}"
    rec[4] &= ~0x04


def clear_ea5(wf: WeaponActionFile, code: int) -> None:
    si = state_index_map(wf)[code]
    rec = wf.sec1_records[si]
    assert rec[2] & 0x01, f"Expected EA5 set on C{code:04X}"
    rec[2] &= ~0x01


def convert_to_standing_102d(wf: WeaponActionFile, code: int) -> None:
    si = state_index_map(wf)[code]
    rec = wf.sec1_records[si]
    assert i32(rec, 32) == 30100, (hex(code), i32(rec, 32))
    rec[0] |= 0x10
    rec[4] &= ~0x04
    rec[25] = 0x00
    struct.pack_into("<i", rec, 32, 30350)
    struct.pack_into("<HHH", rec, 160, 0xFFFF, 0, 0xFFFF)
    rec[240:244] = PK_30350
    rec[284:288] = R284_30350


def convert_to_standing_0473(wf: WeaponActionFile, code: int) -> None:
    si = state_index_map(wf)[code]
    rec = wf.sec1_records[si]
    assert i32(rec, 32) == 30101, (hex(code), i32(rec, 32))
    rec[0] |= 0x10
    rec[4] &= ~0x04
    rec[25] = 0x02
    struct.pack_into("<i", rec, 32, 4)
    struct.pack_into("<HHH", rec, 160, 0xFFFF, 0, 0xFFFF)
    rec[240:244] = PK_4
    rec[284:288] = R284_4


# ---------------------------------------------------------------------------
# Structural extractor for v3.0.1.0 [332] Human Common templates
# ---------------------------------------------------------------------------
class Common332Templates:
    """Structurally resolved rules & records from clean v3.0.1.0 archive_01[332]."""

    def __init__(self, raw332: bytes, sec5_global: bytes):
        self.raw = raw332
        self.wf = WeaponActionFile(raw332)
        self.sec5_global = sec5_global
        self.cmap = state_index_map(self.wf)
        self.sec5_0x28_raw = sec5_record(self.wf, 0x28)
        self.sec5_0x28_zero = make_sec5_0x28_zero(self.wf)
        self.sec5_0xF3_raw = sec5_record(self.wf, 0xF3)
        assert struct.unpack_from("<HB", self.sec5_0xF3_raw, 4) == (200, 0)

        # Resolve C0FA0 structure
        fa0_ls = list(self.wf.states[self.cmap[0x0FA0]].lists[1])
        self.fa0_list1 = fa0_ls
        fa6_positions = [
            i for i, ri in enumerate(fa0_ls)
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FA6
            and self.wf.sec3_records[ri][25] == 255
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x95, 0), True)})
        ]
        assert len(fa6_positions) == 1, fa6_positions
        self.pos_fa6 = fa6_positions[0]

        fb2_positions = [
            i for i, ri in enumerate(fa0_ls)
            if i >= 6 and rule_dst(self.wf.sec3_records[ri]) == 0x0FB2
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x33, 0), True)})
        ]
        assert len(fb2_positions) >= 1
        self.pos_fb2_first = fb2_positions[0]

        fa5_positions = [
            i for i, ri in enumerate(fa0_ls)
            if i < self.pos_fa6 and rule_dst(self.wf.sec3_records[ri]) == 0x0FA5
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x7E, 0), True)})
        ]
        assert len(fa5_positions) == 1
        self.pos_fa5 = fa5_positions[0]

        # Special prefix for [332] fall/prone (preserves ALL 6 new DLC2 grapple rules C1BC1/C1BC2!)
        self.fa0_special_prefix = fa0_ls[6 : self.pos_fb2_first + 1] + fa0_ls[self.pos_fa5 + 1 : self.pos_fa6]

        # Match priority & below-H1 guard rules structurally from C0FA0
        self.priority_guard_rules: list[bytes] = []
        for want_dst, want_terms in PRIORITY_GUARD_PATTERNS:
            cands = [
                ri for ri in fa0_ls
                if rule_dst(self.wf.sec3_records[ri]) == want_dst
                and rule_terms(self.wf.sec3_records[ri]) == want_terms
                and self.wf.sec3_records[ri][25] == 0
            ]
            assert cands, f"Unmatched priority guard dst=C{want_dst:04X} terms={want_terms}"
            self.priority_guard_rules.append(bytes(self.wf.sec3_records[cands[0]]))

        self.below_h1_guard_rules: list[bytes] = []
        for want_dst, want_terms in BELOW_H1_GUARD_PATTERNS:
            cands = [
                ri for ri in fa0_ls
                if rule_dst(self.wf.sec3_records[ri]) == want_dst
                and rule_terms(self.wf.sec3_records[ri]) == want_terms
                and self.wf.sec3_records[ri][25] == 0
            ]
            assert cands, f"Unmatched below-H1 guard dst=C{want_dst:04X} terms={want_terms}"
            self.below_h1_guard_rules.append(bytes(self.wf.sec3_records[cands[0]]))

        # Resolve key single rules structurally
        c102d_ls = self.wf.states[self.cmap[0x102D]].lists[1]
        hit26_cands = [
            ri for ri in c102d_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FA0
            and self.wf.sec3_records[ri][25] == 0
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True)})
        ]
        assert len(hit26_cands) == 1
        self.ri_hit26 = hit26_cands[0]
        self.raw_hit26 = bytes(self.wf.sec3_records[self.ri_hit26])

        s8d12_ls = self.wf.states[self.cmap[0x8D12]].lists[1]
        r4590_cands = [
            ri for ri in s8d12_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0473
            and i16(self.wf.sec3_records[ri], 12) == -103
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x95, 0), True)})
        ]
        assert len(r4590_cands) == 1
        self.ri_4590 = r4590_cands[0]

        gc39_cands = [
            ri for ri in s8d12_ls
            if self.wf.sec3_records[ri][25] != 255 and has_cond(self.wf.sec3_records[ri], 0x39, True)
        ]
        assert len(gc39_cands) == 10
        self.gc39_rules = frozenset(gc39_cands)

        s8db5_ls = self.wf.states[self.cmap[0x8DB5]].lists[1]
        r8db5_cands = [
            ri for ri in s8db5_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FA2
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True)})
        ]
        assert len(r8db5_cands) == 1
        self.ri_8db5_fa2 = r8db5_cands[0]

        # Resolve C0FED, C0FE5, C0FE8, C0FE2 structural rules
        fed_ls = self.wf.states[self.cmap[0x0FED]].lists[1]
        fed_end = [
            ri for ri in fed_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE5
            and u16(self.wf.sec3_records[ri], 24) == 0x01FF
            and not rule_terms(self.wf.sec3_records[ri])
        ]
        assert len(fed_end) == 1
        self.ri_fed_end = fed_end[0]

        fe5_ls = self.wf.states[self.cmap[0x0FE5]].lists[1]
        fe5_loop = [
            ri for ri in fe5_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE5 and self.wf.sec3_records[ri][25] == 1
        ]
        fe5_end = [
            ri for ri in fe5_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE7
            and u16(self.wf.sec3_records[ri], 24) == 0x01FF
            and not rule_terms(self.wf.sec3_records[ri])
        ]
        assert len(fe5_loop) == 1 and len(fe5_end) == 1
        self.ri_fe5_loop = fe5_loop[0]
        self.ri_fe5_end = fe5_end[0]

        fe8_ls = self.wf.states[self.cmap[0x0FE8]].lists[1]
        self.ri_fe8_to_fe5 = [
            ri for ri in fe8_ls if rule_dst(self.wf.sec3_records[ri]) == 0x0FE5 and self.wf.sec3_records[ri][25] == 1
        ]
        self.ri_fe8_end = [
            ri for ri in fe8_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE7
            and u16(self.wf.sec3_records[ri], 24) == 0x01FF
            and not rule_terms(self.wf.sec3_records[ri])
        ][0]
        self.ri_fe8_plus20_fa0 = frozenset(
            ri for ri in fe8_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FA0
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x20, 0), True)})
        )
        assert len(self.ri_fe8_plus20_fa0) == 2
        self.ri_fe8_self = frozenset(ri for ri in fe8_ls if rule_dst(self.wf.sec3_records[ri]) == 0x0FE8)
        self.ri_fe8_to_fe9 = [
            ri for ri in fe8_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE9
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x7E, 0), True), ((0x20, 0), True)})
        ][0]
        self.fe8_d2_rules = [
            ri for ri in fe8_ls
            if has_cond(self.wf.sec3_records[ri], 0x26, True)
            and has_cond(self.wf.sec3_records[ri], 0x95, False)
            and has_cond(self.wf.sec3_records[ri], 0xD2, True)
        ]
        assert [rule_dst(self.wf.sec3_records[ri]) for ri in self.fe8_d2_rules] == [0x0FA4, 0x0FA4, 0x0FA2, 0x0FA3]

        fe2_ls = self.wf.states[self.cmap[0x0FE2]].lists[1]
        self.ri_fe2_end = [
            ri for ri in fe2_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE1
            and u16(self.wf.sec3_records[ri], 24) == 0x01FF
            and not rule_terms(self.wf.sec3_records[ri])
        ][0]
        self.ri_fe2_self = frozenset(ri for ri in fe2_ls if rule_dst(self.wf.sec3_records[ri]) == 0x0FE2)
        self.ri_fe2_to_fe3 = [
            ri for ri in fe2_ls
            if rule_dst(self.wf.sec3_records[ri]) == 0x0FE3
            and rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x7E, 0), True), ((0x20, 0), True)})
        ][0]
        self.fe2_d2_rules = [
            ri for ri in fe2_ls
            if has_cond(self.wf.sec3_records[ri], 0x26, True)
            and has_cond(self.wf.sec3_records[ri], 0x95, False)
            and has_cond(self.wf.sec3_records[ri], 0xD2, True)
        ]
        assert [rule_dst(self.wf.sec3_records[ri]) for ri in self.fe2_d2_rules] == [0x0FA4, 0x0FA4, 0x0FA2, 0x0FA3]

        # Extract a clean +26 +80 -> 0x0FA0 template from C0FE8 for fall -95 guard
        r80_cands = [
            ri for ri in fe8_ls
            if rule_terms(self.wf.sec3_records[ri]) == frozenset({((0x26, 0), True), ((0x80, 0), True)})
            and self.wf.sec3_records[ri][25] == 0
        ]
        assert r80_cands
        self.raw_hit26_80 = bytes(self.wf.sec3_records[r80_cands[0]])


# ---------------------------------------------------------------------------
# 1. [302 -> 332] Universal Green-Ki Human NPC Layer (0x5340..0x5365)
# ---------------------------------------------------------------------------
def _build_common_332(tpl: Common332Templates) -> tuple[bytes, dict]:
    ed = WeaponActionFile(tpl.raw)
    van = WeaponActionFile(tpl.raw)
    cmap = state_index_map(ed)
    rb = RuleBuilder(ed)
    n_van_s1 = len(van.sec1_records)
    n_rules_before = len(ed.sec3_records)

    # Ensure 0x5340..0x5365 collision-free on [332]
    assert CODES_332_NEW.isdisjoint(cmap)

    # Append sec5_0x28_zero without touching vanilla sec5[0x28] or sec5[0xF3]
    sec5_0x28_zero = ensure_sec5_bytes(ed, tpl.sec5_0x28_zero)
    assert sec5_record(ed, 0xF3) == tpl.sec5_0xF3_raw

    orig_fa0_list1 = list(ed.states[cmap[0x0FA0]].lists[1])

    # Shared double-locked (+0xA3 +0xD2) core rules
    r_h1_fall = rb.clone(
        tpl.raw_hit26, dst=CODE332_FALL, b24=0x00FF,
        add_conds=((0x95, True), (0xA3, True), (0xD2, True)),
    )
    r_102d_h1 = rb.clone(
        tpl.raw_hit26, dst=CODE332_H1_GATE, fmin=6, fmax=32767, b24=0x00FF,
        add_conds=((0x95, True), (0xA3, True), (0xD2, True)),
    )
    r_26_negD2 = rb.clone(tpl.raw_hit26, dst=0x0FA0, b24=0x00FF, add_conds=((0xD2, False),))
    r_26_negA3 = rb.clone(tpl.raw_hit26, dst=0x0FA0, b24=0x00FF, add_conds=((0xA3, False),))
    r_26_neg95 = rb.clone(tpl.raw_hit26, dst=0x0FA0, b24=0x00FF, add_conds=((0x95, False),))

    # Hook 1: [332] C0FA0
    ed.states[cmap[0x0FA0]].lists[1].insert(tpl.pos_fa6, r_h1_fall)

    # Hook 2: [332] C102D
    ls_102d = ed.states[cmap[0x102D]].lists[1]
    assert ls_102d.count(tpl.ri_hit26) == 1
    p_hit = ls_102d.index(tpl.ri_hit26)
    ls_102d[p_hit : p_hit + 1] = [r_102d_h1, r_26_negD2, r_26_negA3, r_26_neg95]

    added_codes: list[int] = []

    def append_state(code: int, body: bytearray, ls1: list[int]) -> None:
        struct.pack_into("<H", body, 12, code)
        ed.states.append(StateSublists(lists=[[], ls1, [], [], [], [], [], []], orig_blen=0))
        ed.sec1_records.append(body)
        added_codes.append(code)

    # States 0x5340..0x5342: FA2/FA3/FA4 routers (mot=-1)
    for src_rc, dst_rc in ((0x0FA2, CODE332_FA2), (0x0FA3, CODE332_FA3), (0x0FA4, CODE332_FA4)):
        body = bytearray(tpl.wf.sec1_records[tpl.cmap[src_rc]])
        assert i32(body, 32) == -1 and u32(body, 0xF0) == 0
        ls_rc = []
        for ri in tpl.wf.states[tpl.cmap[src_rc]].lists[1]:
            dst = rule_dst(tpl.wf.sec3_records[ri])
            if dst == 0x8D5C:
                ls_rc.append(rb.clone(tpl.wf.sec3_records[ri], dst=CODE332_FALL))
            elif dst in MAP332_8D:
                ls_rc.append(rb.clone(tpl.wf.sec3_records[ri], dst=MAP332_8D[dst]))
            else:
                assert dst in (0x0FC3, 0x102D, 0x0FFA, 0x0FF8), (hex(src_rc), ri, hex(dst))
                ls_rc.append(ri)
        append_state(dst_rc, body, ls_rc)

    # States 0x5343..0x535F: 29 PULL_8D_SRC standing pull-up staggers
    for src_code in PULL_8D_SRC:
        local_code = MAP332_8D[src_code]
        body = bytearray(tpl.wf.sec1_records[tpl.cmap[src_code]])
        assert (body[0] & 0x30) == 0 and body[2] == 0x04
        body[0] |= 0x10
        seen_2758 = seen_28 = 0
        for off, e, lo, hi in list(sec1_slots(body)):
            if e == 0x2758:
                struct.pack_into("<hh", body, off + 2, 0, -1)
                seen_2758 += 1
            elif e == 0x28:
                struct.pack_into("<H", body, off, sec5_0x28_zero)
                seen_28 += 1
        assert seen_2758 == 1 and seen_28 == 1, (hex(src_code), seen_2758, seen_28)
        for _, e, _, _ in sec1_slots(body):
            v4, m6 = ev_ki_mode(ed, tpl.sec5_global, e)
            assert not (m6 == 0 and v4 > 0), (hex(local_code), hex(e), v4, m6)

        ls_st = []
        found_hit = found_4590 = False
        gc39_cnt = 0
        for ri in tpl.wf.states[tpl.cmap[src_code]].lists[1]:
            if ri == tpl.ri_4590:
                found_4590 = True
                ls_st.append(ri)
            elif ri in tpl.gc39_rules:
                gc39_cnt += 1
                ls_st.append(rb.clone(tpl.wf.sec3_records[ri], add_conds=((0x95, False),)))
            elif ri == tpl.ri_8db5_fa2:
                assert src_code == 0x8DB5
                ls_st.append(rb.clone(tpl.wf.sec3_records[ri], dst=CODE332_FA2, add_conds=((0x95, False),)))
            elif ri == tpl.ri_hit26:
                found_hit = True
                ls_st.extend([r_102d_h1, r_26_neg95])
            else:
                assert not has_cond(tpl.wf.sec3_records[ri], 0x26, True), (hex(src_code), ri)
                ls_st.append(ri)
        assert found_hit and found_4590 and gc39_cnt == 10
        append_state(local_code, body, ls_st)

    # State 0x5360: fall (M30022, cloned from C0FED)
    body_fall = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FED]])
    assert i32(body_fall, 32) == 30022 and u32(body_fall, 0xF0) == 0x91F3F90C and body_fall[2] == 0x14
    body_fall[0] |= 0x10
    seen_ev = []
    for off, e, lo, hi in list(sec1_slots(body_fall)):
        seen_ev.append(e)
        if e in (0x2728, 0xAC, 0x4C):
            struct.pack_into("<hh", body_fall, off + 2, 45, -1)
        elif e == 0x28:
            assert (lo, hi) == (40, -1)
            struct.pack_into("<H", body_fall, off, sec5_0x28_zero)
    assert seen_ev == [0x2728, 0xAC, 0x4C, 0x27, 0x28, 0x1A0]
    assert u16(body_fall, 100) == 0xFFFF
    struct.pack_into("<Hhh", body_fall, 100, 0x2758, 0, -1)

    r_fall_end = rb.clone(tpl.wf.sec3_records[tpl.ri_fed_end], dst=CODE332_PRONE, fmin=65, fmax=32767)
    r_fall_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fed_end], dst=CODE332_PRONE, fmin=89, fmax=32767, b24=0x00FF)
    r_fall_h2_7e = rb.clone(tpl.raw_hit26, dst=CODE332_H2_ROUTER, fmin=6, fmax=32767, b24=0x00FF, add_conds=((0x7E, True),))
    r_fall_h2_L = rb.clone(tpl.raw_hit26, dst=CODE332_LOWL, fmin=6, fmax=32767, b24=0x00FF, add_conds=((0x0F, True),))
    r_fall_h2_R = rb.clone(tpl.raw_hit26, dst=CODE332_LOWR, fmin=6, fmax=32767, b24=0x00FF)

    ls_fall = []
    for ri in tpl.wf.states[tpl.cmap[0x0FED]].lists[1]:
        if ri == tpl.ri_fed_end:
            ls_fall.append(r_fall_end)
        elif ri == tpl.ri_4590:
            continue
        elif ri == tpl.ri_hit26:
            ls_fall.extend(tpl.fa0_special_prefix)
            ls_fall.extend([r_fall_h2_7e, r_fall_h2_L, r_fall_h2_R, r_26_neg95])
        else:
            ls_fall.append(ri)
    ls_fall.append(r_fall_fb)
    append_state(CODE332_FALL, body_fall, ls_fall)

    # State 0x5361: prone (M30210, cloned from C0FE5)
    body_prone = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FE5]])
    assert i32(body_prone, 32) == 30210 and u32(body_prone, 0xF0) == 0x3870862D
    body_prone[0] |= 0x10
    assert any(e == 0xF3 and ev_ki_mode(ed, tpl.sec5_global, e) == (200, 0) for _, e, _, _ in sec1_slots(body_prone))

    r_prone_loop = rb.clone(tpl.wf.sec3_records[tpl.ri_fe5_loop], dst=CODE332_PRONE)
    r_prone_h2_L = rb.clone(tpl.raw_hit26, dst=CODE332_LOWL, b24=0x00FF, add_conds=((0x95, True), (0x0F, True)))
    r_prone_h2_R = rb.clone(tpl.raw_hit26, dst=CODE332_LOWR, b24=0x00FF, add_conds=((0x95, True),))
    r_prone_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fe5_end], dst=0x0FE7, fmin=100, fmax=32767, b24=0x00FF)

    ls_prone = []
    for ri in tpl.wf.states[tpl.cmap[0x0FE5]].lists[1]:
        if ri == tpl.ri_fe5_loop:
            ls_prone.append(r_prone_loop)
        elif ri == tpl.ri_hit26:
            ls_prone.extend(tpl.fa0_special_prefix)
            ls_prone.extend([r_prone_h2_L, r_prone_h2_R, r_26_neg95])
        else:
            ls_prone.append(ri)
    ls_prone.append(r_prone_fb)
    append_state(CODE332_PRONE, body_prone, ls_prone)

    # State 0x5362: lowR (M30211, cloned from C0FE8)
    body_lowR = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FE8]])
    assert i32(body_lowR, 32) == 30211 and u32(body_lowR, 0xF0) == 0xF2E626AE
    body_lowR[0] |= 0x10
    seen_2758 = seen_f3 = 0
    for off, e, lo, hi in list(sec1_slots(body_lowR)):
        if e == 0x2758:
            assert (lo, hi) == (0, 24)
            struct.pack_into("<hh", body_lowR, off + 2, 0, -1)
            seen_2758 += 1
        elif e == 0xF3:
            assert (lo, hi) == (25, -1)
            struct.pack_into("<Hhh", body_lowR, off, 0x2758, 0, -1)
            seen_f3 += 1
    assert seen_2758 == 1 and seen_f3 == 1

    d2_map_R = dict(zip(tpl.fe8_d2_rules, (CODE332_FA4, CODE332_FA4, CODE332_FA2, CODE332_FA3)))
    r_lowR_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fe8_end], dst=0x0FE7, fmin=100, fmax=32767, b24=0x00FF)
    ls_lowR = []
    for ri in tpl.wf.states[tpl.cmap[0x0FE8]].lists[1]:
        if ri in tpl.ri_fe8_to_fe5:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], dst=CODE332_PRONE))
        elif ri in tpl.ri_fe8_plus20_fa0:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], add_conds=((0x7E, False),)))
        elif ri in tpl.ri_fe8_self:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], dst=CODE332_LOWR))
        elif ri == tpl.ri_fe8_to_fe9:
            continue
        elif ri in d2_map_R:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], dst=d2_map_R[ri], drop_conds=(0x95,)))
            if ri == tpl.fe8_d2_rules[-1]:
                ls_lowR.append(tpl.ri_fe8_to_fe9)
        elif ri == tpl.ri_4590:
            continue
        else:
            ls_lowR.append(ri)
    ls_lowR.append(r_lowR_fb)
    append_state(CODE332_LOWR, body_lowR, ls_lowR)

    # State 0x5363: lowL (M30201, cloned from C0FE2)
    body_lowL = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FE2]])
    assert i32(body_lowL, 32) == 30201 and u32(body_lowL, 0xF0) == 0xECE25B4F
    body_lowL[0] |= 0x10
    seen_2758 = seen_f3 = 0
    for off, e, lo, hi in list(sec1_slots(body_lowL)):
        if e == 0x2758:
            assert (lo, hi) == (0, 24)
            struct.pack_into("<hh", body_lowL, off + 2, 0, -1)
            seen_2758 += 1
        elif e == 0xF3:
            assert (lo, hi) == (25, -1)
            struct.pack_into("<Hhh", body_lowL, off, 0x2758, 0, -1)
            seen_f3 += 1
    assert seen_2758 == 1 and seen_f3 == 1

    d2_map_L = dict(zip(tpl.fe2_d2_rules, (CODE332_FA4, CODE332_FA4, CODE332_FA2, CODE332_FA3)))
    r_lowL_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fe2_end], dst=0x0FE1, fmin=100, fmax=32767, b24=0x00FF)
    ls_lowL = []
    for ri in tpl.wf.states[tpl.cmap[0x0FE2]].lists[1]:
        if ri in tpl.ri_fe2_self:
            ls_lowL.append(rb.clone(tpl.wf.sec3_records[ri], dst=CODE332_LOWL))
        elif ri == tpl.ri_fe2_to_fe3:
            continue
        elif ri in d2_map_L:
            ls_lowL.append(rb.clone(tpl.wf.sec3_records[ri], dst=d2_map_L[ri], drop_conds=(0x95,)))
            if ri == tpl.fe2_d2_rules[-1]:
                ls_lowL.append(tpl.ri_fe2_to_fe3)
        elif ri == tpl.ri_4590:
            continue
        else:
            ls_lowL.append(ri)
    ls_lowL.append(r_lowL_fb)
    append_state(CODE332_LOWL, body_lowL, ls_lowL)

    # State 0x5364: h2_router (mot=-1)
    body_h2 = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FA0]])
    assert i32(body_h2, 32) == -1 and u32(body_h2, 0xF0) == 0
    r_h2_L = rb.clone(tpl.raw_hit26, dst=CODE332_LOWL, b24=0x00FF, add_conds=((0x0F, True),))
    r_h2_R = rb.clone(tpl.raw_hit26, dst=CODE332_LOWR, b24=0x00FF)
    append_state(CODE332_H2_ROUTER, body_h2, [r_h2_L, r_h2_R])

    # State 0x5365: h1_gate (mot=-1)
    body_h1 = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FA0]])
    assert i32(body_h1, 32) == -1 and u32(body_h1, 0xF0) == 0
    append_state(CODE332_H1_GATE, body_h1, orig_fa0_list1[: tpl.pos_fa6] + [r_h1_fall])

    assert set(added_codes) == CODES_332_NEW and len(added_codes) == 38
    assert sec5_record(ed, 0xF3) == sec5_record(van, 0xF3)

    new_bytes = as_bytes(ed)
    again = WeaponActionFile(new_bytes)
    assert as_bytes(again) == new_bytes
    assert again.sec1_records[:n_van_s1] == van.sec1_records
    assert again.raw_sections[5].startswith(van.raw_sections[5])
    assert all(again.raw_sections[j] == van.raw_sections[j] for j in range(16) if j not in (0, 1, 3, 5))

    meta = {
        "v301_index": COMMON_HUMAN_IDX_V301,
        "v202_index": 302,
        "role": "universal_332_green_ki_human_layer",
        "modified": True,
        "code_range": "0x5340..0x5365",
        "states_added": len(added_codes),
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 1,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in again.states),
        "fa0_pos_fa6": tpl.pos_fa6,
        "fa0_special_prefix_len": len(tpl.fa0_special_prefix),
    }
    return new_bytes, meta


# ---------------------------------------------------------------------------
# 2. Shifted ACT32 tables (32 tables: 28 direct + 4 indirect EXTRA bosses)
# ---------------------------------------------------------------------------
def _find_active_fa0_rules(wf: WeaponActionFile, code: int) -> list[int]:
    si = state_index_map(wf)[code]
    return [
        ri for ri in wf.states[si].lists[1]
        if rule_dst(wf.sec3_records[ri]) == 0x0FA0 and wf.sec3_records[ri][25] == 0
    ]


def _build_act32_table(v301_idx: int, raw_van: bytes, tpl: Common332Templates, *, variant: str = "v5") -> tuple[bytes, dict]:
    v202_idx = ACT35_NEW_TO_OLD[v301_idx]
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    cmap_van = state_index_map(van)
    rb = RuleBuilder(ed)
    n_van_s1 = len(van.sec1_records)
    n_rules_before = len(ed.sec3_records)

    assert LOCAL_ALL_CODES.isdisjoint(cmap_van), (v301_idx, sorted(LOCAL_ALL_CODES & set(cmap_van)))
    assert CODES_332_NEW.isdisjoint(cmap_van), (v301_idx, sorted(CODES_332_NEW & set(cmap_van)))

    direct = v202_idx not in EXTRA_INDIRECT_OLD
    neutral = 0x0BB9 if v202_idx == 124 else 0x0003
    root_return = 0x0BCC if v202_idx == 124 else 0x0473
    has_native_102d = 0x102D in cmap_van
    has_native_fe7 = 0x0FE7 in cmap_van
    has_native_fe1 = 0x0FE1 in cmap_van
    getup_R = 0x0FE7 if has_native_fe7 else LOCAL_GETUP_R
    getup_L = 0x0FE1 if has_native_fe1 else LOCAL_GETUP_L

    sec5_0x28_zero = ensure_sec5_bytes(ed, tpl.sec5_0x28_zero)

    def remap_332_sec5(ev: int) -> int:
        if ev >= 10000:
            return ev
        return ensure_sec5_bytes(ed, sec5_record(tpl.wf, ev))

    def append_state(code: int, body: bytearray, ls1: list[int]) -> int:
        struct.pack_into("<H", body, 12, code)
        idx = len(ed.states)
        ed.states.append(StateSublists(lists=[[], ls1, [], [], [], [], [], []], orig_blen=0))
        ed.sec1_records.append(body)
        return idx

    # Helper to build joined guard list from an anchor rule
    def build_priority_prefix(anchor_raw: bytes) -> list[int]:
        return [rb.add_raw(join_rule_conds(anchor_raw, g, 0x0FA0)) for g in tpl.priority_guard_rules]

    def build_below_h1(anchor_raw: bytes) -> list[int]:
        return [rb.add_raw(join_rule_conds(anchor_raw, g, 0x0FA0)) for g in tpl.below_h1_guard_rules]

    def build_h1_pair(anchor_raw: bytes, dst: int, fmin: int | None = None, fmax: int | None = None) -> list[int]:
        r_noc = join_rule_conds(anchor_raw, tpl.raw_hit26, dst)
        r_noc = add_cond_bytes(r_noc, 0x95, True)
        r_noc = add_cond_bytes(r_noc, 0xCC, False)
        r_cc = join_rule_conds(anchor_raw, tpl.raw_hit26, dst)
        r_cc = add_cond_bytes(r_cc, 0x95, True)
        r_cc = add_cond_bytes(r_cc, 0xCC, True)
        if fmin is not None:
            struct.pack_into("<h", r_noc, 12, fmin)
            struct.pack_into("<h", r_cc, 12, fmin)
        if fmax is not None:
            struct.pack_into("<h", r_noc, 14, fmax)
            struct.pack_into("<h", r_cc, 14, fmax)
        return [rb.add_raw(r_noc), rb.add_raw(r_cc)]

    # --- STEP 1: Hook winded roots (direct vs indirect) and compute H1 lead rules ---
    direct_special_prefix: list[int] = []
    h1_f6_rules: list[int] = []
    h1_pant_rules: list[int] = []
    winded_roots: list[int] = []

    if direct:
        if v202_idx == 315:
            winded_roots = [0x4E60, 0x4E62]
        elif v202_idx == 124:
            winded_roots = [0x0BCC]
        else:
            winded_roots = [0x0473]

        first_anchor = bytes(ed.sec3_records[_find_active_fa0_rules(ed, winded_roots[0])[0]])
        direct_special_prefix = build_priority_prefix(first_anchor)
        below_h1_rules = build_below_h1(first_anchor)
        h1_pant_rules = build_h1_pair(first_anchor, LOCAL_FALL)
        h1_f6_rules = build_h1_pair(first_anchor, LOCAL_FALL, fmin=6, fmax=32767)

        for rc in winded_roots:
            fa0_rs = _find_active_fa0_rules(ed, rc)
            assert len(fa0_rs) == 1, (v301_idx, hex(rc), fa0_rs)
            anc_ri = fa0_rs[0]
            anc_raw = bytes(ed.sec3_records[anc_ri])
            pref = build_priority_prefix(anc_raw)
            h1_p = build_h1_pair(anc_raw, LOCAL_FALL)
            bel = build_below_h1(anc_raw)
            ls = ed.states[state_index_map(ed)[rc]].lists[1]
            pos = ls.index(anc_ri)
            ls[pos:pos] = pref + h1_p + bel
    else:
        # Indirect EXTRA bosses: 19->20, 41->44, 70->75, 78->84
        # Build LOCAL_H1_GATE (0x5325, mot=-1) using bare +26 priority prefix + H1 -> LOCAL_FALL + below-H1 + fallback -> 0x0FA0
        gate_body = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FA6]])
        assert i32(gate_body, 32) == -1 and u32(gate_body, 0xF0) == 0
        gate_pref = build_priority_prefix(tpl.raw_hit26)
        gate_h1 = build_h1_pair(tpl.raw_hit26, LOCAL_FALL)
        gate_below = build_below_h1(tpl.raw_hit26)
        gate_fb = rb.add_raw(tpl.raw_hit26)
        append_state(LOCAL_H1_GATE, gate_body, gate_pref + gate_h1 + gate_below + [gate_fb])

        # Redirect selected native leads -> cloned local root copy (0x5329 / 0x532A / 0x532B)
        if v202_idx == 19:
            lead_states = (0x03F7,)
            clone_roots = [(0x0473, LOCAL_ROOT_0473)]
        elif v202_idx == 41:
            lead_states = (0x03F7,)
            clone_roots = [(0x0473, LOCAL_ROOT_0473)]
        elif v202_idx == 70:
            lead_states = (0x61C4, 0x6211, 0x625D)
            clone_roots = [(0x0473, LOCAL_ROOT_0473)]
        elif v202_idx == 78:
            lead_states = (0x03F7, 0x4EE6)
            clone_roots = [(0x0473, LOCAL_ROOT_0473), (0x4F97, LOCAL_ROOT_4F97), (0x4F98, LOCAL_ROOT_4F98)]
        else:
            raise AssertionError(v202_idx)

        for lc in lead_states:
            ls = ed.states[state_index_map(ed)[lc]].lists[1]
            retargeted = 0
            for pos, ri in enumerate(list(ls)):
                r = ed.sec3_records[ri]
                if rule_dst(r) == 0x0473 and r[25] in (0, 1):
                    # On 41->44, only redirect the non-hit timed exit (not burst-counter +407/+408)
                    if v202_idx == 41 and has_cond(r, 0x26, True):
                        continue
                    ls[pos] = rb.clone(r, dst=LOCAL_ROOT_0473)
                    retargeted += 1
            assert retargeted >= 1, (v301_idx, hex(lc))

        root_remap = dict(clone_roots)
        for src_c, dst_c in clone_roots:
            src_si = state_index_map(ed)[src_c]
            body_c = bytearray(ed.sec1_records[src_si])
            orig_ls = list(ed.states[src_si].lists[1])
            new_ls: list[int] = []
            for ri in orig_ls:
                r = ed.sec3_records[ri]
                d = rule_dst(r)
                if d == 0x0FA0 and r[25] == 0:
                    # Insert H1 -> LOCAL_H1_GATE right before hit anchor
                    pair_p = build_h1_pair(bytes(r), LOCAL_H1_GATE)
                    new_ls.extend(pair_p)
                    for x in pair_p:
                        if x not in h1_pant_rules:
                            h1_pant_rules.append(x)
                    pair_f6 = build_h1_pair(bytes(r), LOCAL_H1_GATE, fmin=6, fmax=32767)
                    for x in pair_f6:
                        if x not in h1_f6_rules:
                            h1_f6_rules.append(x)
                if d in root_remap and (v202_idx == 78 and src_c == 0x0473 or v202_idx == 70 and d == 0x0473):
                    new_ls.append(rb.clone(r, dst=root_remap[d]))
                else:
                    new_ls.append(ri)
            append_state(dst_c, body_c, new_ls)
        winded_roots = [LOCAL_ROOT_4F97, LOCAL_ROOT_4F98] if v202_idx == 78 else [LOCAL_ROOT_0473]

        # On 41->44 Honda Tadakatsu, add Decision-2 (+15 +26 +95 (-CC/+CC) -> LOCAL_H1_GATE)
        if v202_idx == 41:
            anc_41 = bytes(ed.sec3_records[_find_active_fa0_rules(ed, 0x0473)[0]])
            r_base_15 = bytearray(anc_41)
            struct.pack_into("<5H", r_base_15, 32, 0x15, 0x26, 0xFFFF, 0xFFFF, 0xFFFF)
            r_base_15[42] = 0
            r_base_15[96:116] = bytes(20)
            d2_pant = build_h1_pair(bytes(r_base_15), LOCAL_H1_GATE)
            d2_f6 = build_h1_pair(bytes(r_base_15), LOCAL_H1_GATE, fmin=6, fmax=32767)
            h1_pant_rules.extend(d2_pant)
            h1_f6_rules.extend(d2_f6)
            # Also add Decision-2 right after existing H1 pair on LOCAL_ROOT_0473
            ls_r = ed.states[state_index_map(ed)[LOCAL_ROOT_0473]].lists[1]
            fa0_first = min(i for i, ri in enumerate(ls_r) if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0)
            ls_r[fa0_first:fa0_first] = d2_pant

    # --- STEP 2: Hook C102D (clone from [332] if absent, else patch native C102D / 315 pair) ---
    if not has_native_102d:
        body102d = bytearray(tpl.wf.sec1_records[tpl.cmap[0x102D]])
        assert i32(body102d, 32) == 30350 and u32(body102d, 0xF0) == 0x6135806A
        body102d[0] |= 0x10
        for off, e, lo, hi in list(sec1_slots(body102d)):
            if e < 10000:
                struct.pack_into("<H", body102d, off, remap_332_sec5(e))
        ls_102d: list[int] = []
        found_hit = False
        for ri in tpl.wf.states[tpl.cmap[0x102D]].lists[1]:
            if ri == tpl.ri_hit26:
                found_hit = True
                if direct:
                    ls_102d.extend(direct_special_prefix)
                ls_102d.extend(h1_f6_rules)
                if direct:
                    # Place -95-guarded +3FC and +31A below H1 so f<6 +95 holds H0 grace cleanly
                    for g in tpl.below_h1_guard_rules[:2]:
                        ls_102d.append(rb.clone(join_rule_conds(first_anchor, g, 0x0FA0), add_conds=((0x95, False),)))
                ls_102d.append(rb.clone(tpl.wf.sec3_records[ri], add_conds=((0x95, False),)))
            else:
                r_raw = bytearray(tpl.wf.sec3_records[ri])
                if v202_idx == 124:
                    if rule_dst(r_raw) == 0x0473:
                        struct.pack_into("<H", r_raw, 0, 0x0BCC)
                    elif rule_dst(r_raw) == 0x0003 and r_raw[25] == 1:
                        struct.pack_into("<H", r_raw, 0, 0x0BB9)
                ls_102d.append(rb.add_raw(r_raw))
        assert found_hit
        append_state(0x102D, body102d, ls_102d)
    else:
        target_102d = [0x4E5E, 0x4E5F] if v202_idx == 315 else [0x102D]
        for sc in target_102d:
            ls = ed.states[state_index_map(ed)[sc]].lists[1]
            fa0_pos = [i for i, ri in enumerate(ls) if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0]
            assert fa0_pos, (v301_idx, hex(sc))
            # Guard trailing active -> 0x0FA0 rules with -95 so f<6 +95 never leaks to [332] C0FA0
            for idx_fa0 in fa0_pos:
                if not has_cond(ed.sec3_records[ls[idx_fa0]], 0x95):
                    ls[idx_fa0] = rb.clone(ed.sec3_records[ls[idx_fa0]], add_conds=((0x95, False),))
            ins = fa0_pos[0]
            if direct:
                extra_3fc_31a = [
                    rb.clone(join_rule_conds(first_anchor, g, 0x0FA0), add_conds=((0x95, False),))
                    for g in tpl.below_h1_guard_rules[:2]
                ]
                ls[ins:ins] = list(direct_special_prefix) + list(h1_f6_rules) + extra_3fc_31a
            else:
                ls[ins:ins] = list(h1_f6_rules)

    # --- STEP 3: Append LOCAL_GETUP_R (0x5326) & LOCAL_GETUP_L (0x5327) when not native ---
    for has_nat, src_c, dst_c in ((has_native_fe7, 0x0FE7, LOCAL_GETUP_R), (has_native_fe1, 0x0FE1, LOCAL_GETUP_L)):
        if has_nat:
            continue
        body_gu = bytearray(tpl.wf.sec1_records[tpl.cmap[src_c]])
        body_gu[0] |= 0x10
        for off, e, lo, hi in list(sec1_slots(body_gu)):
            if e < 10000:
                struct.pack_into("<H", body_gu, off, remap_332_sec5(e))
        ls_gu = []
        for ri in tpl.wf.states[tpl.cmap[src_c]].lists[1]:
            r_raw = bytearray(tpl.wf.sec3_records[ri])
            if v202_idx == 124 and rule_dst(r_raw) == 0x0003 and r_raw[25] == 1 and not rule_terms(r_raw):
                struct.pack_into("<H", r_raw, 0, neutral)
            ls_gu.append(rb.add_raw(r_raw))
        append_state(dst_c, body_gu, ls_gu)

    # --- STEP 4: Append LOCAL_H2_ROUTER (0x5324, mot=-1, cloned from [332] C0FA5) ---
    body_h2 = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FA5]])
    assert i32(body_h2, 32) == -1 and u32(body_h2, 0xF0) == 0
    ls_h2 = []
    for ri in tpl.wf.states[tpl.cmap[0x0FA5]].lists[1]:
        r_raw = bytearray(tpl.wf.sec3_records[ri])
        dst = rule_dst(r_raw)
        if dst in (0x0FE2, 0x0FE3) and has_cond(r_raw, 0x0F, True):
            struct.pack_into("<H", r_raw, 0, LOCAL_LOWL)
        elif dst in (0x0FE8, 0x0FE9) and has_cond(r_raw, 0x10, True):
            struct.pack_into("<H", r_raw, 0, LOCAL_LOWR)
        ls_h2.append(rb.add_raw(r_raw))
    append_state(LOCAL_H2_ROUTER, body_h2, ls_h2)

    # --- STEP 5: Append LOCAL_FALL (0x5320, M30022 slow knockdown, ki-regen paused, H2-during-fall) ---
    body_fall = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FED]])
    assert i32(body_fall, 32) == 30022 and u32(body_fall, 0xF0) == 0x91F3F90C and body_fall[2] == 0x14
    body_fall[0] |= 0x10
    seen_fall_ev = []
    for off, e, lo, hi in list(sec1_slots(body_fall)):
        seen_fall_ev.append(e)
        if e == 0x2728:
            struct.pack_into("<hh", body_fall, off + 2, 45, -1)
        elif e in (0xAC, 0x4C):
            struct.pack_into("<Hhh", body_fall, off, remap_332_sec5(e), 45, -1)
        elif e == 0x28:
            assert (lo, hi) == (40, -1)
            struct.pack_into("<H", body_fall, off, sec5_0x28_zero)
        elif e < 10000:
            struct.pack_into("<H", body_fall, off, remap_332_sec5(e))
    assert seen_fall_ev == [0x2728, 0xAC, 0x4C, 0x27, 0x28, 0x1A0]
    assert u16(body_fall, 100) == 0xFFFF
    struct.pack_into("<Hhh", body_fall, 100, 0x2758, 0, -1)

    r_fall_end = rb.clone(tpl.wf.sec3_records[tpl.ri_fed_end], dst=LOCAL_PRONE, fmin=65, fmax=32767)
    r_fall_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fed_end], dst=LOCAL_PRONE, fmin=89, fmax=32767, b24=0x00FF)
    fall_pref: list[int] = []
    for g in tpl.priority_guard_rules:
        if rule_dst(g) == 0x0FA5 and rule_terms(g) == frozenset({((0x26, 0), True), ((0x7E, 0), True)}):
            fall_pref.append(rb.clone(tpl.raw_hit26, dst=LOCAL_H2_ROUTER, fmin=6, fmax=32767, b24=0x00FF, add_conds=((0x7E, True),)))
        else:
            fall_pref.append(rb.add_raw(join_rule_conds(tpl.raw_hit26, g, 0x0FA0)))
    h2_fall_L = rb.clone(tpl.raw_hit26, dst=LOCAL_LOWL, fmin=6, fmax=32767, b24=0x00FF, add_conds=((0x0F, True),))
    h2_fall_R = rb.clone(tpl.raw_hit26, dst=LOCAL_LOWR, fmin=6, fmax=32767, b24=0x00FF)
    fall_neg95_tail = [
        rb.clone(join_rule_conds(tpl.raw_hit26, g, 0x0FA0), add_conds=((0x95, False),))
        for g in tpl.below_h1_guard_rules
    ] + [rb.clone(tpl.raw_hit26_80, dst=0x0FA0, add_conds=((0x95, False),))]

    ls_fall = []
    for ri in tpl.wf.states[tpl.cmap[0x0FED]].lists[1]:
        if ri == tpl.ri_fed_end:
            ls_fall.append(r_fall_end)
        elif ri == tpl.ri_4590:
            continue
        elif ri == tpl.ri_hit26:
            ls_fall.extend(fall_pref)
            ls_fall.extend([h2_fall_L, h2_fall_R])
            ls_fall.extend(fall_neg95_tail)
        else:
            ls_fall.append(rb.add_raw(tpl.wf.sec3_records[ri]))
    ls_fall.append(r_fall_fb)
    append_state(LOCAL_FALL, body_fall, ls_fall)

    # --- STEP 6: Append LOCAL_PRONE (0x5321, M30210 109f, 200% ki regen, f=100 getup, H2 +95 -> lowL/lowR) ---
    body_prone = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FE5]])
    assert i32(body_prone, 32) == 30210 and u32(body_prone, 0xF0) == 0x3870862D
    body_prone[0] |= 0x10
    for off, e, lo, hi in list(sec1_slots(body_prone)):
        if e < 10000:
            struct.pack_into("<H", body_prone, off, remap_332_sec5(e))
    assert any(ev_ki_mode(ed, tpl.sec5_global, e) == (200, 0) for _, e, _, _ in sec1_slots(body_prone))

    r_prone_loop = rb.clone(tpl.wf.sec3_records[tpl.ri_fe5_loop], dst=LOCAL_PRONE)
    r_prone_end = rb.clone(tpl.wf.sec3_records[tpl.ri_fe5_end], dst=getup_R)
    r_prone_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fe5_end], dst=getup_R, fmin=100, fmax=32767, b24=0x00FF)

    prone_pref: list[int] = []
    for g in tpl.priority_guard_rules:
        if rule_dst(g) == 0x0FA5 and rule_terms(g) == frozenset({((0x26, 0), True), ((0x7E, 0), True)}):
            prone_pref.append(rb.add_raw(join_rule_conds(tpl.raw_hit26, g, LOCAL_H2_ROUTER)))
        else:
            prone_pref.append(rb.add_raw(join_rule_conds(tpl.raw_hit26, g, 0x0FA0)))
    r_prone_80 = rb.clone(tpl.raw_hit26_80, dst=0x0FA0)
    r_prone_h2_L = rb.clone(tpl.raw_hit26, dst=LOCAL_LOWL, b24=0x00FF, add_conds=((0x95, True), (0x0F, True)))
    r_prone_h2_R = rb.clone(tpl.raw_hit26, dst=LOCAL_LOWR, b24=0x00FF, add_conds=((0x95, True),))
    prone_below = [
        rb.clone(join_rule_conds(tpl.raw_hit26, g, 0x0FA0), add_conds=((0x95, False),))
        for g in tpl.below_h1_guard_rules
    ]
    r_prone_neg95 = rb.clone(tpl.raw_hit26, dst=0x0FA0, add_conds=((0x95, False),))

    ls_prone = []
    for ri in tpl.wf.states[tpl.cmap[0x0FE5]].lists[1]:
        if ri == tpl.ri_fe5_loop:
            ls_prone.append(r_prone_loop)
        elif ri == tpl.ri_fe5_end:
            ls_prone.append(r_prone_end)
        elif ri == tpl.ri_hit26:
            ls_prone.extend(prone_pref)
            ls_prone.append(r_prone_80)
            ls_prone.extend([r_prone_h2_L, r_prone_h2_R])
            ls_prone.extend(prone_below)
            ls_prone.append(r_prone_neg95)
        else:
            ls_prone.append(rb.add_raw(tpl.wf.sec3_records[ri]))
    ls_prone.append(r_prone_fb)
    append_state(LOCAL_PRONE, body_prone, ls_prone)

    # --- STEP 7: Append LOCAL_LOWR (0x5322, M30211) & LOCAL_LOWL (0x5323, M30201), ki-regen paused, unlocked H3 ---
    d2_map_R = dict(zip(tpl.fe8_d2_rules, (LOCAL_FA4, LOCAL_FA4, LOCAL_FA2, LOCAL_FA3)))
    body_lowR = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FE8]])
    assert i32(body_lowR, 32) == 30211 and u32(body_lowR, 0xF0) == 0xF2E626AE
    body_lowR[0] |= 0x10
    seen_2758 = seen_f3 = 0
    for off, e, lo, hi in list(sec1_slots(body_lowR)):
        if e == 0x2758:
            assert (lo, hi) == (0, 24)
            struct.pack_into("<hh", body_lowR, off + 2, 0, -1)
            seen_2758 += 1
        elif e == 0xF3:
            assert (lo, hi) == (25, -1)
            struct.pack_into("<Hhh", body_lowR, off, 0x2758, 0, -1)
            seen_f3 += 1
        elif e < 10000:
            struct.pack_into("<H", body_lowR, off, remap_332_sec5(e))
    assert seen_2758 == 1 and seen_f3 == 1

    r_lowR_end = rb.clone(tpl.wf.sec3_records[tpl.ri_fe8_end], dst=getup_R)
    r_lowR_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fe8_end], dst=getup_R, fmin=100, fmax=32767, b24=0x00FF)
    ls_lowR = []
    for ri in tpl.wf.states[tpl.cmap[0x0FE8]].lists[1]:
        if ri in tpl.ri_fe8_to_fe5:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], dst=LOCAL_PRONE))
        elif ri == tpl.ri_fe8_end:
            ls_lowR.append(r_lowR_end)
        elif ri in tpl.ri_fe8_plus20_fa0:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], add_conds=((0x7E, False),)))
        elif ri in tpl.ri_fe8_self:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], dst=LOCAL_LOWR))
        elif ri == tpl.ri_fe8_to_fe9:
            continue
        elif ri in d2_map_R:
            ls_lowR.append(rb.clone(tpl.wf.sec3_records[ri], dst=d2_map_R[ri], drop_conds=(0x95,)))
            if ri == tpl.fe8_d2_rules[-1]:
                ls_lowR.append(rb.add_raw(tpl.wf.sec3_records[tpl.ri_fe8_to_fe9]))
        elif ri == tpl.ri_4590:
            continue
        else:
            r_raw = bytearray(tpl.wf.sec3_records[ri])
            if rule_dst(r_raw) in (0x0FA2, 0x0FA3, 0x0FA4):
                struct.pack_into("<H", r_raw, 0, {0x0FA2: LOCAL_FA2, 0x0FA3: LOCAL_FA3, 0x0FA4: LOCAL_FA4}[rule_dst(r_raw)])
            ls_lowR.append(rb.add_raw(r_raw))
    ls_lowR.append(r_lowR_fb)
    append_state(LOCAL_LOWR, body_lowR, ls_lowR)

    d2_map_L = dict(zip(tpl.fe2_d2_rules, (LOCAL_FA4, LOCAL_FA4, LOCAL_FA2, LOCAL_FA3)))
    body_lowL = bytearray(tpl.wf.sec1_records[tpl.cmap[0x0FE2]])
    assert i32(body_lowL, 32) == 30201 and u32(body_lowL, 0xF0) == 0xECE25B4F
    body_lowL[0] |= 0x10
    seen_2758 = seen_f3 = 0
    for off, e, lo, hi in list(sec1_slots(body_lowL)):
        if e == 0x2758:
            assert (lo, hi) == (0, 24)
            struct.pack_into("<hh", body_lowL, off + 2, 0, -1)
            seen_2758 += 1
        elif e == 0xF3:
            assert (lo, hi) == (25, -1)
            struct.pack_into("<Hhh", body_lowL, off, 0x2758, 0, -1)
            seen_f3 += 1
        elif e < 10000:
            struct.pack_into("<H", body_lowL, off, remap_332_sec5(e))
    assert seen_2758 == 1 and seen_f3 == 1

    r_lowL_end = rb.clone(tpl.wf.sec3_records[tpl.ri_fe2_end], dst=getup_L)
    r_lowL_fb = rb.clone(tpl.wf.sec3_records[tpl.ri_fe2_end], dst=getup_L, fmin=100, fmax=32767, b24=0x00FF)
    ls_lowL = []
    for ri in tpl.wf.states[tpl.cmap[0x0FE2]].lists[1]:
        if ri == tpl.ri_fe2_end:
            ls_lowL.append(r_lowL_end)
        elif ri in tpl.ri_fe2_self:
            ls_lowL.append(rb.clone(tpl.wf.sec3_records[ri], dst=LOCAL_LOWL))
        elif ri == tpl.ri_fe2_to_fe3:
            continue
        elif ri in d2_map_L:
            ls_lowL.append(rb.clone(tpl.wf.sec3_records[ri], dst=d2_map_L[ri], drop_conds=(0x95,)))
            if ri == tpl.fe2_d2_rules[-1]:
                ls_lowL.append(rb.add_raw(tpl.wf.sec3_records[tpl.ri_fe2_to_fe3]))
        elif ri == tpl.ri_4590:
            continue
        else:
            r_raw = bytearray(tpl.wf.sec3_records[ri])
            if rule_dst(r_raw) in (0x0FA2, 0x0FA3, 0x0FA4):
                struct.pack_into("<H", r_raw, 0, {0x0FA2: LOCAL_FA2, 0x0FA3: LOCAL_FA3, 0x0FA4: LOCAL_FA4}[rule_dst(r_raw)])
            ls_lowL.append(rb.add_raw(r_raw))
    ls_lowL.append(r_lowL_fb)
    append_state(LOCAL_LOWL, body_lowL, ls_lowL)

    # --- STEP 8: Append localized pull-up routers (0x5300..0x5302) & 29 standing staggers (0x5303..0x531F) ---
    for src_rc, dst_rc in ((0x0FA2, LOCAL_FA2), (0x0FA3, LOCAL_FA3), (0x0FA4, LOCAL_FA4)):
        body = bytearray(tpl.wf.sec1_records[tpl.cmap[src_rc]])
        assert i32(body, 32) == -1 and u32(body, 0xF0) == 0
        ls_rc = []
        for ri in tpl.wf.states[tpl.cmap[src_rc]].lists[1]:
            dst = rule_dst(tpl.wf.sec3_records[ri])
            if dst == 0x8D5C:
                new_dst = LOCAL_FALL
            elif dst in LOCAL_MAP_8D:
                new_dst = LOCAL_MAP_8D[dst]
            else:
                assert dst in (0x0FC3, 0x102D, 0x0FFA, 0x0FF8), (v301_idx, hex(src_rc), ri, hex(dst))
                new_dst = dst
            ls_rc.append(rb.clone(tpl.wf.sec3_records[ri], dst=new_dst))
        append_state(dst_rc, body, ls_rc)

    r_pull_neg95 = rb.clone(tpl.raw_hit26, dst=0x0FA0, add_conds=((0x95, False),))
    for src_code in PULL_8D_SRC:
        local_code = LOCAL_MAP_8D[src_code]
        body = bytearray(tpl.wf.sec1_records[tpl.cmap[src_code]])
        assert (body[0] & 0x30) == 0 and body[2] == 0x04
        body[0] |= 0x10
        seen_2758 = seen_28 = 0
        for off, e, lo, hi in list(sec1_slots(body)):
            if e == 0x2758:
                struct.pack_into("<hh", body, off + 2, 0, -1)
                seen_2758 += 1
            elif e == 0x28:
                struct.pack_into("<H", body, off, sec5_0x28_zero)
                seen_28 += 1
            elif e < 10000:
                struct.pack_into("<H", body, off, remap_332_sec5(e))
        assert seen_2758 == 1 and seen_28 == 1

        ls_st = []
        found_hit = found_4590 = False
        gc39_cnt = 0
        for ri in tpl.wf.states[tpl.cmap[src_code]].lists[1]:
            if ri == tpl.ri_4590:
                found_4590 = True
                ls_st.append(rb.clone(tpl.wf.sec3_records[ri], dst=root_return))
            elif ri in tpl.gc39_rules:
                gc39_cnt += 1
                ls_st.append(rb.clone(tpl.wf.sec3_records[ri], add_conds=((0x95, False),)))
            elif ri == tpl.ri_8db5_fa2:
                assert src_code == 0x8DB5
                ls_st.append(rb.clone(tpl.wf.sec3_records[ri], dst=LOCAL_FA2, add_conds=((0x95, False),)))
            elif ri == tpl.ri_hit26:
                found_hit = True
                if direct:
                    ls_st.extend(direct_special_prefix)
                ls_st.extend(h1_f6_rules)
                ls_st.append(r_pull_neg95)
            else:
                r_raw = bytearray(tpl.wf.sec3_records[ri])
                assert not has_cond(r_raw, 0x26, True)
                if v202_idx == 124:
                    if rule_dst(r_raw) == 0x0473:
                        struct.pack_into("<H", r_raw, 0, root_return)
                    elif rule_dst(r_raw) == 0x0003 and r_raw[25] in (0, 1) and not rule_terms(r_raw):
                        struct.pack_into("<H", r_raw, 0, neutral)
                ls_st.append(rb.add_raw(r_raw))
        assert found_hit and found_4590 and gc39_cnt == 10
        append_state(local_code, body, ls_st)

    # --- STEP 9: Apply Boss v3/v4/v5 fixes on the 9 ACT32 Story Human Bosses ---
    boss_notes: dict = {}
    if v202_idx in (19, 41, 70, 72, 78, 97, 198, 232, 315):
        boss_notes = _apply_act32_boss_fixes(
            v202_idx, ed, rb, tpl.sec5_global, h1_pant_rules, h1_f6_rules, variant=variant
        )

    # Final canonical re-encode & sanity checks
    new_bytes = as_bytes(ed)
    again = WeaponActionFile(new_bytes)
    assert as_bytes(again) == new_bytes
    assert again.raw_sections[5].startswith(van.raw_sections[5])
    assert all(again.raw_sections[j] == van.raw_sections[j] for j in range(16) if j not in (0, 1, 3, 5))

    meta = {
        "v301_index": v301_idx,
        "v202_index": v202_idx,
        "role": "act32_story_boss" if v202_idx in STORY_BOSSES_OLD else "act32_human_npc",
        "modified": True,
        "direct": direct,
        "has_native_102d": has_native_102d,
        "winded_roots": [f"0x{c:04X}" for c in winded_roots],
        "getup_R": f"0x{getup_R:04X}",
        "getup_L": f"0x{getup_L:04X}",
        "neutral": f"0x{neutral:04X}",
        "states_added": len(again.sec1_records) - n_van_s1,
        "sec3_rules_added": len(again.sec3_records) - n_rules_before,
        "sec5_added": (len(again.raw_sections[5]) - len(van.raw_sections[5])) // 208,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in again.states),
        "boss_fixes": boss_notes,
    }
    return new_bytes, meta


def _insert_before_first_fa0(
    ed: WeaponActionFile,
    rb: RuleBuilder,
    code: int,
    rules: list[int],
    *,
    guard_fa0_neg95: bool = False,
) -> None:
    ls = ed.states[state_index_map(ed)[code]].lists[1]
    fa0_pos = [i for i, ri in enumerate(ls) if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0]
    assert fa0_pos, hex(code)
    if guard_fa0_neg95:
        for idx_fa0 in fa0_pos:
            if not has_cond(ed.sec3_records[ls[idx_fa0]], 0x95):
                ls[idx_fa0] = rb.clone(ed.sec3_records[ls[idx_fa0]], add_conds=((0x95, False),))
    ls[fa0_pos[0] : fa0_pos[0]] = list(rules)


def _guard_matching_rule_neg95(ed: WeaponActionFile, rb: RuleBuilder, code: int, pred) -> int:
    ls = ed.states[state_index_map(ed)[code]].lists[1]
    count = 0
    for i, ri in enumerate(list(ls)):
        r = ed.sec3_records[ri]
        if pred(r) and not has_cond(r, 0x95):
            ls[i] = rb.clone(r, add_conds=((0x95, False),))
            count += 1
    assert count >= 1, f"No matching rule to guard -95 on C{code:04X}"
    return count


def _find_clean_exit_template(ed: WeaponActionFile, code: int, pred) -> int:
    ls = ed.states[state_index_map(ed)[code]].lists[1]
    cands = [ri for ri in ls if pred(ed.sec3_records[ri])]
    assert len(cands) == 1, (hex(code), cands)
    return cands[0]


def _apply_act32_boss_fixes(
    v202_idx: int,
    ed: WeaponActionFile,
    rb: RuleBuilder,
    sec5_global: bytes,
    h1_pant: list[int],
    h1_f6: list[int],
    *,
    variant: str = "v5",
) -> dict:
    capped: list[str] = []
    cleared: list[str] = []
    ea7_cleared: list[str] = []
    ea5_cleared: list[str] = []
    standing_conv: list[str] = []

    if v202_idx == 19:  # Takasugi Shinsaku (20)
        for sc in (0x102D, 0x03F7):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        for sc in (0x0473, LOCAL_ROOT_0473):
            clear_b7_5(ed, sec5_global, sc)
            cleared.append(f"0x{sc:04X}")
        _insert_before_first_fa0(ed, rb, 0x0473, h1_pant)
        _insert_before_first_fa0(ed, rb, 0x03F7, h1_f6, guard_fa0_neg95=True)

    elif v202_idx == 41:  # Honda Tadakatsu (44)
        for sc in (0x102D, 0x4E86, 0x03F7):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        for sc in (0x0473, LOCAL_ROOT_0473):
            clear_b7_5(ed, sec5_global, sc)
            cleared.append(f"0x{sc:04X}")
        clear_ea7(ed, 0x102D)
        ea7_cleared.append("0x102D")

        pred_4e84 = lambda r: rule_dst(r) == 0x4E84 and has_cond(r, 0x15, True) and has_cond(r, 0x26, True)
        for sc in (LOCAL_ROOT_0473, 0x102D, 0x0473, 0x03F7, 0x4E86, 0x2810):
            _guard_matching_rule_neg95(ed, rb, sc, pred_4e84)
        _insert_before_first_fa0(ed, rb, 0x0473, h1_pant)
        for sc in (0x03F7, 0x4E86, 0x2810):
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

    elif v202_idx == 70:  # Kajiwara Kagetoki (75)
        _insert_before_first_fa0(ed, rb, 0x0473, h1_pant)
        for sc in (0x61C4, 0x6211, 0x625D):
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

    elif v202_idx == 72:  # Okita Soji (77)
        for sc in (0x102D, 0x03F7, 0x4E80):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        clear_b7_5(ed, sec5_global, 0x0473)
        cleared.append("0x0473")

        pred_102d = lambda r: rule_dst(r) == 0x102D and has_cond(r, 0x15, True) and has_cond(r, 0x26, True) and has_cond(r, 0x81, True)
        pred_4e7e = lambda r: rule_dst(r) == 0x4E7E and has_cond(r, 0x15, True) and has_cond(r, 0x26, True)
        for sc in (0x102D, 0x0473, 0x03F7, 0x4E80):
            _guard_matching_rule_neg95(ed, rb, sc, pred_102d)
            _guard_matching_rule_neg95(ed, rb, sc, pred_4e7e)
        for sc in (0x03F7, 0x4E80):
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

        if variant == "v5":
            # Standing winded/panting conversion (mot=30100/30101 -> mot=30350/4)
            for sc in (0x102D, 0x4E80):
                convert_to_standing_102d(ed, sc)
                standing_conv.append(f"0x{sc:04X}->30350")
            convert_to_standing_0473(ed, 0x0473)
            standing_conv.append("0x0473->4")

            r_end_0473 = _find_clean_exit_template(ed, 0x102D, lambda r: rule_dst(r) == 0x0473 and r[25] == 1 and has_cond(r, 0xDA, True))
            r_old_4e36 = _find_clean_exit_template(ed, 0x0473, lambda r: rule_dst(r) == 0x4E36 and r[25] == 1)
            r_end_idle = rb.clone(ed.sec3_records[r_end_0473], dst=0x0003, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, False)])
            r_pant_idle = rb.clone(ed.sec3_records[r_old_4e36], dst=0x0003, fmin=-32768, fmax=32767, r25=0, set_conds=[(0x95, False)])
            r_pant_loop = rb.clone(ed.sec3_records[r_old_4e36], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0x95, True)])

            ls1 = ed.states[state_index_map(ed)[0x102D]].lists[1]
            p = ls1.index(r_end_0473)
            ls1[p + 1 : p + 1] = [r_end_idle]

            ls_b = ed.states[state_index_map(ed)[0x4E80]].lists[1]
            p_b = next(i for i, ri in enumerate(ls_b) if rule_dst(ed.sec3_records[ri]) == 0x0FEB)
            ls_b[p_b + 1 : p_b + 1] = [r_end_0473, r_end_idle]

            ls2 = ed.states[state_index_map(ed)[0x0473]].lists[1]
            ls2[ls2.index(r_old_4e36)] = r_pant_loop
            p_fa0 = next(i for i, ri in enumerate(ls2) if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0)
            ls2[p_fa0 + 1 : p_fa0 + 1] = [r_pant_idle]

    elif v202_idx == 78:  # Yagyu Jubei (84) — NEW native 0x102D in v3.0.1.0!
        for sc in (0x102D, 0x03F7):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        for sc in (0x4F97, 0x4F98, 0x4F3E, LOCAL_ROOT_4F97, LOCAL_ROOT_4F98):
            clear_b7_5(ed, sec5_global, sc)
            cleared.append(f"0x{sc:04X}")
        clear_ea7(ed, 0x4E50)  # Burst-counter ki-break stun
        ea7_cleared.append("0x4E50")

        pred_yagyu_102d = lambda r: (
            rule_dst(r) == 0x102D
            and has_cond(r, 0x4CE, False)
            and has_cond(r, 0x81, True)
            and has_cond(r, 0x15, True)
            and has_cond(r, 0x26, True)
        )
        for sc in (LOCAL_ROOT_4F97, LOCAL_ROOT_4F98, 0x4F97, 0x4F98, 0x4F3E, 0x03F7, 0x4EE6, 0x102D, 0x4E50):
            _guard_matching_rule_neg95(ed, rb, sc, pred_yagyu_102d)
        for sc in (0x4F97, 0x4F98, 0x4F3E):
            _insert_before_first_fa0(ed, rb, sc, h1_pant)
        for sc in (0x03F7, 0x4EE6, 0x4E50):
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

    elif v202_idx == 97:  # Hiruko human (106)
        for sc in (0x102D, 0x03F7):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        clear_b7_5(ed, sec5_global, 0x0473)
        cleared.append("0x0473")
        clear_ea7(ed, 0x03F7)
        ea7_cleared.extend(["0x102D", "0x03F7"])

        pred_hiruko = lambda r: rule_dst(r) == 0x102D and has_cond(r, 0x15, True) and has_cond(r, 0x26, True) and has_cond(r, 0x81, True)
        for sc in (0x0473, 0x102D, 0x03F7):
            _guard_matching_rule_neg95(ed, rb, sc, pred_hiruko)
        _insert_before_first_fa0(ed, rb, 0x03F7, h1_f6, guard_fa0_neg95=True)

        if variant == "v5":
            convert_to_standing_102d(ed, 0x102D)
            convert_to_standing_0473(ed, 0x0473)
            standing_conv.extend(["0x102D->30350", "0x0473->4"])

            r_da = _find_clean_exit_template(ed, 0x102D, lambda r: rule_dst(r) == 0x0473 and has_cond(r, 0xDA, True))
            r_old_4e35 = _find_clean_exit_template(ed, 0x0473, lambda r: rule_dst(r) == 0x4E35 and r[25] == 1)
            r_end_0473 = rb.clone(ed.sec3_records[r_da], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, True)])
            r_end_idle = rb.clone(ed.sec3_records[r_da], dst=0x0003, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, False)])
            r_pant_idle = rb.clone(ed.sec3_records[r_old_4e35], dst=0x0003, fmin=-32768, fmax=32767, r25=0, set_conds=[(0x95, False)])
            r_pant_loop = rb.clone(ed.sec3_records[r_old_4e35], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0x95, True)])

            ls1 = ed.states[state_index_map(ed)[0x102D]].lists[1]
            p = ls1.index(r_da)
            ls1[p : p + 1] = [r_end_0473, r_end_idle]

            ls2 = ed.states[state_index_map(ed)[0x0473]].lists[1]
            ls2[ls2.index(r_old_4e35)] = r_pant_loop
            p_fa0 = next(i for i, ri in enumerate(ls2) if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0)
            ls2[p_fa0 + 1 : p_fa0 + 1] = [r_pant_idle]
        else:
            clear_ea7(ed, 0x102D)

    elif v202_idx == 198:  # Takeda Shingen (214)
        for sc in (0x102D, 0x03F7, 0x4E80):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        clear_b7_5(ed, sec5_global, 0x0473)
        cleared.append("0x0473")
        for sc in (0x03F7, 0x4E80):
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

        if variant == "v5":
            for sc in (0x102D, 0x4E80):
                convert_to_standing_102d(ed, sc)
                standing_conv.append(f"0x{sc:04X}->30350")
            convert_to_standing_0473(ed, 0x0473)
            standing_conv.append("0x0473->4")

            r_neg95 = _find_clean_exit_template(ed, 0x102D, lambda r: rule_dst(r) == 0x4E3C and has_cond(r, 0x95, False))
            r_pos95 = _find_clean_exit_template(ed, 0x102D, lambda r: rule_dst(r) == 0x0473 and has_cond(r, 0x95, True))
            r_p_neg95 = _find_clean_exit_template(ed, 0x0473, lambda r: rule_dst(r) == 0x4E3C and has_cond(r, 0x95, False))

            r_end_idle = rb.clone(ed.sec3_records[r_neg95], dst=0x0003, fmin=-32768, fmax=32767, r25=1, set_conds=[(0x95, False)])
            r_end_0473 = rb.clone(ed.sec3_records[r_pos95], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0x95, True)])
            r_pant_idle = rb.clone(ed.sec3_records[r_p_neg95], dst=0x0003, fmin=-32768, fmax=32767, r25=0, set_conds=[(0x95, False)])

            ls1 = ed.states[state_index_map(ed)[0x102D]].lists[1]
            ls1[ls1.index(r_neg95)] = r_end_idle
            ls1[ls1.index(r_pos95)] = r_end_0473

            ls_b = ed.states[state_index_map(ed)[0x4E80]].lists[1]
            p_a1 = next(i for i, ri in enumerate(ls_b) if rule_dst(ed.sec3_records[ri]) == 0x0FC3)
            ls_b[p_a1 + 1 : p_a1 + 1] = [r_end_idle, r_end_0473]

            ls2 = ed.states[state_index_map(ed)[0x0473]].lists[1]
            ls2[ls2.index(r_p_neg95)] = r_pant_idle

    elif v202_idx == 232:  # Yamagata Masakage (249)
        for sc in (0x102D, 0x4F58, 0x2810):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        clear_b7_5(ed, sec5_global, 0x0473)
        cleared.append("0x0473")
        clear_ea7(ed, 0x03F7)
        ea7_cleared.extend(["0x102D", "0x4F58", "0x03F7"])

        for sc in (0x03F7, 0x4F58, 0x2810):
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

        if variant == "v5":
            for sc in (0x102D, 0x4F58):
                convert_to_standing_102d(ed, sc)
                standing_conv.append(f"0x{sc:04X}->30350")
            convert_to_standing_0473(ed, 0x0473)
            standing_conv.append("0x0473->4")

            r_da = _find_clean_exit_template(ed, 0x102D, lambda r: rule_dst(r) == 0x0473 and has_cond(r, 0xDA, True))
            r_p_neg95 = _find_clean_exit_template(ed, 0x0473, lambda r: rule_dst(r) == 0x4E3E and has_cond(r, 0x95, False))
            r_end_0473 = rb.clone(ed.sec3_records[r_da], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, True)])
            r_end_idle = rb.clone(ed.sec3_records[r_da], dst=0x0003, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, False)])
            r_pant_idle = rb.clone(ed.sec3_records[r_p_neg95], dst=0x0003, fmin=-32768, fmax=32767, r25=0, set_conds=[(0x95, False)])

            ls1 = ed.states[state_index_map(ed)[0x102D]].lists[1]
            p = ls1.index(r_da)
            ls1[p : p + 1] = [r_end_0473, r_end_idle]

            ls_b = ed.states[state_index_map(ed)[0x4F58]].lists[1]
            p_a1 = next(i for i, ri in enumerate(ls_b) if rule_dst(ed.sec3_records[ri]) == 0x0FC3)
            ls_b[p_a1 + 1 : p_a1 + 1] = [r_end_0473, r_end_idle]

            ls2 = ed.states[state_index_map(ed)[0x0473]].lists[1]
            ls2[ls2.index(r_p_neg95)] = r_pant_idle
        else:
            clear_ea7(ed, 0x102D)
            clear_ea7(ed, 0x4F58)

    elif v202_idx == 315:  # Tokugawa Kunimatsu (345)
        for sc in (0x4E5E, 0x4E5F, 0x4E54, 0x4E59):
            cap_b7_5_to_6(ed, sec5_global, sc)
            capped.append(f"0x{sc:04X}")
        for sc in (0x4E60, 0x4E62):
            clear_b7_5(ed, sec5_global, sc)
            cleared.append(f"0x{sc:04X}")
        for sc in (0x4E54, 0x4E59):
            clear_ea5(ed, sc)
            ea5_cleared.append(f"0x{sc:04X}")
            _insert_before_first_fa0(ed, rb, sc, h1_f6, guard_fa0_neg95=True)

    return {
        "capped_b7_5": capped,
        "cleared_b7_5": cleared,
        "ea7_cleared": ea7_cleared,
        "ea5_cleared": ea5_cleared,
        "standing_converted": standing_conv,
    }


# ---------------------------------------------------------------------------
# 3. Shifted delegate bosses [62 -> 67] Red Woman & [367 -> 406] Nasu no Yoichi
# ---------------------------------------------------------------------------
def _build_red_woman_67(raw_van: bytes, sec5_global: bytes, *, variant: str = "v5") -> tuple[bytes, dict]:
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    rb = RuleBuilder(ed)
    n_rules_before = len(ed.sec3_records)

    # Cap BOTH b7=5 slots on 0x102D (0x2720 + local 0x0024), clear b7=5 on 0x0473
    n_cap = cap_b7_5_to_6(ed, sec5_global, 0x102D)
    assert n_cap == 2
    n_clr = clear_b7_5(ed, sec5_global, 0x0473)
    assert n_clr == 1

    # Structurally find +15 +26 -> 0x4E3F and exit rules -> 0x4E3C
    r_hit = _find_clean_exit_template(
        ed, 0x0473, lambda r: rule_dst(r) == 0x4E3F and has_cond(r, 0x15, True) and has_cond(r, 0x26, True)
    )
    r_end_102d = _find_clean_exit_template(
        ed, 0x102D, lambda r: rule_dst(r) == 0x4E3C and r[25] == 0 and not rule_terms(r)
    )
    r_end_0473 = _find_clean_exit_template(
        ed, 0x0473, lambda r: rule_dst(r) == 0x4E3C and r[25] == 1 and not rule_terms(r)
    )

    r_0473_h1 = rb.clone(ed.sec3_records[r_hit], dst=CODE332_H1_GATE, add_conds=((0x95, True),))
    r_102d_h1 = rb.clone(ed.sec3_records[r_hit], dst=CODE332_H1_GATE, fmin=6, fmax=32767, add_conds=((0x95, True),))
    r_hit_neg95 = rb.clone(ed.sec3_records[r_hit], add_conds=((0x95, False),))

    standing_conv: list[str] = []
    if variant == "v5":
        # Convert kneeling -> standing (also clears EA7 on 0x102D)
        convert_to_standing_102d(ed, 0x102D)
        convert_to_standing_0473(ed, 0x0473)
        standing_conv = ["0x102D->30350", "0x0473->4"]

        r_new_end_0473 = rb.clone(ed.sec3_records[r_end_0473], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, True)])
        r_new_end_idle = rb.clone(ed.sec3_records[r_end_0473], dst=0x0002, fmin=-32768, fmax=32767, r25=1, set_conds=[(0xDA, False)])
        r_pant_idle = rb.clone(ed.sec3_records[r_end_0473], dst=0x0002, fmin=-32768, fmax=32767, r25=0, set_conds=[(0x95, False)])
        r_pant_loop = rb.clone(ed.sec3_records[r_end_0473], dst=0x0473, fmin=-32768, fmax=32767, r25=1, set_conds=[(0x95, True)])

        ls_0473 = ed.states[state_index_map(ed)[0x0473]].lists[1]
        ls_0473[ls_0473.index(r_end_0473)] = r_pant_loop
        p_hit_0473 = ls_0473.index(r_hit)
        ls_0473.insert(p_hit_0473, r_0473_h1)
        ls_0473.insert(ls_0473.index(r_hit) + 1, r_pant_idle)

        ls_102d = ed.states[state_index_map(ed)[0x102D]].lists[1]
        p_e = ls_102d.index(r_end_102d)
        ls_102d[p_e : p_e + 1] = [r_new_end_0473, r_new_end_idle]
        p_h = ls_102d.index(r_hit)
        ls_102d[p_h : p_h + 1] = [r_102d_h1, r_hit_neg95]
    else:
        # BossBreak v4: preserve kneeling animation (mot=30100/30101) & native 0x4E3C kneeling stand-up,
        # while STILL clearing EA7 super-armor and hooking H1 -> [332] 0x5365 on hit!
        clear_ea7(ed, 0x102D)
        ls_0473 = ed.states[state_index_map(ed)[0x0473]].lists[1]
        p_hit_0473 = ls_0473.index(r_hit)
        ls_0473.insert(p_hit_0473, r_0473_h1)

        ls_102d = ed.states[state_index_map(ed)[0x102D]].lists[1]
        p_h = ls_102d.index(r_hit)
        ls_102d[p_h : p_h + 1] = [r_102d_h1, r_hit_neg95]

    new_bytes = as_bytes(ed)
    assert as_bytes(WeaponActionFile(new_bytes)) == new_bytes
    assert ed.raw_sections[5] == van.raw_sections[5]

    meta = {
        "v301_index": 67,
        "v202_index": 62,
        "role": "story_boss_red_woman_delegate_332",
        "modified": True,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 0,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in ed.states),
        "boss_fixes": {
            "capped_b7_5": ["0x102D (0x2720 + 0x0024)"],
            "cleared_b7_5": ["0x0473"],
            "ea7_cleared": ["0x102D"],
            "ea5_cleared": [],
            "standing_converted": standing_conv,
        },
    }
    return new_bytes, meta


def _build_nasu_yoichi_406(raw_van: bytes) -> tuple[bytes, dict]:
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    rb = RuleBuilder(ed)
    n_rules_before = len(ed.sec3_records)

    ls = ed.states[state_index_map(ed)[0x4E5F]].lists[1]
    cands = [
        ri for ri in ls
        if rule_dst(ed.sec3_records[ri]) == 0x4E5F
        and ed.sec3_records[ri][25] == 0
        and rule_terms(ed.sec3_records[ri]) == frozenset({((0x26, 0), True)})
    ]
    assert len(cands) == 1
    r_self = cands[0]
    r_h1 = rb.clone(ed.sec3_records[r_self], dst=CODE332_H1_GATE, fmin=6, fmax=32767, add_conds=((0x95, True),))
    r_neg95 = rb.clone(ed.sec3_records[r_self], add_conds=((0x95, False),))
    p = ls.index(r_self)
    ls[p : p + 1] = [r_h1, r_neg95]
    # Also guard trailing active -> 0x0FA0 (+26) with -95 so f<6 +95 holds H0 grace cleanly
    for idx_fa0, ri in enumerate(list(ls)):
        if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0 and not has_cond(ed.sec3_records[ri], 0x95):
            ls[idx_fa0] = rb.clone(ed.sec3_records[ri], add_conds=((0x95, False),))

    new_bytes = as_bytes(ed)
    assert as_bytes(WeaponActionFile(new_bytes)) == new_bytes
    assert ed.raw_sections[5] == van.raw_sections[5]
    return new_bytes, {
        "v301_index": 406,
        "v202_index": 367,
        "role": "human_nasu_yoichi_delegate_332",
        "modified": True,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 0,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in ed.states),
        "boss_fixes": {"capped_b7_5": [], "cleared_b7_5": [], "ea7_cleared": [], "ea5_cleared": [], "standing_converted": []},
    }


# ---------------------------------------------------------------------------
# 4. New DLC2 Combat Human Bosses & Soldiers (380, 564, 366, 131 + 6 NPCs)
# ---------------------------------------------------------------------------
def _hook_delegate_state(ed: WeaponActionFile, rb: RuleBuilder, code: int, *, f6_guard: bool) -> None:
    """Replace/insert H1 -> CODE332_H1_GATE on a table's active ->0x0FA0 rule."""
    ls = ed.states[state_index_map(ed)[code]].lists[1]
    fa0_rs = [ri for ri in ls if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0]
    assert len(fa0_rs) == 1, (hex(code), fa0_rs)
    r_anc = fa0_rs[0]
    p = ls.index(r_anc)
    if f6_guard:
        r_h1 = rb.clone(ed.sec3_records[r_anc], dst=CODE332_H1_GATE, fmin=6, fmax=32767, add_conds=((0x95, True),))
        r_neg95 = rb.clone(ed.sec3_records[r_anc], add_conds=((0x95, False),))
        ls[p : p + 1] = [r_h1, r_neg95]
    else:
        r_h1 = rb.clone(ed.sec3_records[r_anc], dst=CODE332_H1_GATE, add_conds=((0x95, True),))
        ls.insert(p, r_h1)


def _build_dlc2_joseph_380(raw_van: bytes, sec5_global: bytes) -> tuple[bytes, dict]:
    """01[380] Joseph (DLC2 Boss): u0e=64,529 -> delegates cleanly to [332] 0x5365 (+12 list1 refs!)."""
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    cmap = state_index_map(ed)
    rb = RuleBuilder(ed)
    n_rules_before = len(ed.sec3_records)

    assert CODES_332_NEW.isdisjoint(cmap)

    # Structurally discover all guard-break targets of C03F7 and all panting targets of C0473
    gb_states = sorted({
        rule_dst(ed.sec3_records[ri])
        for ri in ed.states[cmap[0x03F7]].lists[1]
        if rule_dst(ed.sec3_records[ri]) in cmap and i32(ed.sec1_records[cmap[rule_dst(ed.sec3_records[ri])]], 32) in (2063, 32063, 62063)
    })
    pant_states = sorted({
        rule_dst(ed.sec3_records[ri])
        for ri in ed.states[cmap[0x0473]].lists[1]
        if rule_dst(ed.sec3_records[ri]) in cmap
    })
    burst_stun_states = [0x50C8]  # mot=30310, EA7=1, transitions at f=65 -> C0473
    assert gb_states == [0x4E4C, 0x4E87, 0x4EC1, 0x4F96, 0x4FD0, 0x500A, 0x50AA], [hex(x) for x in gb_states]
    assert pant_states == [0x4EF2, 0x5037, 0x5115], [hex(x) for x in pant_states]

    capped = []
    for sc in [0x102D] + gb_states:
        cap_b7_5_to_6(ed, sec5_global, sc)
        capped.append(f"0x{sc:04X}")

    cleared = []
    for sc in pant_states:
        clear_b7_5(ed, sec5_global, sc)
        cleared.append(f"0x{sc:04X}")

    ea7_cleared = []
    for sc in burst_stun_states:
        clear_ea7(ed, sc)
        ea7_cleared.append(f"0x{sc:04X}")

    # Hook initial winded, burst-stun & all 7 guard-break states with f=[6,32767] -> 0x5365
    for sc in [0x102D] + burst_stun_states + gb_states:
        _hook_delegate_state(ed, rb, sc, f6_guard=True)

    # Hook all 3 panting states with immediate f=[-32768,32767] -> 0x5365
    for sc in pant_states:
        _hook_delegate_state(ed, rb, sc, f6_guard=False)

    new_bytes = as_bytes(ed)
    assert as_bytes(WeaponActionFile(new_bytes)) == new_bytes
    assert ed.raw_sections[5] == van.raw_sections[5]
    u0e_after = sum(len(s.lists[1]) for s in ed.states)
    assert u0e_after <= 65534, u0e_after

    return new_bytes, {
        "v301_index": 380,
        "v202_index": None,
        "role": "dlc2_boss_joseph_delegate_332",
        "modified": True,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 0,
        "sum_list1_u0e": u0e_after,
        "u0e_headroom_to_65534": 65534 - u0e_after,
        "boss_fixes": {
            "capped_b7_5": capped,
            "cleared_b7_5": cleared,
            "ea7_cleared": ea7_cleared,
            "ea5_cleared": [],
            "standing_converted": [],
        },
    }


def _build_dlc2_amakusa_564(raw_van: bytes, sec5_global: bytes) -> tuple[bytes, dict]:
    """01[564] Amakusa Shiro (DLC2 Boss): cap b7=5 on 0x102D & 0x61C5, clear b7=5 on 0x0473 & 0x63F1, route -> 0x5365."""
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    cmap = state_index_map(ed)
    rb = RuleBuilder(ed)
    n_rules_before = len(ed.sec3_records)

    assert CODES_332_NEW.isdisjoint(cmap)

    gb_states = [0x61C5]
    pant_states = [0x0473, 0x63F1]

    capped = []
    for sc in [0x102D] + gb_states:
        cap_b7_5_to_6(ed, sec5_global, sc)
        capped.append(f"0x{sc:04X}")

    cleared = []
    for sc in pant_states:
        clear_b7_5(ed, sec5_global, sc)
        cleared.append(f"0x{sc:04X}")

    for sc in [0x102D] + gb_states:
        _hook_delegate_state(ed, rb, sc, f6_guard=True)
    for sc in pant_states:
        _hook_delegate_state(ed, rb, sc, f6_guard=False)

    new_bytes = as_bytes(ed)
    assert as_bytes(WeaponActionFile(new_bytes)) == new_bytes
    assert ed.raw_sections[5] == van.raw_sections[5]
    return new_bytes, {
        "v301_index": 564,
        "v202_index": None,
        "role": "dlc2_boss_amakusa_shiro_delegate_332",
        "modified": True,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 0,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in ed.states),
        "boss_fixes": {
            "capped_b7_5": capped,
            "cleared_b7_5": cleared,
            "ea7_cleared": [],
            "ea5_cleared": [],
            "standing_converted": [],
        },
    }


def _build_dlc2_alchemist_366(raw_van: bytes) -> tuple[bytes, dict]:
    """01[366] Alchemist Soldier (DLC2 Combat Human): route guard-break C61C5 (f>=6) & panting C0473/C63F1 -> 0x5365."""
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    rb = RuleBuilder(ed)
    n_rules_before = len(ed.sec3_records)

    assert CODES_332_NEW.isdisjoint(state_index_map(ed))
    _hook_delegate_state(ed, rb, 0x61C5, f6_guard=True)
    for sc in (0x0473, 0x63F1):
        _hook_delegate_state(ed, rb, sc, f6_guard=False)

    new_bytes = as_bytes(ed)
    assert as_bytes(WeaponActionFile(new_bytes)) == new_bytes
    assert ed.raw_sections[5] == van.raw_sections[5]
    return new_bytes, {
        "v301_index": 366,
        "v202_index": None,
        "role": "dlc2_human_alchemist_soldier_delegate_332",
        "modified": True,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 0,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in ed.states),
        "boss_fixes": {"capped_b7_5": [], "cleared_b7_5": [], "ea7_cleared": [], "ea5_cleared": [], "standing_converted": []},
    }


def _build_dlc2_tachibana_131(raw_van: bytes) -> tuple[bytes, dict]:
    """01[131] Tachibana Muneshige (DLC2 Boss): mirror [367->406] bow-stagger delegation -> 0x5365."""
    ed = WeaponActionFile(raw_van)
    van = WeaponActionFile(raw_van)
    rb = RuleBuilder(ed)
    n_rules_before = len(ed.sec3_records)

    assert CODES_332_NEW.isdisjoint(state_index_map(ed))
    for sc in (0x4E5E, 0x4E5F, 0x4E60):
        ls = ed.states[state_index_map(ed)[sc]].lists[1]
        cands = [
            ri for ri in ls
            if rule_dst(ed.sec3_records[ri]) == 0x4E5F
            and ed.sec3_records[ri][25] == 0
            and rule_terms(ed.sec3_records[ri]) == frozenset({((0x26, 0), True)})
        ]
        assert len(cands) == 1, (hex(sc), cands)
        r_self = cands[0]
        r_h1 = rb.clone(ed.sec3_records[r_self], dst=CODE332_H1_GATE, fmin=6, fmax=32767, add_conds=((0x95, True),))
        r_neg95 = rb.clone(ed.sec3_records[r_self], add_conds=((0x95, False),))
        p = ls.index(r_self)
        ls[p : p + 1] = [r_h1, r_neg95]
        # Also guard trailing active -> 0x0FA0 (+26) with -95 so f<6 +95 holds H0 grace cleanly
        for idx_fa0, ri in enumerate(list(ls)):
            if rule_dst(ed.sec3_records[ri]) == 0x0FA0 and ed.sec3_records[ri][25] == 0 and not has_cond(ed.sec3_records[ri], 0x95):
                ls[idx_fa0] = rb.clone(ed.sec3_records[ri], add_conds=((0x95, False),))

    new_bytes = as_bytes(ed)
    assert as_bytes(WeaponActionFile(new_bytes)) == new_bytes
    assert ed.raw_sections[5] == van.raw_sections[5]
    return new_bytes, {
        "v301_index": 131,
        "v202_index": None,
        "role": "dlc2_boss_tachibana_muneshige_delegate_332",
        "modified": True,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": len(ed.sec3_records) - n_rules_before,
        "sec5_added": 0,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in ed.states),
        "boss_fixes": {"capped_b7_5": [], "cleared_b7_5": [], "ea7_cleared": [], "ea5_cleared": [], "standing_converted": []},
    }


def _audit_dlc2_weapon_npc(v301_idx: int, raw_van: bytes, sec5_global: bytes) -> dict:
    wf = WeaponActionFile(raw_van)
    cmap = state_index_map(wf)
    assert CODES_332_NEW.isdisjoint(cmap)
    assert 0x0473 not in cmap and 0x102D not in cmap and 0x03F7 not in cmap
    # Verify C1BB2 (if present) already has b7=5 capped <= 6
    if 0x1BB2 in cmap:
        bad = [x for x in scan_b7_slots(wf, sec5_global, wf.sec1_records[cmap[0x1BB2]]) if x[4] == 5 and x[3] > 6]
        assert not bad, (v301_idx, bad)
    return {
        "v301_index": v301_idx,
        "v202_index": None,
        "role": "dlc2_weapon_npc_covered_by_332",
        "modified": False,
        "delegate_target": f"0x{CODE332_H1_GATE:04X}",
        "states_added": 0,
        "sec3_rules_added": 0,
        "sec5_added": 0,
        "sum_list1_u0e": sum(len(s.lists[1]) for s in wf.states),
        "boss_fixes": {"capped_b7_5": [], "cleared_b7_5": [], "ea7_cleared": [], "ea5_cleared": [], "standing_converted": []},
    }


# ---------------------------------------------------------------------------
# Public entry point
# ---------------------------------------------------------------------------
def build_humandown_45(v301_a01_path: Path, *, variant: str = "v5") -> tuple[dict[int, bytes], dict]:
    """Build HumanDown (v5 or v4) for Nioh 3 Steam v3.0.1.0 across all 45 combat human tables.

    Args:
        v301_a01_path: Path to clean v3.0.1.0 vanilla archive_01.bin (read-only).
        variant:
          - "v5" (default): Nioh 2 full standing — converts the 5 kneeling story bosses
            {67, 77, 106, 214, 249} (mot=30100/30101) to standing winded/panting (mot=30350/4).
          - "v4": BossBreak v4 — preserves native kneeling winded/panting animation on
            {67, 77, 106, 214, 249} while keeping full 7-level b7=5 & EA7/EA5 super-armor clearing,
            H1 pull-up/knockdown hooks, standing pull-ups on guard-heavy enemies, all 10 DLC2 humans,
            collision-free 0x5300..0x53FF, and 100% Player/Yokai immunity on [332].
    """
    assert variant in ("v5", "v4"), f"Unsupported HumanDown variant: {variant}"
    v301_a01_path = Path(v301_a01_path)
    arc = LfmbArchive(v301_a01_path)
    assert not arc.errors and arc.entry_count == 570, (arc.entry_count, arc.errors)

    sec5_global = arc.decompress_entry(GLOBAL_SEC5_IDX_V301, strict_blocks=True)
    assert len(sec5_global) == 630 * 208
    raw332 = arc.decompress_entry(COMMON_HUMAN_IDX_V301, strict_blocks=True)
    tpl = Common332Templates(raw332, sec5_global)

    patched: dict[int, bytes] = {}
    per_table: dict[str, dict] = {}

    for ni in HUMANDOWN_45_V301:
        raw = arc.decompress_entry(ni, strict_blocks=True)
        if ni == COMMON_HUMAN_IDX_V301:
            new_b, meta = _build_common_332(tpl)
            patched[ni] = new_b
        elif ni == 67:
            new_b, meta = _build_red_woman_67(raw, sec5_global, variant=variant)
            patched[ni] = new_b
        elif ni == 406:
            new_b, meta = _build_nasu_yoichi_406(raw)
            patched[ni] = new_b
        elif ni in ACT32_V301:
            new_b, meta = _build_act32_table(ni, raw, tpl, variant=variant)
            patched[ni] = new_b
        elif ni == 380:
            new_b, meta = _build_dlc2_joseph_380(raw, sec5_global)
            patched[ni] = new_b
        elif ni == 564:
            new_b, meta = _build_dlc2_amakusa_564(raw, sec5_global)
            patched[ni] = new_b
        elif ni == 366:
            new_b, meta = _build_dlc2_alchemist_366(raw)
            patched[ni] = new_b
        elif ni == 131:
            new_b, meta = _build_dlc2_tachibana_131(raw)
            patched[ni] = new_b
        elif ni in DLC2_WEAPON_NPC_V301:
            meta = _audit_dlc2_weapon_npc(ni, raw, sec5_global)
        else:
            raise AssertionError(f"Unhandled table index {ni}")

        # Validate every modified table immediately with WeaponAction01
        if ni in patched:
            w = WeaponAction01(patched[ni], f"v301[{ni}]")
            assert not w.errors, (ni, w.errors)
            assert w.sum_list1 <= 65534, (ni, w.sum_list1)
            meta["weapon_action01_errors"] = 0
            meta["verified_u0e"] = w.sum_list1
        else:
            w = WeaponAction01(raw, f"v301[{ni}]")
            assert not w.errors, (ni, w.errors)
            meta["weapon_action01_errors"] = 0
            meta["verified_u0e"] = w.sum_list1

        per_table[str(ni)] = meta

    assert len(per_table) == 45
    assert len(patched) == 39  # 35 ACT35 + 4 modified DLC2 (131, 366, 380, 564)

    summary = {
        "component": f"HumanNPC.v301.AllHuman.{variant}",
        "variant": variant,
        "kneeling_bosses_preserved": list(KNEEL_BOSSES_V301) if variant == "v4" else [],
        "kneeling_bosses_converted_standing": list(KNEEL_BOSSES_V301) if variant == "v5" else [],
        "v301_archive_01_path": str(v301_a01_path),
        "total_human_tables_covered": 45,
        "shifted_act35_count": 35,
        "new_dlc2_human_count": 10,
        "modified_table_count": len(patched),
        "passthrough_332_covered_count": len(DLC2_WEAPON_NPC_V301),
        "code_allocation": {
            "per_table_local_range": "0x5300..0x533F",
            "per_table_pullup_routers": "0x5300..0x5302",
            "per_table_pullup_staggers_29": "0x5303..0x531F",
            "per_table_fall_prone_low_gates": "0x5320..0x532B",
            "common_332_universal_range": "0x5340..0x5365",
            "common_332_pullup_routers": "0x5340..0x5342",
            "common_332_pullup_staggers_29": "0x5343..0x535F",
            "common_332_fall_prone_low_gates": "0x5360..0x5365",
        },
        "plugin_dependency_audit": {
            "checked_dirs": [
                "DLC2_v301/build/ymr",
                "DLC2_v301/build/senshin",
                "DLC2_v301/build/uss",
                "Wave11_next/P1_20261215/next/join09/c1r1/build_plugin",
            ],
            "humandown_code_dependencies": 0,
            "note": "0x518A/0x518B belong to Ame-no-Mitori 01[278->302], zero references to HumanDown 0x5000..0x5125.",
        },
        "max_u0e": max(m["verified_u0e"] for m in per_table.values()),
        "max_u0e_table": max(per_table.values(), key=lambda m: m["verified_u0e"])["v301_index"],
        "tables": per_table,
    }
    return patched, summary


if __name__ == "__main__":
    default_a01 = REPO_ROOT / "DLC2_v301" / "baseline" / "v301_vanilla" / "archive" / "archive_01.bin"
    p_v5, s_v5 = build_humandown_45(default_a01, variant="v5")
    p_v4, s_v4 = build_humandown_45(default_a01, variant="v4")
    diff_keys = sorted(k for k in p_v5 if p_v5[k] != p_v4[k])
    assert diff_keys == list(KNEEL_BOSSES_V301), f"Unexpected v4 vs v5 diff keys: {diff_keys}"
    print(
        f"HumanDown v5 & v4 (v3.0.1.0) built OK: 39 modified / 45 covered; "
        f"v4 vs v5 differs strictly on the 5 kneeling bosses {diff_keys}; "
        f"max_u0e v5={s_v5['max_u0e']} ({s_v5['max_u0e_table']}), v4={s_v4['max_u0e']} ({s_v4['max_u0e_table']})"
    )
