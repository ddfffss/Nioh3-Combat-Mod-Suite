#!/usr/bin/env python3
"""Independent verifier for DLC2_v301/build/pkg_mods_v2/patch_bank/.

Consumes ONLY the emitted .n3rdb, .n3kids, kipulse_audio.json, kipulse_visual.json,
and mods/ files per PATCH_FORMAT.md (§§2, 3.5, 3.6, 3.7) on top of clean Steam
v3.0.1.0 vanilla baseline files. Replays all 8 (yokai, katana, staff) combos,
validates the 0xD14D76EF 16KB zlib block-passthrough fast path, checks 0 dangling
references and 0 collisions, verifies KiPulseSound/KiPulseVisual numeric recipes,
and proves combo 111 matches verified Phase 1 (#33/#34) 1:1!
"""
from __future__ import annotations

from datetime import datetime, timezone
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

import bounded_archives as ba
import build_audio as au
from nioh_assets import motion
from nioh_assets.kids import Kids, u32

V301_BASELINE_PKG = DLC2_ROOT / "baseline" / "v301_vanilla" / "package"
PHASE1_PKG = DLC2_ROOT / "build" / "pkg_mods" / "package"
PHASE1_MODS = DLC2_ROOT / "build" / "pkg_mods" / "mods"
LIVE_PKG = Path(r"<NIOH3_GAME_DIR>\package")
ANIM_CODEC_DIR = Path(r"<MODDING_TOOLS_DIR>\animation")

H_IDRK = struct.Struct("<4s4s3Q6I")
H_N3RD = struct.Struct("<4s4I")
H_N3RD_REC = struct.Struct("<7I32s")
H_N3KD = struct.Struct("<4s5I")
H_N3KD_REC = struct.Struct("<IB3sI")

PIN_V301_RDB = "3E9D3D30752BF9C05153BABD53BE634DDA21434F081A715671FA946FFEEFAC3B"
PIN_V301_RDX = "09BB5B37327F2CEE38151704B0DB963F7E4AEEC7BA27305E7CF3A221716854B0"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def parse_n3rdb(path: Path) -> list[dict]:
    raw = path.read_bytes()
    magic, ver, count, stream_idx, fdata_hash = H_N3RD.unpack_from(raw, 0)
    assert magic == b"N3RD" and ver == 1 and stream_idx == 158 and fdata_hash == 0xB41FDD87
    pos = H_N3RD.size
    out = []
    prev_k = -1
    for _ in range(count):
        ktid, kind, nparams, cnt, opt_len, raw_sz, z_sz, raw_digest = H_N3RD_REC.unpack_from(raw, pos)
        pos += H_N3RD_REC.size
        assert ktid > prev_k
        prev_k = ktid
        options = raw[pos : pos + opt_len]
        pos += opt_len
        if z_sz > 0:
            payload = zlib.decompress(raw[pos : pos + z_sz])
            pos += z_sz
        else:
            payload = raw[pos : pos + raw_sz]
            pos += raw_sz
        assert len(payload) == raw_sz
        assert hashlib.sha256(payload).digest() == raw_digest
        out.append(
            {
                "ktid": ktid,
                "kind": kind,
                "nparams": nparams,
                "count": cnt,
                "options": options,
                "raw": payload,
            }
        )
    assert pos == len(raw)
    return out


def parse_n3kids(path: Path) -> tuple[int, int, list[tuple[int, int, bytes]]]:
    raw = path.read_bytes()
    magic, ver, target_rid, count, flags, reserved = H_N3KD.unpack_from(raw, 0)
    assert magic == b"N3KD" and ver == 1 and reserved == 0
    pos = H_N3KD.size
    recs = []
    for _ in range(count):
        oid, op, res3, rsz = H_N3KD_REC.unpack_from(raw, pos)
        pos += H_N3KD_REC.size
        assert res3 == b"\x00\x00\x00" and op in (0, 1, 2) and rsz % 4 == 0
        rec = raw[pos : pos + rsz]
        pos += rsz
        assert rec[:8] == b"IDOK0000" and u32(rec, 12) == oid
        recs.append((oid, op, rec))
    assert pos == len(raw)
    return target_rid, flags, recs


