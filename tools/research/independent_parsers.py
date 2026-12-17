"""Independent binary parsers for Nioh 3 v2.02 LFMB, load_inf, archive_03 (0294/0917), and archive_01.

Written strictly from the binary specification (zero shared code with builders).
"""

from __future__ import annotations

import hashlib
import struct
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple


@dataclass
class TocEntry:
    index: int
    offset: int
    uncomp_size: int
    comp_size: int
    is_compressed: int


class LfmbArchive:
    def __init__(self, path: Path) -> None:
        self.path = Path(path)
        self.data = self.path.read_bytes()
        self.errors: List[str] = []
        self.entries: List[TocEntry] = []
        self.entry_count = 0
        self.total_size = 0
        self.alignment = 0
        self._parse_header_and_toc()

    def _parse_header_and_toc(self) -> None:
        d = self.data
        if len(d) < 32:
            self.errors.append(f"{self.path.name}: file smaller than 32-byte header ({len(d)} B)")
            return
        magic = d[0:4]
        reserved, entry_count, total_size, alignment = struct.unpack_from("<IQQQ", d, 4)
        self.entry_count = entry_count
        self.total_size = total_size
        self.alignment = alignment

        if magic != b"LFMB":
            self.errors.append(f"{self.path.name}: bad magic {magic!r}, expected b'LFMB'")
        if reserved != 0:
            self.errors.append(f"{self.path.name}: nonzero reserved={reserved}")
        if total_size != len(d):
            self.errors.append(f"{self.path.name}: header total_size={total_size} != file len={len(d)}")
        if alignment != 0x1000:
            self.errors.append(f"{self.path.name}: unexpected alignment=0x{alignment:x}, expected 0x1000")
        if len(d) % 0x1000 != 0:
            self.errors.append(f"{self.path.name}: file size {len(d)} not 0x1000-aligned")

        toc_end = 32 + entry_count * 32
        if toc_end > len(d):
            self.errors.append(f"{self.path.name}: TOC overflows file ({toc_end} > {len(d)})")
            return

        prev_end = toc_end
        for i in range(entry_count):
            off, uncomp, comp, is_comp = struct.unpack_from("<QQQQ", d, 32 + i * 32)
            self.entries.append(TocEntry(i, off, uncomp, comp, is_comp))
            if off % 0x1000 != 0:
                self.errors.append(f"{self.path.name}[{i}]: offset 0x{off:x} not 0x1000-aligned")
            if off < prev_end:
                self.errors.append(f"{self.path.name}[{i}]: overlapping/non-monotonic offset 0x{off:x} < prev_end 0x{prev_end:x}")
            if off + comp > len(d):
                self.errors.append(f"{self.path.name}[{i}]: payload [0x{off:x}..0x{off+comp:x}] exceeds file len 0x{len(d):x}")
            if is_comp not in (0, 1):
                self.errors.append(f"{self.path.name}[{i}]: invalid is_compressed={is_comp}")
            elif is_comp == 0:
                if comp != uncomp:
                    self.errors.append(f"{self.path.name}[{i}]: raw entry comp_size={comp} != uncomp_size={uncomp}")
            else:
                if comp % 0x10 != 0:
                    self.errors.append(f"{self.path.name}[{i}]: compressed comp_size=0x{comp:x} not 0x10-aligned")
            prev_end = off + comp

    def decompress_entry(self, index: int, strict_blocks: bool = True) -> bytes:
        e = self.entries[index]
        raw = self.data[e.offset : e.offset + e.comp_size]
        if e.is_compressed == 0:
            if len(raw) != e.uncomp_size:
                raise ValueError(f"entry {index}: raw len {len(raw)} != uncomp_size {e.uncomp_size}")
            return raw

        out = bytearray()
        pos = 0
        end = len(raw)
        chunk_idx = 0
        while pos < end and len(out) < e.uncomp_size:
            if pos + 4 > end:
                raise ValueError(f"entry {index} chunk {chunk_idx}: truncated block header at 0x{pos:x}")
            (hdr,) = struct.unpack_from("<I", raw, pos)
            is_z = (hdr & 0x8000) != 0
            blen = hdr & 0x7FFF
            if (hdr & ~0xFFFF) != 0:
                raise ValueError(f"entry {index} chunk {chunk_idx}: unexpected high bits in block hdr 0x{hdr:08x}")
            if pos + 4 + blen > end:
                raise ValueError(f"entry {index} chunk {chunk_idx}: block payload overflows comp_size")
            payload = raw[pos + 4 : pos + 4 + blen]
            if is_z:
                chunk = zlib.decompress(payload)
            else:
                chunk = payload
            if len(chunk) > 0x4000:
                raise ValueError(f"entry {index} chunk {chunk_idx}: decompressed chunk {len(chunk)} > 0x4000")
            out.extend(chunk)
            step = (4 + blen + 0xF) & ~0xF
            if strict_blocks:
                pad = raw[pos + 4 + blen : pos + step]
                if any(b != 0 for b in pad):
                    raise ValueError(f"entry {index} chunk {chunk_idx}: non-zero alignment pad bytes")
            pos += step
            chunk_idx += 1

        if len(out) != e.uncomp_size:
            raise ValueError(f"entry {index}: decompressed {len(out)} B != TOC uncomp_size {e.uncomp_size} B")
        if strict_blocks and pos != end:
            rem = raw[pos:end]
            if any(b != 0 for b in rem):
                raise ValueError(f"entry {index}: trailing non-zero bytes after final chunk ({end - pos} B)")
        return bytes(out)

    def decompress_all(self, strict_blocks: bool = True) -> Tuple[List[bytes], List[str]]:
        results: List[bytes] = []
        errs: List[str] = []
        for i in range(self.entry_count):
            try:
                results.append(self.decompress_entry(i, strict_blocks=strict_blocks))
            except Exception as exc:
                errs.append(f"{self.path.name}[{i}]: {exc}")
                results.append(b"")
        return results, errs


