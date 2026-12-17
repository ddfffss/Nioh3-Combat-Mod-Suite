#!/usr/bin/env python3
"""Modular Steam v3.0.1.0 (DLC2) package/ + mods/ core engine for v2.0.0-beta1.

Supports all 8 orthogonal combinations of (yokai_suite, katana_d12, samurai_splitstaff)
plus independent KiPulseSound / KiPulseVisual numeric recipes strictly on top of
clean Steam v3.0.1.0 vanilla files.

Invariants:
- Strictly READ-ONLY against <NIOH3_GAME_DIR>\\, Wave11_next\\,
  dist\\, and DLC2_v301/build/pkg_mods/.
- Static loose assets (YokaiMorph_V4_N2Port 22 files, Katana_D3 9 files) and DragonBlade
  research bindings are sourced from verified Phase 1 DLC2_v301/build/pkg_mods/ (never
  from mutable live mods/).
- Combo (1, 1, 1) reproduces verified Phase 1 DLC2_v301/build/pkg_mods/ bit-for-bit.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

WORKSPACE_ROOT = Path(__file__).resolve().parents[3]
DLC2_ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent

sys.path.insert(0, str(WORKSPACE_ROOT / "tools" / "research"))
sys.path.insert(0, str(WORKSPACE_ROOT / "tools" / "release" / "combat" / "audio"))
sys.path.insert(0, r"<MODDING_TOOLS_DIR>\animation")
sys.path.insert(0, str(DLC2_ROOT / "build" / "pkg_mods"))

import bounded_archives as ba
import build_audio as au
import build_pkg_mods_v301 as pm1
from nioh_assets import motion
from nioh_assets.kids import Kids, u32

V301_BASELINE_PKG = DLC2_ROOT / "baseline" / "v301_vanilla" / "package"
PHASE1_PKG = DLC2_ROOT / "build" / "pkg_mods" / "package"
PHASE1_MODS = DLC2_ROOT / "build" / "pkg_mods" / "mods"
LIVE_PKG = Path(r"<NIOH3_GAME_DIR>\package")
RC2_VISUAL_JSON = WORKSPACE_ROOT / r"dist\Nioh3_ModSuite_v1.0.0-rc2\payload\combat\visual.json"

H_IDRK = pm1.H_IDRK
STREAM_INDEX = pm1.STREAM_INDEX
FDATA_HASH = pm1.FDATA_HASH
FDATA_NAME = pm1.FDATA_NAME

# Feature-grouped custom RDB/fdata resource IDs (disjoint)
ADDED_YOKAI = (pm1.RID_BRUTE_CLIP,)
ADDED_KATANA = tuple(sorted((*pm1.RID_KATANA_CLIPS, pm1.RID_MESH, *pm1.RID_FX_CUSTOM)))
ADDED_STAFF: tuple[int, ...] = ()

# Verify exact 15-resource partition
assert tuple(sorted((*ADDED_YOKAI, *ADDED_KATANA, *ADDED_STAFF))) == pm1.ALL_ADDED_RIDS
assert not (set(ADDED_YOKAI) & set(ADDED_KATANA))

# Vanilla resource IDs patched in-place from player's package/*.fdata
KI_SOUND_RIDS = (0x8627BCDF, 0xDD2102E6)
KI_VISUAL_RIDS = (0x7F66A235, 0x025090AF, 0x887D9AB9)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def read_vanilla_idrk_slice(package_dir: Path, rdx_map: dict[int, int], rdb_map: dict, rid: int) -> dict:
    """Read raw IDRK record + uncompressed bytes for a vanilla flags=0x100000 resource."""
    slot = rdb_map[rid]
    loc = slot.location
    off, total, stream = struct.unpack_from("<IIH", loc, len(loc) - 11)
    fdata_hash = rdx_map[stream]
    fd_path = package_dir / f"0x{fdata_hash:08x}.fdata"
    with fd_path.open("rb") as f:
        f.seek(off)
        raw_idrk = f.read(total)
    assert len(raw_idrk) == total and raw_idrk[:8] == b"IDRK0000"
    rec_sz, enc_sz, dec_sz = struct.unpack_from("<3Q", raw_idrk, 8)
    nparams, ktid, kind, flags, crc, count = struct.unpack_from("<6I", raw_idrk, 32)
    assert rec_sz == total and ktid == rid and flags == 0x100000
    hdr_sz = rec_sz - enc_sz
    assert hdr_sz >= 56
    options = raw_idrk[56:hdr_sz]
    enc = memoryview(raw_idrk)[hdr_sz:]
    assert enc[-4:] == b"\x00\x00\x00\x00"
    out = bytearray()
    pos = 0
    while pos < len(enc) - 4:
        clen, = struct.unpack_from("<I", enc, pos)
        pos += 4
        chunk = zlib.decompress(enc[pos : pos + clen])
        assert len(chunk) == min(dec_sz - len(out), 16384)
        out.extend(chunk)
        pos += clen
    assert pos == len(enc) - 4 and len(out) == dec_sz
    return {
        "rid": rid,
        "stream": stream,
        "fdata_hash": fdata_hash,
        "offset": off,
        "stored": total,
        "header_size": hdr_sz,
        "type_id": kind,
        "nparams": nparams,
        "count": count,
        "options": options,
        "stored_sha256": sha256_bytes(raw_idrk),
        "raw_bytes": bytes(out),
        "raw_sha256": sha256_bytes(bytes(out)),
    }


def apply_kids_patch(
    vanilla_raw: bytes,
    span_replacements: list[tuple[int, int, bytes]],
    insertions: list[tuple[int, bytes]],
    appended_records: list[bytes],
    added_object_count: int,
) -> bytes:
    """Apply exact span replacements, sorted insertions, and tail appends to a KIDSOBJDB.

    All offsets are byte offsets inside vanilla_raw (4-byte aligned).
    Updates header +16 (object count) and +24 (byte size).
    """
    assert vanilla_raw[:8] == b"_DOK0000"
    old_count = u32(vanilla_raw, 16)
    old_len = u32(vanilla_raw, 24)
    assert old_len == len(vanilla_raw)

    # Combine span replacements and zero-length insertions into sorted non-overlapping edits
    edits: list[tuple[int, int, bytes]] = []
    for start, end, blob in span_replacements:
        assert 28 <= start <= end <= old_len and len(blob) % 4 == 0
        edits.append((start, end, blob))
    for at, blob in insertions:
        assert 28 <= at <= old_len and len(blob) % 4 == 0
        edits.append((at, at, blob))
    edits.sort(key=lambda x: (x[0], x[1]))

    out = bytearray()
    cur = 0
    for start, end, blob in edits:
        assert start >= cur, f"Overlapping KIDS edits at {start} < {cur}"
        out.extend(memoryview(vanilla_raw)[cur:start])
        out.extend(blob)
        cur = end
    out.extend(memoryview(vanilla_raw)[cur:])

    for rec in appended_records:
        out.extend(rec)
        pad = (-len(rec)) % 4
        if pad:
            out.extend(b"\x00" * pad)

    struct.pack_into("<I", out, 16, old_count + added_object_count)
    struct.pack_into("<I", out, 24, len(out))
    return bytes(out)


def merge_rdb_dynamic(v301_rdb_raw: bytes, proposed_rows: dict[int, bytes], added_rids: set[int]) -> bytes:
    """Merge any subset of replaced and inserted IDRK rows into clean v3.0.1.0 root.rdb."""
    assert v301_rdb_raw[:8] == b"_DRK0000" and u32(v301_rdb_raw, 8) == 32
    old_count = u32(v301_rdb_raw, 16)
    new_queue = sorted(added_rids)
    expected_replaced = set(proposed_rows.keys()) - added_rids

    head = bytearray(v301_rdb_raw[:32])
    struct.pack_into("<I", head, 16, old_count + len(new_queue))
    out = head
    pos = 32
    seen_count = 0
    last_k = -1
    replaced_set = set()

    for _ in range(old_count):
        h = H_IDRK.unpack_from(v301_rdb_raw, pos)
        assert h[:2] == (b"IDRK", b"0000")
        stop = (pos + h[2] + 3) & ~3
        k = h[6]
        assert k > last_k
        while new_queue and new_queue[0] < k:
            ins_k = new_queue.pop(0)
            out.extend(proposed_rows[ins_k])
            last_k = ins_k
            seen_count += 1
        assert not (new_queue and new_queue[0] == k), f"Collision on RDB key 0x{k:08X}"
        if k in proposed_rows:
            out.extend(proposed_rows[k])
            replaced_set.add(k)
        else:
            out.extend(memoryview(v301_rdb_raw)[pos:stop])
        last_k = k
        seen_count += 1
        pos = stop

    for ins_k in new_queue:
        out.extend(proposed_rows[ins_k])
        seen_count += 1

    assert pos == len(v301_rdb_raw)
    assert replaced_set == expected_replaced, f"replaced {replaced_set} != {expected_replaced}"
    assert seen_count == old_count + len(added_rids) == u32(out, 16)
    return bytes(out)


class PkgModsV2Core:
    """Extracts orthogonal v3.0.1.0 deltas & verifies all 8 combos + audio/visual recipes."""

    def __init__(self, vanilla_fdata_dir: Path = LIVE_PKG) -> None:
        self.vanilla_fdata_dir = vanilla_fdata_dir
        self.v301_rdb_raw = (V301_BASELINE_PKG / "root.rdb").read_bytes()
        self.v301_rdx_raw = (V301_BASELINE_PKG / "root.rdx").read_bytes()
        assert sha256_bytes(self.v301_rdb_raw) == pm1.PIN_V301_RDB
        assert sha256_bytes(self.v301_rdx_raw) == pm1.PIN_V301_RDX

        self.rdx_map = {idx: h for idx, flg, h in struct.iter_unpack("<hhI", self.v301_rdx_raw)}
        assert len(self.rdx_map) == STREAM_INDEX and FDATA_HASH not in set(self.rdx_map.values())
        self.v301_rdb_map = {e.resource_id: e for e in ba.rdb_entries(V301_BASELINE_PKG / "root.rdb")}

        # Read verified Phase 1 package/ outputs (read-only) to extract exact orthogonal records
        self.p1_rdb_raw = (PHASE1_PKG / "root.rdb").read_bytes()
        self.p1_rdb_map = {e.resource_id: e for e in ba.rdb_entries(PHASE1_PKG / "root.rdb")}
        self.p1_fdata = (PHASE1_PKG / FDATA_NAME).read_bytes()

        # Load the 5 vanilla KIDSOBJDBs directly from vanilla package/*.fdata
        self.van_kids: dict[int, dict] = {}
        for rid in (pm1.RID_LIB, pm1.RID_REG, pm1.RID_SCENE, pm1.RID_MASTER, pm1.RID_MODELS):
            self.van_kids[rid] = read_vanilla_idrk_slice(
                self.vanilla_fdata_dir, self.rdx_map, self.v301_rdb_map, rid
            )

        # Extract the 15 added custom assets + IDRK metadata from verified Phase 1
        self.added_assets: dict[int, dict] = {}
        for rid in pm1.ALL_ADDED_RIDS:
            slot = self.p1_rdb_map[rid]
            h = H_IDRK.unpack_from(self.p1_rdb_raw, slot.rdb_offset)
            options = self.p1_rdb_raw[slot.rdb_offset + 56 : slot.rdb_offset + h[2] - h[3]]
            payload = pm1.read_s09_fdata_resource(self.p1_rdb_map, self.p1_fdata, rid)
            self.added_assets[rid] = {
                "rid": rid,
                "feature": "yokai_suite" if rid in ADDED_YOKAI else "katana_d12",
                "type_id": h[7],
                "nparams": h[5],
                "count": h[10],
                "options": options,
                "raw_bytes": payload,
                "raw_sha256": sha256_bytes(payload),
            }

        # Extract orthogonal KIDSOBJDB delta ops for all 5 KIDSOBJDBs
        self.kids_deltas = self._extract_kids_deltas()

        # Extract v3.0.1.0 KiPulseSound + KiPulseVisual integer recipes
        self.audio_recipe, self.audio_expected = self._build_audio_recipe_v301()
        self.visual_recipe, self.visual_expected = self._build_visual_recipe_v301()

    def _extract_kids_deltas(self) -> dict:
        # 1. 0x6D011726 (samurai_splitstaff only) -> 1 span replacement on STAFF_REG_OBJ
        reg_van = self.van_kids[pm1.RID_REG]["raw_bytes"]
        reg_p1 = pm1.read_s09_fdata_resource(self.p1_rdb_map, self.p1_fdata, pm1.RID_REG)
        db_reg_van = Kids(reg_van)
        db_reg_p1 = Kids(reg_p1)
        reg_start = db_reg_van.ids[pm1.STAFF_REG_OBJ]
        reg_end = reg_start + ((len(db_reg_van.record(pm1.STAFF_REG_OBJ)) + 3) & ~3)
        reg_new = db_reg_p1.record(pm1.STAFF_REG_OBJ)
        reg_new = reg_new + bytes(-len(reg_new) % 4)
        assert apply_kids_patch(reg_van, [(reg_start, reg_end, reg_new)], [], [], 0) == reg_p1

        # 2. 0x97485E9B (katana_d12 only) -> 4 sorted 524B insertions
        scene_van = self.van_kids[pm1.RID_SCENE]["raw_bytes"]
        scene_p1 = pm1.read_s09_fdata_resource(self.p1_rdb_map, self.p1_fdata, pm1.RID_SCENE)
        db_scene_p1 = Kids(scene_p1)
        # Find exact insertion offsets in vanilla 0x97485E9B (strictly sorted by key)
        van_keys_offsets: list[tuple[int, int]] = []
        p = 28
        cnt = u32(scene_van, 16)
        for _ in range(cnt):
            sz, key = struct.unpack_from("<II", scene_van, p + 8)
            van_keys_offsets.append((key, p))
            p += (sz + 3) & ~3
        assert p == len(scene_van)
        scene_insertions: list[tuple[int, bytes]] = []
        for _, (skey, _) in sorted(pm1.SCENE_ENTRIES.items(), key=lambda kv: kv[1][0]):
            ins_at = len(scene_van)
            for vk, voff in van_keys_offsets:
                if vk > skey:
                    ins_at = voff
                    break
            rec = db_scene_p1.record(skey)
            rec = rec + bytes(-len(rec) % 4)
            scene_insertions.append((ins_at, rec))
        assert apply_kids_patch(scene_van, [], scene_insertions, [], len(scene_insertions)) == scene_p1

        # 3. 0xB290631C (katana_d12 loose only) -> pure append of 14 DragonBlade records
        b2_van = self.van_kids[pm1.RID_MODELS]["raw_bytes"]
        b2_p1 = (
            PHASE1_MODS / "DragonBlade independent model bindings (research)" / "0xb290631c.kidsobjdb"
        ).read_bytes()
        db_b2_van = Kids(b2_van)
        db_b2_p1 = Kids(b2_p1)
        b2_added_ids = list(db_b2_p1.ids)[len(db_b2_van.ids) :]
        assert len(b2_added_ids) == 14
        b2_appends = [
            db_b2_p1.record(oid) + bytes(-len(db_b2_p1.record(oid)) % 4) for oid in b2_added_ids
        ]
        assert apply_kids_patch(b2_van, [], [], b2_appends, len(b2_appends)) == b2_p1

        # 4. 0x2082AD97 (yokai_suite, katana_d12, samurai_splitstaff)
        lib_van = self.van_kids[pm1.RID_LIB]["raw_bytes"]
        lib_p1 = pm1.read_s09_fdata_resource(self.p1_rdb_map, self.p1_fdata, pm1.RID_LIB)
        assert lib_p1 == (
            PHASE1_MODS / "DragonBlade independent model bindings (research)" / "0x2082ad97.kidsobjdb"
        ).read_bytes()
        db_lib_van = Kids(lib_van)
        db_lib_p1 = Kids(lib_p1)

        def lib_span(oid: int) -> tuple[int, int, bytes]:
            st = db_lib_van.ids[oid]
            en = st + ((len(db_lib_van.record(oid)) + 3) & ~3)
            nr = db_lib_p1.record(oid)
            nr = nr + bytes(-len(nr) % 4)
            return (st, en, nr)

        lib_yokai_span = lib_span(pm1.COMMON_BANK)
        lib_katana_span = lib_span(pm1.KATANA_BANK)
        lib_katana_appends = [
            db_lib_p1.record(oid) + bytes(-len(db_lib_p1.record(oid)) % 4)
            for oid in (0xDB107001, 0xDB107002, 0xDB107003, 0xDB107004)
        ]
        lib_staff_appends = [
            db_lib_p1.record(oid) + bytes(-len(db_lib_p1.record(oid)) % 4)
            for oid in (pm1.STAFF_BANK, pm1.STAFF_AUX)
        ]
        assert (
            apply_kids_patch(
                lib_van,
                [lib_yokai_span, lib_katana_span],
                [],
                lib_katana_appends + lib_staff_appends,
                len(lib_katana_appends) + len(lib_staff_appends),
            )
            == lib_p1
        )

        # 5. 0xD14D76EF (yokai_suite, katana_d12, samurai_splitstaff) -> PURE APPEND!
        m_van = self.van_kids[pm1.RID_MASTER]["raw_bytes"]
        m_p1 = pm1.read_s09_fdata_resource(self.p1_rdb_map, self.p1_fdata, pm1.RID_MASTER)
        db_m_van = Kids(m_van)
        db_m_p1 = Kids(m_p1)
        tail_ids = list(db_m_p1.ids)[len(db_m_van.ids) :]
        assert len(tail_ids) == 93
        # Exact verified partition: [0..49]=katana (50), [50..90]=staff (38 motion + 3 blends = 41), [91..92]=yokai (2)
        m_katana_ids = tail_ids[:50]
        m_staff_ids = tail_ids[50:91]
        m_yokai_ids = tail_ids[91:]
        assert m_yokai_ids == [pm1.BRUTE_DESC, pm1.BRUTE_CLIP]
        assert m_staff_ids[-3:] == [0xFFFFE101, 0xFFFFE102, 0xFFFFE103]

        def pack_recs(ids: list[int]) -> list[bytes]:
            return [db_m_p1.record(oid) + bytes(-len(db_m_p1.record(oid)) % 4) for oid in ids]

        m_katana_recs = pack_recs(m_katana_ids)
        m_staff_recs = pack_recs(m_staff_ids)
        m_yokai_recs = pack_recs(m_yokai_ids)
        assert (
            apply_kids_patch(
                m_van,
                [],
                [],
                m_katana_recs + m_staff_recs + m_yokai_recs,
                len(m_katana_recs) + len(m_staff_recs) + len(m_yokai_recs),
            )
            == m_p1
        )

        return {
            "0x6D011726": {"staff_spans": [ (reg_start, reg_end, reg_new) ]},
            "0x97485E9B": {"katana_insertions": scene_insertions},
            "0xB290631C": {"katana_appends": b2_appends},
            "0x2082AD97": {
                "yokai_spans": [lib_yokai_span],
                "katana_spans": [lib_katana_span],
                "katana_appends": lib_katana_appends,
                "staff_appends": lib_staff_appends,
            },
            "0xD14D76EF": {
                "katana_appends": m_katana_recs,
                "staff_appends": m_staff_recs,
                "yokai_appends": m_yokai_recs,
                "katana_ids": m_katana_ids,
                "staff_ids": m_staff_ids,
                "yokai_ids": m_yokai_ids,
            },
        }

    def _build_audio_recipe_v301(self) -> tuple[dict, dict[str, str]]:
        banks = []
        expected_shas: dict[str, str] = {}
        for rid in KI_SOUND_RIDS:
            info = read_vanilla_idrk_slice(
                self.vanilla_fdata_dir, self.rdx_map, self.v301_rdb_map, rid
            )
            orig = info["raw_bytes"]
            idx = au.lookup(orig, (au.BIG, au.SMALL, au.SIGN, *au.LARGE, *au.SHORT, *au.TIPS))
            au.check_isolation(orig, idx)
            big, small, sign = [au.node(orig, idx[z]) for z in (au.BIG, au.SMALL, au.SIGN)]

            ops: list[list[int]] = []
            ops.append([big + 8, small + 8, 8])
            ops.append([big + 0x1C, 0x3F800000])
            ops.append([small + 0x1C, 0x3F4B5918])
            ops.append([sign + 0x1C, 0x3F5765AC])
            for i, z in enumerate(au.LARGE):
                target = big + 0xB8 + 0x50 * i
                ops.append([big + 0x8C + i * 4, target - big])
                ops.append([target, idx[au.BIG] + 0x280 + 0x50 * i, 0x50])
                ops.append([target + 8, small + 0xB8 + 0x48 * i + 8, 4])
                ops.append([target + 0x20, 0x3F800000])

                wt = au.node(orig, idx[z])
                src_wave, src_ch = au.SELECT[i]
                off, cnt = list(au.spans(orig, idx[au.LARGE[src_wave]]))[src_ch]
                assert cnt == 53944 and hashlib.sha256(orig[off : off + cnt]).hexdigest() == au.CHECKS[i]
                mono = au.node(orig, idx[au.SHORT[0]])
                ops.append([wt + 12, 1])
                ops.append([wt + 36, mono + 36, 68])
                ops.append([wt + 56, au.LEVELS[i][0]])
                ops.append([wt + 68, au.LEVELS[i][1]])
                ops.append([wt + 80, cnt])
                ops.append([wt + 104, off, cnt])

            # Replay recipe & verify against Phase 1 verified output
            out = bytearray(orig)
            for op in ops:
                if len(op) == 2:
                    struct.pack_into("<I", out, op[0], op[1])
                else:
                    out[op[0] : op[0] + op[2]] = orig[op[1] : op[1] + op[2]]
            rebuilt = bytes(out)
            au.verify(orig, rebuilt)
            p1_ref = (PHASE1_MODS / "ModSuite_KiPulseSound" / f"0x{rid:08X}.srsa").read_bytes()
            assert rebuilt == p1_ref, f"Audio recipe mismatch for 0x{rid:08X}"
            out_sha = sha256_bytes(rebuilt)
            expected_shas[f"0x{rid:08X}.srsa"] = out_sha
            banks.append(
                {
                    "id": rid,
                    "filename": f"0x{rid:08X}.srsa",
                    "fdata": info["fdata_hash"],
                    "offset": info["offset"],
                    "stored": info["stored"],
                    "header_size": info["header_size"],
                    "stored_sha256": info["stored_sha256"],
                    "size": len(orig),
                    "expected_sha256": out_sha,
                    "ops": ops,
                }
            )
        return {"version": 2, "target_game_version": "3.0.1.0", "banks": banks}, expected_shas

    def _build_visual_recipe_v301(self) -> tuple[dict, dict[str, str]]:
        rc2_vj = json.loads(RC2_VISUAL_JSON.read_text("utf-8"))
        rc2_ops = {entry["id"]: entry["ops"] for entry in rc2_vj["files"]}
        files = []
        expected_shas: dict[str, str] = {}
        for rid in KI_VISUAL_RIDS:
            info = read_vanilla_idrk_slice(
                self.vanilla_fdata_dir, self.rdx_map, self.v301_rdb_map, rid
            )
            orig = info["raw_bytes"]
            ops = rc2_ops[rid]
            out = bytearray(orig)
            for off, old_v, new_v in ops:
                cur, = struct.unpack_from("<I", out, off)
                assert cur == old_v, f"Visual drift 0x{rid:08X} @ {off:#x}"
                struct.pack_into("<I", out, off, new_v)
            rebuilt = bytes(out)
            p1_ref = (PHASE1_MODS / "ModSuite_KiPulseVisual" / f"0x{rid:08X}.g1e").read_bytes()
            assert rebuilt == p1_ref, f"Visual recipe mismatch for 0x{rid:08X}"
            out_sha = sha256_bytes(rebuilt)
            expected_shas[f"0x{rid:08X}.g1e"] = out_sha
            files.append(
                {
                    "id": rid,
                    "filename": f"0x{rid:08X}.g1e",
                    "fdata": info["fdata_hash"],
                    "offset": info["offset"],
                    "stored": info["stored"],
                    "header_size": info["header_size"],
                    "stored_sha256": info["stored_sha256"],
                    "size": len(orig),
                    "expected_sha256": out_sha,
                    "ops": ops,
                }
            )
        return {"version": 2, "target_game_version": "3.0.1.0", "files": files}, expected_shas

    def build_combo(self, yokai: bool, katana: bool, staff: bool) -> dict:
        """Build exact package/{root.rdb,root.rdx,0xb41fdd87.fdata} and loose KIDSOBJDBs for (y,k,s)."""
        if not (yokai or katana or staff):
            return {
                "combo": "000",
                "root_rdb": self.v301_rdb_raw,
                "root_rdx": self.v301_rdx_raw,
                "fdata": None,
                "loose_2082ad97": None,
                "loose_b290631c": None,
                "added_rids": [],
                "modified_rids": [],
            }

        added_rids: list[int] = []
        if yokai:
            added_rids.extend(ADDED_YOKAI)
        if katana:
            added_rids.extend(ADDED_KATANA)
        added_rids.sort()

        fdata = bytearray(struct.pack("<8sII", b"PDRK0000", 16, 0))
        proposed_rows: dict[int, bytes] = {}

        # 1. Added custom assets
        for rid in added_rids:
            a = self.added_assets[rid]
            at = len(fdata)
            row, blob = pm1.encode_idrk(
                rid, a["raw_bytes"], a["type_id"], a["nparams"], a["count"], a["options"], STREAM_INDEX, at
            )
            fdata.extend(blob)
            proposed_rows[rid] = row

        # 2. Modified KIDSOBJDBs (in exact Phase 1 order: LIB, REG, SCENE, MASTER)
        d = self.kids_deltas
        modified_rids: list[int] = []

        # 2a. 0x2082AD97 (always modified when any of y/k/s is True)
        lib_spans = []
        lib_appends = []
        if yokai:
            lib_spans.extend(d["0x2082AD97"]["yokai_spans"])
        if katana:
            lib_spans.extend(d["0x2082AD97"]["katana_spans"])
            lib_appends.extend(d["0x2082AD97"]["katana_appends"])
        if staff:
            lib_appends.extend(d["0x2082AD97"]["staff_appends"])
        new_lib = apply_kids_patch(
            self.van_kids[pm1.RID_LIB]["raw_bytes"], lib_spans, [], lib_appends, len(lib_appends)
        )
        modified_rids.append(pm1.RID_LIB)

        # 2b. 0x6D011726 (staff only)
        new_reg = None
        if staff:
            new_reg = apply_kids_patch(
                self.van_kids[pm1.RID_REG]["raw_bytes"], d["0x6D011726"]["staff_spans"], [], [], 0
            )
            modified_rids.append(pm1.RID_REG)

        # 2c. 0x97485E9B (katana only)
        new_scene = None
        if katana:
            ins = d["0x97485E9B"]["katana_insertions"]
            new_scene = apply_kids_patch(
                self.van_kids[pm1.RID_SCENE]["raw_bytes"], [], ins, [], len(ins)
            )
            modified_rids.append(pm1.RID_SCENE)

        # 2d. 0xD14D76EF (always modified when any of y/k/s is True)
        m_appends = []
        if katana:
            m_appends.extend(d["0xD14D76EF"]["katana_appends"])
        if staff:
            m_appends.extend(d["0xD14D76EF"]["staff_appends"])
        if yokai:
            m_appends.extend(d["0xD14D76EF"]["yokai_appends"])
        new_master = apply_kids_patch(
            self.van_kids[pm1.RID_MASTER]["raw_bytes"], [], [], m_appends, len(m_appends)
        )
        modified_rids.append(pm1.RID_MASTER)

        # Pack modified KIDSOBJDBs into stream 158
        for rid, payload in (
            (pm1.RID_LIB, new_lib),
            (pm1.RID_REG, new_reg),
            (pm1.RID_SCENE, new_scene),
            (pm1.RID_MASTER, new_master),
        ):
            if payload is None:
                continue
            vk = self.van_kids[rid]
            at = len(fdata)
            row, blob = pm1.encode_idrk(
                rid, payload, vk["type_id"], vk["nparams"], vk["count"], vk["options"], STREAM_INDEX, at
            )
            fdata.extend(blob)
            proposed_rows[rid] = row

        new_rdb = merge_rdb_dynamic(self.v301_rdb_raw, proposed_rows, set(added_rids))
        new_rdx = self.v301_rdx_raw + struct.pack("<hhI", STREAM_INDEX, -1, FDATA_HASH)

        # Loose 0xB290631C + unified loose 0x2082AD97 when katana_d12 is ON
        new_models = None
        if katana:
            b2_app = d["0xB290631C"]["katana_appends"]
            new_models = apply_kids_patch(
                self.van_kids[pm1.RID_MODELS]["raw_bytes"], [], [], b2_app, len(b2_app)
            )

        return {
            "combo": f"{int(yokai)}{int(katana)}{int(staff)}",
            "root_rdb": new_rdb,
            "root_rdx": new_rdx,
            "fdata": bytes(fdata),
            "loose_2082ad97": new_lib if katana else None,
            "loose_b290631c": new_models,
            "kids_uncompressed": {
                "0x2082AD97": new_lib,
                "0x6D011726": new_reg,
                "0x97485E9B": new_scene,
                "0xD14D76EF": new_master,
                "0xB290631C": new_models,
            },
            "added_rids": added_rids,
            "modified_rids": modified_rids,
        }


def verify_all_8_combos() -> dict:
    """Self-test all 8 combinations + 111 exact parity with Phase 1 + audio/visual recipes."""
    core = PkgModsV2Core()
    summary = {}
    p1_rdb_sha = sha256_bytes((PHASE1_PKG / "root.rdb").read_bytes())
    p1_rdx_sha = sha256_bytes((PHASE1_PKG / "root.rdx").read_bytes())
    p1_fd_sha = sha256_bytes((PHASE1_PKG / FDATA_NAME).read_bytes())

    for y in (False, True):
        for k in (False, True):
            for s in (False, True):
                res = core.build_combo(y, k, s)
                code = res["combo"]
                rdb_sha = sha256_bytes(res["root_rdb"])
                rdx_sha = sha256_bytes(res["root_rdx"])
                fd_sha = sha256_bytes(res["fdata"]) if res["fdata"] is not None else None
                fd_sz = len(res["fdata"]) if res["fdata"] is not None else 0

                if code == "000":
                    assert rdb_sha == pm1.PIN_V301_RDB
                    assert rdx_sha == pm1.PIN_V301_RDX
                    assert res["fdata"] is None
                else:
                    # Verify every KIDSOBJDB parses cleanly and has zero dangling internal refs
                    ku = res["kids_uncompressed"]
                    db_lib = Kids(ku["0x2082AD97"])
                    db_master = Kids(ku["0xD14D76EF"])
                    exp_master_added = (50 if k else 0) + (41 if s else 0) + (2 if y else 0)
                    assert len(db_master.ids) == 267798 + exp_master_added
                    exp_lib_added = (4 if k else 0) + (2 if s else 0)
                    assert len(db_lib.ids) == 4640 + exp_lib_added

                    if y:
                        c_refs = db_lib.values(pm1.COMMON_BANK, pm1.PROP_LIST)
                        assert pm1.BRUTE_DESC in c_refs and c_refs[-1] == pm1.COMMON_SENTINEL
                        assert db_master.one(pm1.BRUTE_DESC, pm1.PROP_BODY) == pm1.BRUTE_CLIP
                        assert db_master.one(pm1.BRUTE_CLIP, pm1.PROP_ASSET) == pm1.RID_BRUTE_CLIP
                    else:
                        assert pm1.BRUTE_DESC not in db_lib.values(pm1.COMMON_BANK, pm1.PROP_LIST)
                        assert pm1.BRUTE_DESC not in db_master.ids

                    if k:
                        assert ku["0x97485E9B"] is not None
                        db_sc = Kids(ku["0x97485E9B"])
                        assert len(db_sc.ids) == 6758
                        for _, (skey, ec_oid) in pm1.SCENE_ENTRIES.items():
                            assert skey in db_sc.ids and ec_oid in db_master.ids
                        assert ku["0xB290631C"] is not None and len(Kids(ku["0xB290631C"]).ids) == 76226
                    else:
                        assert ku["0x97485E9B"] is None and ku["0xB290631C"] is None

                    if s:
                        assert ku["0x6D011726"] is not None
                        db_reg = Kids(ku["0x6D011726"])
                        names = bytes(db_reg.values(pm1.STAFF_REG_OBJ, pm1.STAFF_REG_NAMES)).split(b"\0")
                        assert pm1.STAFF_NAME in names
                        assert pm1.STAFF_BANK in db_lib.ids and pm1.STAFF_AUX in db_lib.ids
                        # Verify every staff motionKey resolves in 0xD14D76EF and m=9002 has v3.0.1.0 event fix
                        for mk in db_lib.values(pm1.STAFF_BANK, pm1.PROP_LIST):
                            assert mk in db_master.ids
                        m9002_evs = db_master.values(pm1.M9002_DESC, pm1.PROP_EVENTS)
                        assert pm1.M9002_V301_EVENT in m9002_evs and pm1.M9002_OLD_EVENT not in m9002_evs
                    else:
                        assert ku["0x6D011726"] is None and pm1.STAFF_BANK not in db_lib.ids

                if code == "111":
                    assert rdb_sha == p1_rdb_sha, f"111 root.rdb mismatch: {rdb_sha} != {p1_rdb_sha}"
                    assert rdx_sha == p1_rdx_sha, f"111 root.rdx mismatch: {rdx_sha} != {p1_rdx_sha}"
                    assert fd_sha == p1_fd_sha, f"111 fdata mismatch: {fd_sha} != {p1_fd_sha}"

                summary[code] = {
                    "added": len(res["added_rids"]),
                    "modified": len(res["modified_rids"]),
                    "root_rdb_sha256": rdb_sha,
                    "root_rdx_sha256": rdx_sha,
                    "fdata_bytes": fd_sz,
                    "fdata_sha256": fd_sha,
                }
                print(
                    f"combo {code}: PASS added={len(res['added_rids']):2d} mod={len(res['modified_rids'])} "
                    f"rdb={rdb_sha[:12]} fdata={fd_sz:10d}B"
                )

    print("PASS 8/8 combos verified (111 bit-exact == Phase 1 #33/#34) + audio/visual v3.0.1.0 recipes verified!")
    return summary


if __name__ == "__main__":
    verify_all_8_combos()
