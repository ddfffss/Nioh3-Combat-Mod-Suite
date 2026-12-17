"""Resource-free regression tests. All fixtures are synthetic and non-renderable."""
import argparse
import contextlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from nioh_assets import emitter, mesh


def fixture(direct=True):
    """Sparse shape with only the fields needed for checking layout."""
    data = bytearray(0xA90 if direct else 0x11B0)
    data[:8] = b"XF1G5200"

    def words(p, *values):
        struct.pack_into(f"<{len(values)}I", data, p, *values)

    def ref(p, target):
        struct.pack_into("<i", data, p, target - p)

    layer, material, op, outer = ((0x580, 0x860, 0x800, 0x580) if direct
                                  else (0xD00, 0xFC0, 0xF70, 0x4E0))
    words(8, len(data), 9, 1, 24)
    words(0x68, 1)
    words(0xC0, len(data) - 0xC0, 0, 1, 1, 1, 0, 56, 56, 56, 56)
    ref(0x110, 0x120)
    ref(0x114, 0x350)
    ref(0x118, outer)
    words(0x120, 0x230, 0x1F0)
    ref(0x1B4, 0xC0)
    words(0x350, outer - 0x350)
    ref(0x370, outer)
    ref(0x3BC, 0xC0)
    if not direct:
        words(outer, len(data) - outer, 3, 0x162)
        ref(outer + 0x18, 0xC0)
        ref(0x720, 0xA20)
        ref(0x724, 0xA50)
        ref(0x728, 0xAD0)
        ref(0x72C, layer)
        ref(0xA6C, outer)
        ref(0xA78, 0xAD0)
        words(0xAD0, 0x230)
        ref(0xAF0, layer)
        ref(0xB3C, 0xC0)
    words(layer, len(data)-layer, 7, 0x162 if direct else 0x160)
    ref(layer + 0x14, material - 0x20)
    ref(layer + 0x18, 0xC0)
    ref(layer + 0x1C, op)
    words(layer + 0x34, 0x50, 0x80)
    words(layer + 0x8C, 256 if direct else 0xFFFFFFFF)
    words(layer + 0x210, 2 if direct else 3)
    struct.pack_into("<3f", data, layer + 0x230, 1., 2., 0.)
    words(layer + 0x23C, 0x3F800000, 0x10001, 20, 20, 0, 0, 0, 0x3F800000,
          67 if direct else 0)
    ops = emitter.DIRECT_OPS if direct else emitter.NESTED_OPS
    words(op, len(ops), *(a + (b << 16) for a, b in ops))
    words(material - 0x1C, 0x70006)
    words(material, 0x01000006 if direct else 0x01600006, 0x90,
          0x81A80006 if direct else 0x80800006, 0x40100000, 0xFFFFFFFF)
    struct.pack_into("<3f", data, material+20, 100., 100., 100.)
    if direct:
        struct.pack_into("<f", data, 0x318, 50.)
    return bytes(data)


class EmitterTests(unittest.TestCase):
    def test_nested_read_only(self):
        blob = fixture(False)
        report = emitter.summary(blob)
        self.assertEqual(report["parent_chain"], [3, 7])
        self.assertFalse(report["parent_update"])
        self.assertTrue(report["view_bit"])
        self.assertEqual(report["queue"], 6)
        with self.assertRaises(ValueError):
            emitter.bind(blob, index=2, bounds=[1, 1, 1])

    def test_two_bindings(self):
        original = fixture()
        self.assertEqual(emitter.summary(original)["translation"], [0., 0., 50.])
        previous = original
        for index, bounds, power, color in [(3, [0.125, 1., 3.75], 18, 0xFFAABBCC),
                                            (0, [0.5, 1., 0.], 17, 0xFFFFFFFF)]:
            keywords = dict(index=index, bounds=bounds, power=power, color=color)
            out = emitter.bind(previous, **keywords)
            self.assertEqual(emitter.bind(original, **keywords), out)
            self.assertEqual(len(original), len(out))
            for a, b in [(0, 0x310), (0x31C, 0x7B0), (0x7BC, 0x7DC),
                         (0x7E0, 0x860), (0x880, len(out))]:
                self.assertEqual(original[a:b], out[a:b])
            info = emitter.summary(out)
            for key, value in dict(**keywords, parent_update=True, parent_chain=[7],
                                   queue=0, scale=[100.]*3, view_bit=False,
                                   binding_required=0x787ED9A2).items():
                self.assertEqual(info[key], value)
            previous = out

    def test_structural_errors(self):
        for direct, offsets in [(True, [0, 8, 0x68, 0x598, 0x808, 0x868]),
                                (False, [0x72C, 0xA6C, 0xD18, 0xF78])]:
            src = fixture(direct)
            with self.assertRaises(ValueError):
                emitter.summary(src[:-1])
            for offset in offsets:
                broken = bytearray(src)
                broken[offset] ^= 1
                with self.subTest(offset=offset), self.assertRaises(ValueError):
                    emitter.summary(bytes(broken))

    def test_invalid_args(self):
        for key, value in [("index", -1), ("index", 65535), ("index", True),
                           ("bounds", [1]), ("bounds", [1, 0, 0]), ("bounds", [-1, 1, 1]),
                           ("bounds", [1, 1, float("nan")]), ("bounds", [1, 1, 1e99]),
                           ("color", 2**32), ("power", 23)]:
            args = dict(index=0, bounds=[1, 1, 1])
            args[key] = value
            with self.subTest(args=args), self.assertRaises(ValueError):
                emitter.bind(fixture(), **args)

    def test_cli(self):
        parser = argparse.ArgumentParser()
        emitter.register(parser.add_subparsers(required=True))

        def run(*argv):
            args = parser.parse_args(["emitter", *map(str, argv)])
            with contextlib.redirect_stdout(io.StringIO()) as stream:
                self.assertEqual(args.func(args), 0)
            return json.loads(stream.getvalue())

        with tempfile.TemporaryDirectory(dir=HERE) as folder:
            template, model, out = [Path(folder)/f for f in ("a.g1e", "b.g1em", "c.g1e")]
            template.write_bytes(fixture())
            example = json.loads((HERE.parent/"mesh"/"example.json").read_text(encoding="utf-8-sig"))
            model.write_bytes(mesh.encode(example))
            self.assertEqual(run("inspect", template)["index"], 67)
            command = ("bind", template, out, "--mesh", model, "--index")
            with self.assertRaises(ValueError):
                run(*command, 1)
            self.assertFalse(out.exists())
            report = run(*command, 0)
            self.assertEqual(report["bounds"], [0.5, 1., 0.])
            self.assertEqual(report, run("inspect", out))
            with self.assertRaises(FileExistsError):
                run(*command, 0)
            manual = Path(folder)/"manual.g1e"
            run("bind", template, manual, "--index", 0, "--bounds", 0.5, 1, 0)
            self.assertEqual(manual.read_bytes(), out.read_bytes())


if __name__ == "__main__":
    unittest.main()