def apply_n3kids_stream(vanilla_raw: bytes, packs: list[tuple[int, int, list[tuple[int, int, bytes]]]]) -> bytes:
    """Reference C++ Nioh3ModComposer.exe KIDSOBJDB applier (replace / append / insert_sorted)."""
    assert vanilla_raw[:8] == b"_DOK0000"
    hdr_sz, ver, count, _, length = struct.unpack_from("<5I", vanilla_raw, 8)
    assert hdr_sz == 28 and length == len(vanilla_raw)

    # Walk all existing IDOK0000 records preserving exact order
    records: list[tuple[int, bytes]] = []
    id_to_pos: dict[int, int] = {}
    p = 28
    for _ in range(count):
        assert vanilla_raw[p : p + 8] == b"IDOK0000"
        sz, oid = struct.unpack_from("<II", vanilla_raw, p + 8)
        end = p + ((sz + 3) & ~3)
        id_to_pos[oid] = len(records)
        records.append((oid, vanilla_raw[p:end]))
        p = end
    assert p == length

    key_sorted = False
    for _, flags, ops in packs:
        if flags & 1:
            key_sorted = True
        for oid, op, rec in ops:
            if op == 0:  # REPLACE_EXISTING
                assert oid in id_to_pos, f"Missing object 0x{oid:08X} for REPLACE"
                records[id_to_pos[oid]] = (oid, rec)
            elif op == 1:  # APPEND_TAIL
                assert oid not in id_to_pos, f"Duplicate object 0x{oid:08X} on APPEND"
                id_to_pos[oid] = len(records)
                records.append((oid, rec))
            elif op == 2:  # INSERT_SORTED
                assert oid not in id_to_pos, f"Duplicate object 0x{oid:08X} on INSERT_SORTED"
                id_to_pos[oid] = len(records)
                records.append((oid, rec))
                key_sorted = True
            else:
                raise ValueError(f"Unknown op {op}")

    if key_sorted:
        records.sort(key=lambda kv: kv[0])

    body = b"".join(r for _, r in records)
    head = bytearray(vanilla_raw[:28])
    struct.pack_into("<I", head, 16, len(records))
    struct.pack_into("<I", head, 24, 28 + len(body))
    return bytes(head) + body


def read_raw_idrk_from_fdata(package_dir: Path, rdx_map: dict[int, int], rdb_map: dict, rid: int) -> tuple[bytes, bytes]:
    """Return (raw_idrk_bytes, uncompressed_bytes) from vanilla package/*.fdata."""
    slot = rdb_map[rid]
    off, total, stream = struct.unpack_from("<IIH", slot.location, len(slot.location) - 11)
    fd_path = package_dir / f"0x{rdx_map[stream]:08x}.fdata"
    with fd_path.open("rb") as f:
        f.seek(off)
        raw_idrk = f.read(total)
    rec_sz, enc_sz, dec_sz = struct.unpack_from("<3Q", raw_idrk, 8)
    assert rec_sz == total and u32(raw_idrk, 36) == rid and u32(raw_idrk, 44) == 0x100000
    hdr_sz = rec_sz - enc_sz
    enc = memoryview(raw_idrk)[hdr_sz:]
    out = bytearray()
    pos = 0
    while pos < len(enc) - 4:
        clen, = struct.unpack_from("<I", enc, pos)
        pos += 4
        out.extend(zlib.decompress(enc[pos : pos + clen]))
        pos += clen
    assert pos == len(enc) - 4 and len(out) == dec_sz
    return raw_idrk, bytes(out)


