"""Synthetic fixtures only. Set NIOH3_ANIMATION_DIR to exercise both original codecs."""
import argparse
import contextlib
from dataclasses import replace
import io
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from nioh_assets import motion
from nioh_assets.kids import Kids


def packed():
    # One translation track. A deliberately nonzero timing pad tests preservation.
    return (struct.pack("<8sIf4I", b"_A2G0400", 80, 60., (4 << 18) | 2, 12, 1, 0x1234)
            + struct.pack("<IHHIHH", 1, 1, 1, 0, 0, 0xCA55) + bytes(32))


def scalar():
    data = bytearray(160)
    struct.pack_into("<8sIHHfI", data, 0, b"_A1G2400", 10, 4, 17, .25, 6)
    data[24:48] = bytes(range(24))
    struct.pack_into("<HHII", data, 48, 1, 1, 0, 1)
    struct.pack_into("<5I", data, 64, 1, 1, 2, 1, 4)
    for offset in (96, 128):
        struct.pack_into("<5f", data, offset, 0, 0, 0, 1, .25)
    return bytes(data)


def record(oid, kind, *props):
    fields = b"".join(struct.pack("<III", typ, len(vals), name) for name, vals, typ in props)
    values = b"".join(struct.pack("<I", v) for _, vals, _ in props for v in vals)
    header = struct.pack("<8s4I", b"IDOK0000", 24 + len(fields + values), oid, kind, len(props))
    return header + fields + values


def kids(*records):
    body = b"".join(records)
    return struct.pack("<8s5I", b"_DOK0000", 28, 14, len(records), 0, 28 + len(body)) + body


def bank(oid, keys, flags, typ=5):
    return record(oid, 0xD186CEEB, (0x7245DD82, keys, typ), (0x9A025F22, flags, 5))


LIB = kids(bank(17, [23, 25], [2, 3]))
MASTER = kids(record(23, 0x11A85121, (0x9E1E3953, [44], 5)),
              record(44, 0x34F2EC8B, (0x1927F731, [0xCAFE], 5)))
LOG = b"[info] Loading asset: 0x0000CAFE | Type: G1AFile (0x6FA91671)\r\n"


def invoke(*argv):
    parser = argparse.ArgumentParser()
    motion.register(parser.add_subparsers(required=True))
    args = parser.parse_args(["motion", *map(str, argv)])
    with contextlib.redirect_stdout(io.StringIO()) as out:
        code = args.func(args)
    return code, json.loads(out.getvalue())


class BindingTests(unittest.TestCase):
    def test_chain_and_real_log_shape(self):
        r = motion.bindings(Kids(LIB), bank=17, key=23, master=Kids(MASTER), ktid=0xCAFE, log=LOG)
        self.assertTrue(r["ok"] and r["mapped"] and r["bound"] and r["requested"])
        self.assertEqual((r["index"], r["bank_size"], r["companion"], r["clip"], r["ktid"]),
                         (0, 2, 2, 44, 0xCAFE))

    def test_wrong_bank_and_hidden_key_in_parallel_column(self):
        other = kids(bank(11, [23], [0]), bank(17, [45], [23]))
        r = motion.bindings(other, key=23, bank=17, master=MASTER, ktid=0xCAFE)
        self.assertTrue(r["bound"])
        self.assertFalse(r["mapped"])
        self.assertFalse(r["ok"])
        self.assertIsNone(r["requested"])

    def test_duplicate_key_missing_bank_and_wrong_kind(self):
        for db in (kids(bank(17, [23, 23], [0, 0])), kids(bank(9, [23], [1])),
                   kids(record(17, 0xFFFFFFFF, (0x7245DD82, [23], 5)))):
            self.assertFalse(motion.bindings(db, bank=17, key=23)["ok"])

    def test_wrong_type_and_malformed_arrays(self):
        for db in (kids(bank(17, [23], [0], 4)), kids(bank(17, [23], [])), LIB[:-1]):
            with self.assertRaises(ValueError):
                motion.bindings(db, bank=17, key=23)

    def test_wrong_target_and_missing_clip(self):
        for db in (MASTER, kids(record(23, 0x11A85121, (0x9E1E3953, [44], 5)))):
            r = motion.bindings(LIB, bank=17, key=23, master=db, ktid=0x1234)
            self.assertTrue(r["mapped"])
            self.assertFalse(r["bound"])
            self.assertFalse(r["ok"])
        with self.assertRaises(ValueError):
            motion.bindings(LIB, key=23, bank=17, master=MASTER)

    def test_different_assets_and_lines_do_not_count(self):
        log = (LOG.replace(b"G1AFile", b"G1EFile") + LOG.replace(b"CAFE", b"CAFEA")
               + LOG.replace(b"Loading asset", b"Loaded mod asset successfully"))
        r = motion.bindings(LIB, key=23, bank=17, ktid=0xCAFE, log=log)
        self.assertTrue(r["mapped"])
        self.assertFalse(r["requested"])
        self.assertFalse(r["ok"])

    def test_no_guessing_format_or_codec(self):
        with patch.dict(os.environ, {"NIOH3_ANIMATION_DIR": ""}):
            with self.assertRaisesRegex(ValueError, "NIOH3_ANIMATION_DIR"):
                motion.summary(packed())
            with self.assertRaisesRegex(ValueError, "动画头"):
                motion.summary(b"_A2G0500")