class LoadInf:
    def __init__(self, path: Path) -> None:
        self.path = Path(path)
        self.data = self.path.read_bytes()
        self.errors: List[str] = []
        self.records: List[Tuple[int, int, int]] = []
        self.entry_count = 0
        self._parse()

    def _parse(self) -> None:
        d = self.data
        if len(d) < 4:
            self.errors.append(f"{self.path.name}: smaller than 4B header")
            return
        (cnt,) = struct.unpack_from("<I", d, 0)
        self.entry_count = cnt
        expected_len = 4 + cnt * 12
        if len(d) != expected_len:
            self.errors.append(f"{self.path.name}: len={len(d)} != expected {expected_len} (cnt={cnt})")
            return
        for i in range(cnt):
            idx, uncomp, is_comp = struct.unpack_from("<III", d, 4 + i * 12)
            self.records.append((idx, uncomp, is_comp))
            if idx != i:
                self.errors.append(f"{self.path.name}[{i}]: index field={idx} != {i}")

    def verify_against_archive(self, arc: LfmbArchive) -> List[str]:
        errs: List[str] = []
        if self.entry_count != arc.entry_count:
            errs.append(f"{self.path.name} entry_count={self.entry_count} != {arc.path.name} {arc.entry_count}")
            return errs
        for i, (idx, uncomp, is_comp) in enumerate(self.records):
            e = arc.entries[i]
            if uncomp != e.uncomp_size:
                errs.append(f"{self.path.name}[{i}]: uncomp_size={uncomp} != LFMB {e.uncomp_size}")
            if is_comp != e.is_compressed:
                errs.append(f"{self.path.name}[{i}]: is_compressed={is_comp} != LFMB {e.is_compressed}")
        return errs


@dataclass
class SkillRow294:
    row_idx: int
    raw: bytes
    uid0: int
    uid1: int
    link_grp: int
    p0c: int
    p10: int
    p14: int
    skill_id: int
    flags_1c: int
    prereq_20: int
    parent_24: int
    cmd_slot: int
    cmd_disp: int
    f40: int
    f44: int
    weapon_id: int
    ad: int
    ae: int
    af: int
    b0: int
    b1: int
    b2: int
    b3: int
    b4: int
    b7: int
    b8: int
    b9: int
    st_hi: int
    st_mid: int
    st_low: int
    st_nin: int
    style_be: int
    flag_bf: int