def verify_0xd14d76ef_block_passthrough(van_idrk: bytes, appended_recs: list[bytes], full_expected: bytes) -> None:
    """Verify the PATCH_FORMAT.md §3.5 16KB zlib block-passthrough fast path produces
    bit-exact uncompressed output when decompressed back."""
    rec_sz, enc_sz, dec_sz = struct.unpack_from("<3Q", van_idrk, 8)
    hdr_sz = rec_sz - enc_sz
    enc = memoryview(van_idrk)[hdr_sz:]
    # Scan chunk spans inside vanilla 0xD14D76EF IDRK
    chunks: list[tuple[int, int]] = []
    pos = 0
    while pos < len(enc) - 4:
        clen, = struct.unpack_from("<I", enc, pos)
        chunks.append((pos + 4, clen))
        pos += 4 + clen
    assert pos == len(enc) - 4 and len(chunks) > 2

    # 1. Decompress ONLY chunk 0 (update +16 count & +24 len) and last chunk (append tail)
    c0_off, c0_len = chunks[0]
    blk0 = bytearray(zlib.decompress(enc[c0_off : c0_off + c0_len]))
    old_cnt = u32(blk0, 16)
    old_len = u32(blk0, 24)
    assert old_len == dec_sz
    tail_blob = b"".join(appended_recs)
    new_len = old_len + len(tail_blob)
    struct.pack_into("<I", blk0, 16, old_cnt + len(appended_recs))
    struct.pack_into("<I", blk0, 24, new_len)

    cl_off, cl_len = chunks[-1]
    blk_last = zlib.decompress(enc[cl_off : cl_off + cl_len]) + tail_blob

    # 2. Assemble fast-path compressed stream: recompressed blk0 + RAW MIDDLE CHUNKS + recompressed blk_last
    fast_z = bytearray()
    z0 = zlib.compress(bytes(blk0), level=7)
    fast_z.extend(struct.pack("<I", len(z0)))
    fast_z.extend(z0)
    # Raw passthrough of chunks 1 .. len(chunks)-2 (zero decompression/recompression!)
    mid_start = chunks[1][0] - 4
    mid_end = chunks[-1][0] - 4
    fast_z.extend(enc[mid_start:mid_end])
    for i in range(0, len(blk_last), 16384):
        zl = zlib.compress(blk_last[i : i + 16384], level=7)
        fast_z.extend(struct.pack("<I", len(zl)))
        fast_z.extend(zl)
    fast_z.extend(b"\x00\x00\x00\x00")

    # 3. Decompress fast_z and assert 100% bit-exact equality with full_expected!
    decomp = bytearray()
    p = 0
    while p < len(fast_z) - 4:
        n, = struct.unpack_from("<I", fast_z, p)
        p += 4
        decomp.extend(zlib.decompress(fast_z[p : p + n]))
        p += n
    assert p == len(fast_z) - 4 and bytes(decomp) == full_expected


def encode_idrk(ktid: int, raw: bytes, kind: int, nparams: int, count: int, options: bytes, fdata_off: int) -> tuple[bytes, bytes]:
    z = bytearray()
    for i in range(0, len(raw), 16384):
        c = zlib.compress(raw[i : i + 16384], level=7)
        z.extend(struct.pack("<I", len(c)))
        z.extend(c)
    z.extend(b"\x00\x00\x00\x00")
    zb = bytes(z)
    meta_len = 56 + len(options)
    entry = H_IDRK.pack(
        b"IDRK", b"0000", meta_len + len(zb), len(zb), len(raw),
        nparams, ktid, kind, 0x100000, zlib.crc32(zb), count,
    )
    anchor = struct.pack("<HIIHB", 0x401, fdata_off, len(entry) + len(options) + len(zb), 158, 0)
    rdb_row = (
        H_IDRK.pack(
            b"IDRK", b"0000", meta_len + 13, 13, len(raw),
            nparams, ktid, kind, 0x120000, 0, count,
        )
        + options
        + anchor
    )
    fdata_blob = entry + options + zb
    return rdb_row + bytes(-len(rdb_row) % 4), fdata_blob + bytes(-len(fdata_blob) % 16)


def merge_rdb(v301_rdb_raw: bytes, proposed_rows: dict[int, bytes], added_rids: set[int]) -> bytes:
    old_count = u32(v301_rdb_raw, 16)
    new_queue = sorted(added_rids)
    head = bytearray(v301_rdb_raw[:32])
    struct.pack_into("<I", head, 16, old_count + len(new_queue))
    out = head
    pos = 32
    last_k = -1
    for _ in range(old_count):
        h = H_IDRK.unpack_from(v301_rdb_raw, pos)
        stop = (pos + h[2] + 3) & ~3
        k = h[6]
        assert k > last_k
        while new_queue and new_queue[0] < k:
            ins_k = new_queue.pop(0)
            out.extend(proposed_rows[ins_k])
            last_k = ins_k
        assert not (new_queue and new_queue[0] == k)
        out.extend(proposed_rows[k] if k in proposed_rows else memoryview(v301_rdb_raw)[pos:stop])
        last_k = k
        pos = stop
    for ins_k in new_queue:
        out.extend(proposed_rows[ins_k])
    assert pos == len(v301_rdb_raw)
    return bytes(out)