@unittest.skipUnless(os.environ.get("NIOH3_ANIMATION_DIR"), "需设置 NIOH3_ANIMATION_DIR")
class CodecTests(unittest.TestCase):
    def test_repack_and_summary_both_formats(self):
        for data, expected in ((packed(), ("G2A", 2, 60., 1)), (scalar(), ("G1A", None, None, 2))):
            self.assertEqual(motion.repack(data), data)
            r = motion.summary(data)
            self.assertEqual((r["format"], r["frames"], r["fps"], r["tracks"]), expected)
            self.assertTrue(r["roundtrip"])
            self.assertEqual(r["bones"], 1)
            with self.assertRaises(ValueError):
                motion.summary(data[:-1])

    def test_modified_component_survives_reparse(self):
        def adjust(clip):
            bone, = clip.bones
            a, b = bone.components
            a = replace(a, coefficients=((0., 0., 0., 1.25),))
            return replace(clip, bones=(replace(bone, components=(a, b)),))
        result = motion.repack(scalar(), edit=adjust)
        self.assertEqual(result[:108], scalar()[:108])
        self.assertEqual(struct.unpack_from("<f", result, 108)[0], 1.25)
        self.assertEqual(result[112:], scalar()[112:])
        self.assertEqual(motion.decode(result), adjust(motion.decode(scalar())))

    def test_edit_packed_positions_and_opaque_padding(self):
        codec = motion.codec_for(packed())
        expected = [(1., 0., 0.), (2., .5, 0.)]

        def animate(clip):
            return codec.canonical_linear_clip(clip.fps, {0: {1: expected}})

        result = motion.repack(packed(), edit=animate)
        clip = motion.decode(result)
        track, = clip.bones[0].tracks
        self.assertEqual([codec.evaluate_track(clip, track, f) for f in range(2)], expected)
        self.assertEqual(motion.repack(packed())[46:48], b"\x55\xca")

    def test_cli_inspect_repack_refuse_overwrite_and_check(self):
        with tempfile.TemporaryDirectory(dir=HERE) as name:
            folder = Path(name)
            src, dst = folder / "0x0000cafe.g1a", folder / "new.g1a"
            lib, master, log = folder / "库", folder / "主库", folder / "日志"
            for f, data in ((src, packed()), (lib, LIB), (master, MASTER), (log, LOG)):
                f.write_bytes(data)
            self.assertEqual(invoke("summary", src), invoke("inspect", src))
            self.assertEqual(invoke("repack", src, "--out", dst)[0], 0)
            self.assertEqual(dst.read_bytes(), packed())
            with self.assertRaises(FileExistsError):
                invoke("repack", src, "--out", dst)
            args = ["check", src, "--library", lib, "--bank", "0x11", "--master", master, "--log", log]
            self.assertEqual(invoke(*args, "--key", "23")[0], 0)
            code, report = invoke(*args, "--key", "99")
            self.assertEqual(code, 1)
            self.assertFalse(report["mapped"])
            with self.assertRaises(ValueError):
                invoke(*args, "--key", "23", "--ktid", "88")


if __name__ == "__main__":
    unittest.main()