class Table0294:
    REC_SIZE = 192

    def __init__(self, blob: bytes) -> None:
        self.blob = blob
        self.magic, self.count = struct.unpack_from("<II", blob, 0)
        if self.magic != 0x20042200:
            raise ValueError(f"0294 bad magic 0x{self.magic:08x}")
        if len(blob) != 8 + self.count * self.REC_SIZE:
            raise ValueError(f"0294 size mismatch: {len(blob)} != {8 + self.count * self.REC_SIZE}")
        self.rows: List[SkillRow294] = []
        for i in range(self.count):
            off = 8 + i * self.REC_SIZE
            r = blob[off : off + self.REC_SIZE]
            uid0, uid1 = struct.unpack_from("<II", r, 0x00)
            link_grp, p0c, p10, p14 = struct.unpack_from("<iiii", r, 0x08)
            sid, flg, pre20, par24 = struct.unpack_from("<IIII", r, 0x18)
            cmd, cmd_disp = struct.unpack_from("<II", r, 0x2C)
            f40, f44 = struct.unpack_from("<II", r, 0x40)
            wep = r[0xAC]
            ad, ae, af, b0, b1, b2, b3, b4 = r[0xAD:0xB5]
            b7, b8, b9 = r[0xB7], r[0xB8], r[0xB9]
            st_hi, st_mid, st_low, st_nin, style_be, flag_bf = r[0xBA:0xC0]
            self.rows.append(
                SkillRow294(
                    row_idx=i,
                    raw=r,
                    uid0=uid0,
                    uid1=uid1,
                    link_grp=link_grp,
                    p0c=p0c,
                    p10=p10,
                    p14=p14,
                    skill_id=sid,
                    flags_1c=flg,
                    prereq_20=pre20,
                    parent_24=par24,
                    cmd_slot=cmd,
                    cmd_disp=cmd_disp,
                    f40=f40,
                    f44=f44,
                    weapon_id=wep,
                    ad=ad,
                    ae=ae,
                    af=af,
                    b0=b0,
                    b1=b1,
                    b2=b2,
                    b3=b3,
                    b4=b4,
                    b7=b7,
                    b8=b8,
                    b9=b9,
                    st_hi=st_hi,
                    st_mid=st_mid,
                    st_low=st_low,
                    st_nin=st_nin,
                    style_be=style_be,
                    flag_bf=flag_bf,
                )
            )
        # Engine first-row-wins map (0x00556E0C)
        self.first_by_sid: Dict[int, SkillRow294] = {}
        for row in self.rows:
            if row.skill_id not in self.first_by_sid:
                self.first_by_sid[row.skill_id] = row


class Table0917:
    REC_SIZE = 148

    def __init__(self, blob: bytes) -> None:
        self.blob = blob
        self.magic, self.count = struct.unpack_from("<II", blob, 0)
        if self.magic != 0x20042200:
            raise ValueError(f"0917 bad magic 0x{self.magic:08x}")
        if len(blob) != 8 + self.count * self.REC_SIZE:
            raise ValueError(f"0917 size mismatch: {len(blob)} != {8 + self.count * self.REC_SIZE}")
        self.rows: List[bytes] = []
        self.skill_ids: List[int] = []
        for i in range(self.count):
            off = 8 + i * self.REC_SIZE
            r = blob[off : off + self.REC_SIZE]
            self.rows.append(r)
            (sid,) = struct.unpack_from("<I", r, 0x00)
            self.skill_ids.append(sid)


@dataclass
class ActionSec1:
    idx: int
    raw: bytes
    action_code: int
    motion_id: int
    owner_skill_id: int