def main() -> int:
    bank_dir = HERE / "patch_bank"
    pkg_dir = bank_dir / "pkg"
    mods_dir = bank_dir / "mods"
    mf = json.loads((HERE / "pkg_mods_v2_manifest.json").read_text("utf-8"))

    # 1. Verify every file in patch_bank/ matches pkg_mods_v2_manifest.json 1:1 & zero banned files
    disk_files = sorted(p.relative_to(bank_dir).as_posix() for p in bank_dir.rglob("*") if p.is_file())
    assert set(disk_files) == set(mf["packs"].keys()), f"Disk vs manifest diff: {set(disk_files) ^ set(mf['packs'].keys())}"
    for rel, rec in sorted(mf["packs"].items()):
        assert "14ef2b85" not in rel.lower(), f"Banned retired clip present: {rel}"
        p = bank_dir / rel
        data = p.read_bytes()
        assert len(data) == rec["size_bytes"] and sha256_bytes(data) == rec["sha256"]
    print(f"PASS manifest integrity: {len(disk_files)}/{len(disk_files)} bank files verified 1:1 (0 banned files)")

    # 2. Load vanilla v3.0.1.0 baseline + 5 vanilla KIDSOBJDBs
    v301_rdb_raw = (V301_BASELINE_PKG / "root.rdb").read_bytes()
    v301_rdx_raw = (V301_BASELINE_PKG / "root.rdx").read_bytes()
    assert sha256_bytes(v301_rdb_raw) == PIN_V301_RDB and sha256_bytes(v301_rdx_raw) == PIN_V301_RDX
    rdx_map = {idx: h for idx, _, h in struct.iter_unpack("<hhI", v301_rdx_raw)}
    rdb_map = {e.resource_id: e for e in ba.rdb_entries(V301_BASELINE_PKG / "root.rdb")}

    van_idrks: dict[int, bytes] = {}
    van_raws: dict[int, bytes] = {}
    van_meta: dict[int, tuple] = {}
    for rid in (0x2082AD97, 0x6D011726, 0x97485E9B, 0xD14D76EF, 0xB290631C):
        raw_idrk, raw_dec = read_raw_idrk_from_fdata(LIVE_PKG, rdx_map, rdb_map, rid)
        van_idrks[rid] = raw_idrk
        van_raws[rid] = raw_dec
        slot = rdb_map[rid]
        h = H_IDRK.unpack_from(v301_rdb_raw, slot.rdb_offset)
        opts = v301_rdb_raw[slot.rdb_offset + 56 : slot.rdb_offset + h[2] - h[3]]
        van_meta[rid] = (h[7], h[5], h[10], opts)

    # 3. Parse all .n3rdb & .n3kids packs independently
    assets_y = parse_n3rdb(pkg_dir / "assets_yokai.n3rdb")
    assets_k = parse_n3rdb(pkg_dir / "assets_katana_d12.n3rdb")
    assert len(assets_y) == 1 and assets_y[0]["ktid"] == 0x2BAA612D
    assert motion.decode(assets_y[0]["raw"], codec=ANIM_CODEC_DIR).frame_count == 68
    assert len(assets_k) == 14

    k_lib_y = parse_n3kids(pkg_dir / "kids_2082ad97_yokai.n3kids")
    k_lib_k = parse_n3kids(pkg_dir / "kids_2082ad97_katana.n3kids")
    k_lib_s = parse_n3kids(pkg_dir / "kids_2082ad97_staff.n3kids")
    k_reg_s = parse_n3kids(pkg_dir / "kids_6d011726_staff.n3kids")
    k_scn_k = parse_n3kids(pkg_dir / "kids_97485e9b_katana.n3kids")
    k_mst_k = parse_n3kids(pkg_dir / "kids_d14d76ef_katana.n3kids")
    k_mst_s = parse_n3kids(pkg_dir / "kids_d14d76ef_staff.n3kids")
    k_mst_y = parse_n3kids(pkg_dir / "kids_d14d76ef_yokai.n3kids")
    k_mdl_k = parse_n3kids(pkg_dir / "kids_b290631c_katana.n3kids")

    # 4. Replay ALL 8 combinations from .n3rdb/.n3kids ONLY + verify 0xD14D76EF fast path + verify 111 == Phase 1!
    p1_rdb_sha = sha256_bytes((PHASE1_PKG / "root.rdb").read_bytes())
    p1_rdx_sha = sha256_bytes((PHASE1_PKG / "root.rdx").read_bytes())
    p1_fd_sha = sha256_bytes((PHASE1_PKG / "0xb41fdd87.fdata").read_bytes())

    combo_results = {}
    for y in (False, True):
        for k in (False, True):
            for s in (False, True):
                code = f"{int(y)}{int(k)}{int(s)}"
                if not (y or k or s):
                    combo_results[code] = {"vanilla": True, "root_rdb_sha256": PIN_V301_RDB, "root_rdx_sha256": PIN_V301_RDX}
                    continue

                active_assets = []
                if y:
                    active_assets.extend(assets_y)
                if k:
                    active_assets.extend(assets_k)
                active_assets.sort(key=lambda a: a["ktid"])

                # Apply KIDS packs in exact PATCH_FORMAT.md §3.5 order
                lib_packs = [p for cond, p in ((k, k_lib_k), (s, k_lib_s), (y, k_lib_y)) if cond]
                new_lib = apply_n3kids_stream(van_raws[0x2082AD97], lib_packs)

                new_reg = apply_n3kids_stream(van_raws[0x6D011726], [k_reg_s]) if s else None
                new_scn = apply_n3kids_stream(van_raws[0x97485E9B], [k_scn_k]) if k else None

                mst_packs = [p for cond, p in ((k, k_mst_k), (s, k_mst_s), (y, k_mst_y)) if cond]
                new_mst = apply_n3kids_stream(van_raws[0xD14D76EF], mst_packs)

                # Verify 16KB block-passthrough fast path on 0xD14D76EF!
                mst_appended_bytes = [rec for _, _, ops in mst_packs for _, _, rec in ops]
                verify_0xd14d76ef_block_passthrough(van_idrks[0xD14D76EF], mst_appended_bytes, new_mst)

                new_mdl = apply_n3kids_stream(van_raws[0xB290631C], [k_mdl_k]) if k else None

                # Cross-reference checks across rebuilt KIDSOBJDBs
                db_lib = Kids(new_lib)
                db_mst = Kids(new_mst)
                if y:
                    assert 0x5BC7C0B0 in db_lib.values(0x473B0BBE, 0x7245DD82)
                    assert db_mst.one(0x5BC7C0B0, 0x9E1E3953) == 0x97FE10D5
                    assert db_mst.one(0x97FE10D5, 0x1927F731) == 0x2BAA612D
                if k:
                    assert len(Kids(new_scn).ids) == 6758
                    assert len(Kids(new_mdl).ids) == 76226
                    assert all(x in db_mst.ids for x in (0x95CE955B, 0xE02AB524, 0xEC172A02, 0xA0AC83C1))
                if s:
                    assert b"CP_HUMAN_STAFF_S" in bytes(Kids(new_reg).values(0x61AD16CF, 0x4D269345)).split(b"\0")
                    for mk in db_lib.values(0xCC5B075F, 0x7245DD82):
                        assert mk in db_mst.ids
                    evs = db_mst.values(0xACFCB66E, 0xE1773A02)
                    assert 0xC607F75E in evs and 0xD45A7832 not in evs

                # For combo 111, also build complete RDB/RDX/FDATA and assert 100% SHA-256 parity with Phase 1!
                extra_info = {}
                if code == "111":
                    fdata = bytearray(struct.pack("<8sII", b"PDRK0000", 16, 0))
                    proposed = {}
                    for a in active_assets:
                        row, blob = encode_idrk(a["ktid"], a["raw"], a["kind"], a["nparams"], a["count"], a["options"], len(fdata))
                        fdata.extend(blob)
                        proposed[a["ktid"]] = row
                    for rid, payload in ((0x2082AD97, new_lib), (0x6D011726, new_reg), (0x97485E9B, new_scn), (0xD14D76EF, new_mst)):
                        kind, nparams, cnt, opts = van_meta[rid]
                        row, blob = encode_idrk(rid, payload, kind, nparams, cnt, opts, len(fdata))
                        fdata.extend(blob)
                        proposed[rid] = row
                    new_rdb = merge_rdb(v301_rdb_raw, proposed, {a["ktid"] for a in active_assets})
                    new_rdx = v301_rdx_raw + struct.pack("<hhI", 158, -1, 0xB41FDD87)
                    assert sha256_bytes(new_rdb) == p1_rdb_sha
                    assert sha256_bytes(new_rdx) == p1_rdx_sha
                    assert sha256_bytes(bytes(fdata)) == p1_fd_sha
                    assert new_lib == (PHASE1_MODS / "DragonBlade independent model bindings (research)" / "0x2082ad97.kidsobjdb").read_bytes()
                    assert new_mdl == (PHASE1_MODS / "DragonBlade independent model bindings (research)" / "0xb290631c.kidsobjdb").read_bytes()
                    extra_info["phase1_bit_exact"] = True
                    extra_info["root_rdb_sha256"] = p1_rdb_sha
                    extra_info["fdata_sha256"] = p1_fd_sha

                combo_results[code] = {
                    "added_assets": len(active_assets),
                    "lib_objects": len(db_lib.ids),
                    "master_objects": len(db_mst.ids),
                    "fast_path_0xd14d76ef_ok": True,
                    **extra_info,
                }
                print(f"PASS combo {code}: assets={len(active_assets):2d} lib={len(db_lib.ids)} master={len(db_mst.ids)} fast_path=OK")

    # 5. Replay kipulse_audio.json & kipulse_visual.json independently from vanilla package/*.fdata!
    audio_doc = json.loads((pkg_dir / "kipulse_audio.json").read_text("utf-8"))
    assert audio_doc["version"] == 1 and len(audio_doc["banks"]) == 2
    for b in audio_doc["banks"]:
        _, orig = read_raw_idrk_from_fdata(LIVE_PKG, rdx_map, rdb_map, b["id"])
        assert len(orig) == b["size"] and sha256_bytes(orig) == b["vanilla_sha256"]
        out = bytearray(orig)
        for op in b["ops"]:
            if len(op) == 2:
                struct.pack_into("<I", out, op[0], op[1])
            elif len(op) == 3:
                out[op[0] : op[0] + op[2]] = orig[op[1] : op[1] + op[2]]
            else:
                raise ValueError(f"Invalid audio op {op}")
        res = bytes(out)
        au.verify(orig, res)
        assert sha256_bytes(res) == b["result_sha256"]
        assert res == (PHASE1_MODS / "ModSuite_KiPulseSound" / f"0x{b['id']:08X}.srsa").read_bytes()
    print("PASS kipulse_audio.json: 2/2 .srsa banks rebuilt from vanilla == Phase 1 1:1 & au.verify() PASS")

    visual_doc = json.loads((pkg_dir / "kipulse_visual.json").read_text("utf-8"))
    assert visual_doc["version"] == 1 and len(visual_doc["files"]) == 3
    for f in visual_doc["files"]:
        _, orig = read_raw_idrk_from_fdata(LIVE_PKG, rdx_map, rdb_map, f["id"])
        assert len(orig) == f["size"] and sha256_bytes(orig) == f["vanilla_sha256"]
        out = bytearray(orig)
        for off, old_v, new_v in f["ops"]:
            assert u32(out, off) == old_v
            struct.pack_into("<I", out, off, new_v)
        res = bytes(out)
        assert sha256_bytes(res) == f["result_sha256"]
        assert res == (PHASE1_MODS / "ModSuite_KiPulseVisual" / f"0x{f['id']:08X}.g1e").read_bytes()
    print("PASS kipulse_visual.json: 3/3 .g1e files rebuilt from vanilla == Phase 1 1:1")

    # 6. Verify static mods/ folders match Phase 1 1:1
    for folder, count in (("Katana_D3", 9), ("YokaiMorph_V4_N2Port", 22)):
        files = sorted(p.name for p in (mods_dir / folder).iterdir() if p.is_file())
        assert len(files) == count
        for name in files:
            assert (mods_dir / folder / name).read_bytes() == (PHASE1_MODS / folder / name).read_bytes()
    print("PASS static mods/: Katana_D3 (9) + YokaiMorph_V4_N2Port (22) match Phase 1 1:1 (0x14EF2B85.g1a absent)")

    report = {
        "verified": True,
        "verified_at_utc": datetime.now(timezone.utc).isoformat(),
        "bank_files_verified": len(disk_files),
        "pkg_total_bytes": mf["pkg_total_bytes"],
        "mods_total_bytes": mf["mods_total_bytes"],
        "combos_verified": combo_results,
        "kipulse_audio_verified": True,
        "kipulse_visual_verified": True,
        "phase1_111_bit_exact": True,
        "banned_0x14ef2b85_absent": True,
    }
    (HERE / "verification_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("ALL pkg_mods_v2 INDEPENDENT VERIFICATION CHECKS PASSED!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