@dataclass
class RuleSec3:
    idx: int
    raw: bytes
    target_code: int
    alt_target: int
    fr_start: int
    fr_end: int
    inps: Tuple[Tuple[int, int], Tuple[int, int], Tuple[int, int]]
    conds: Tuple[Tuple[int, int, bool, bool], ...]  # (opcode, arg, negated, or_combine)
    neg_mask: int
    or_mask: int
    extra_3a: int
    sk3c: int


class WeaponAction01:
    def __init__(self, blob: bytes, name: str = "") -> None:
        self.blob = blob
        self.name = name
        self.errors: List[str] = []
        (sec_count,) = struct.unpack_from("<I", blob, 0)
        if sec_count != 16:
            raise ValueError(f"{name}: sec_count={sec_count} != 16")
        self.sec_table: List[Tuple[int, int]] = []
        self.sections: List[bytes] = []
        for s in range(16):
            off, sz = struct.unpack_from("<II", blob, 4 + s * 8)
            self.sec_table.append((off, sz))
            if off + sz > len(blob):
                raise ValueError(f"{name}: sec[{s}] [0x{off:x}..0x{off+sz:x}] overflows blob 0x{len(blob):x}")
            self.sections.append(blob[off : off + sz])

        # Parse sec0 header
        s0 = self.sections[0]
        (self.s0_data_len,) = struct.unpack_from("<I", s0, 0x00)
        self.n_sec1, self.sz_sec1 = struct.unpack_from("<HH", s0, 0x04)
        self.n_sec2, self.sz_sec2 = struct.unpack_from("<HH", s0, 0x08)
        self.n_sec3, self.u0e = struct.unpack_from("<HH", s0, 0x0C)
        self.sz_sec3, self.n_sec4 = struct.unpack_from("<HH", s0, 0x10)
        self.sz_sec4, self.n_sec5 = struct.unpack_from("<HH", s0, 0x14)
        self.sz_sec5, self.n_sec6 = struct.unpack_from("<HH", s0, 0x18)
        self.sz_sec6, self.n_sec7 = struct.unpack_from("<HH", s0, 0x1C)
        self.sz_sec7, self.n_sec8 = struct.unpack_from("<HH", s0, 0x20)
        self.sz_sec8, self.n_sec9 = struct.unpack_from("<HH", s0, 0x24)
        self.n_sec14, self.sz_sec9_14 = struct.unpack_from("<HH", s0, 0x30)
        self.n_sec15, self.sz_sec15 = struct.unpack_from("<HH", s0, 0x34)

        if self.s0_data_len != len(s0) - 0x20:
            self.errors.append(f"{name}: sec0+0x00 s0_data_len={self.s0_data_len} != len(sec0)-0x20 ({len(s0)-0x20})")
        if self.sz_sec1 != 336 or self.n_sec1 * 336 != len(self.sections[1]):
            self.errors.append(f"{name}: sec1 mismatch n={self.n_sec1}, sz={self.sz_sec1}, len={len(self.sections[1])}")
        if self.sz_sec3 != 128 or self.n_sec3 * 128 != len(self.sections[3]):
            self.errors.append(f"{name}: sec3 mismatch n={self.n_sec3}, sz={self.sz_sec3}, len={len(self.sections[3])}")
        if self.n_sec3 >= 65535:
            self.errors.append(f"{name}: n_sec3={self.n_sec3} >= 65535 (u16 overflow!)")

        # Parse state block length table + 8 sublists per state
        self.state_block_lens = list(struct.unpack_from(f"<{self.n_sec1}H", s0, 0x40))
        tbl_end = (0x40 + self.n_sec1 * 2 + 15) & ~15
        if tbl_end + sum(self.state_block_lens) != len(s0):
            self.errors.append(
                f"{name}: sec0 size mismatch tbl_end({tbl_end}) + sum(lens)({sum(self.state_block_lens)}) != len(sec0)({len(s0)})"
            )

        self.state_lists: List[List[List[int]]] = []
        pos = tbl_end
        total_list1 = 0
        for st_idx, blen in enumerate(self.state_block_lens):
            if blen % 16 != 0:
                self.errors.append(f"{name}: state[{st_idx}] block len {blen} not 16-byte aligned")
            chunk = s0[pos : pos + blen]
            cpos = 0
            lists: List[List[int]] = []
            for li in range(8):
                if cpos + 2 > len(chunk):
                    self.errors.append(f"{name}: state[{st_idx}] list[{li}] truncated")
                    lists.append([])
                    continue
                (cnt,) = struct.unpack_from("<H", chunk, cpos)
                cpos += 2
                if cpos + cnt * 2 > len(chunk):
                    self.errors.append(f"{name}: state[{st_idx}] list[{li}] items truncated (cnt={cnt})")
                    lists.append([])
                    continue
                items = list(struct.unpack_from(f"<{cnt}H", chunk, cpos))
                cpos += cnt * 2
                lists.append(items)
            # Bounds check sublists
            for r in lists[0]:
                if r >= self.n_sec2:
                    self.errors.append(f"{name}: A{st_idx}.list[0] sec2 idx {r} >= {self.n_sec2}")
            for r in lists[1]:
                if r >= self.n_sec3:
                    self.errors.append(f"{name}: A{st_idx}.list[1] sec3 idx {r} >= {self.n_sec3}")
            for r in lists[2]:
                if r >= self.n_sec9:
                    self.errors.append(f"{name}: A{st_idx}.list[2] sec9 idx {r} >= {self.n_sec9}")
            for r in lists[7]:
                if r >= self.n_sec15:
                    self.errors.append(f"{name}: A{st_idx}.list[7] sec15 idx {r} >= {self.n_sec15}")
            total_list1 += len(lists[1])
            self.state_lists.append(lists)
            pos += blen

        self.sum_list1 = total_list1
        if total_list1 >= 65535:
            self.errors.append(f"{name}: sum_list1={total_list1} >= 65535 (u16 overflow!)")
        if self.u0e != total_list1:
            self.errors.append(f"{name}: sec0+0x0E u0e={self.u0e} != actual sum_list1={total_list1}")

        # Parse sec1
        s1 = self.sections[1]
        self.actions: List[ActionSec1] = []
        self.code_to_action_idxs: Dict[int, List[int]] = {}
        for i in range(self.n_sec1):
            r = s1[i * 336 : (i + 1) * 336]
            (code,) = struct.unpack_from("<H", r, 0x0C)
            (motion_id,) = struct.unpack_from("<i", r, 0x20)
            (owner_sk,) = struct.unpack_from("<I", r, 0xDC)
            self.actions.append(ActionSec1(i, r, code, motion_id, owner_sk))
            self.code_to_action_idxs.setdefault(code, []).append(i)

        # Parse sec3
        s3 = self.sections[3]
        self.rules: List[RuleSec3] = []
        for i in range(self.n_sec3):
            r = s3[i * 128 : (i + 1) * 128]
            dst, alt = struct.unpack_from("<HH", r, 0x00)
            fr0, fr1 = struct.unpack_from("<hh", r, 0x0C)
            in0, in1, in2 = struct.unpack_from("<HHH", r, 0x10)
            m0, m1, m2 = r[0x16], r[0x17], r[0x18]
            c_ops = struct.unpack_from("<5H", r, 0x20)
            neg_mask = r[0x2A]
            or_mask = r[0x38]
            (extra_3a,) = struct.unpack_from("<h", r, 0x3A)
            (sk3c,) = struct.unpack_from("<i", r, 0x3C)
            c_args = struct.unpack_from("<5I", r, 0x60)
            conds = tuple(
                (c_ops[k], c_args[k], bool((neg_mask >> k) & 1), bool((or_mask >> k) & 1))
                for k in range(5)
                if c_ops[k] != 0xFFFF
            )
            self.rules.append(
                RuleSec3(
                    idx=i,
                    raw=r,
                    target_code=dst,
                    alt_target=alt,
                    fr_start=fr0,
                    fr_end=fr1,
                    inps=((in0, m0), (in1, m1), (in2, m2)),
                    conds=conds,
                    neg_mask=neg_mask,
                    or_mask=or_mask,
                    extra_3a=extra_3a,
                    sk3c=sk3c,
                )
            )


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest().upper()
