"""Independent tests for ME1G1000. All files are local to this directory."""
from pathlib import Path
import argparse
import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))
from nioh_assets import mesh

SAMPLE = HERE / "example.json"


def model():
    return json.loads(SAMPLE.read_bytes())


def invoke(*argv):
    parser = argparse.ArgumentParser()
    mesh.register(parser.add_subparsers(required=True))
    args = parser.parse_args(["mesh", *map(str, argv)])
    with contextlib.redirect_stdout(io.StringIO()) as out:
        code = args.func(args)
    return code, json.loads(out.getvalue())


class CodecTests(unittest.TestCase):
    def test_external_layout(self):
        src = model()
        blob = mesh.encode(src)
        # Independent literal stream declaration and first vertex, not the codec constants.
        self.assertEqual(blob[:76], b"ME1G1000" + bytes.fromhex(
            "01000000 01000100 05000000 01000000 0b000000 01000800 0b000300 "
            "01001000 0d000a00 01001400 0a000500 01001800 0b000600 04000000 "
            "20000000 04000000 02000000"))
        self.assertEqual(blob[76:108], bytes.fromhex(
            "00b80000 0000003c 00000000 003c0000 4080ffff 00000000 003c0000 0000003c"))
        self.assertEqual(struct.unpack_from("<10I", blob, len(blob)-40), (0,1,2,3, 0,4,0,4,0,4))
        self.assertEqual(mesh.read(blob), src)
        report = mesh.summary(blob)
        self.assertEqual((report["ok"], report["roundtrip"], report["bytes"]), (True, True, 244))
        self.assertEqual(report["sha256"], "503b207a7d65f618ddcf3ab49b636c2dfdc505943f40269355d4e56e9a675e6d")
        part = report["meshes"][0]
        self.assertEqual(part["bounds"], [.5, 1, 0])
        self.assertEqual(part["color_min"], [64,128,255,0])
        self.assertEqual(part["color_max"], [255]*4)
        self.assertEqual(part["uv_min"], [0,0])
        self.assertEqual(part["uv_max"], [1,1])

    def test_submesh_local_indices(self):
        src = model()
        src["meshes"] *= 7
        blob = mesh.encode(src)
        report = mesh.summary(blob)
        self.assertTrue(report["ok"])
        self.assertEqual([report[k] for k in ("mesh_count","vertex_count","index_count","triangle_count")],
                         [7,28,28,14])
        self.assertEqual(struct.unpack_from("<6I",blob,len(blob)-24),(0,4,24,4,24,4))
        self.assertEqual(struct.unpack_from("<4I",blob,76+32*28+24*4),(24,25,26,27))
        self.assertEqual(mesh.read(blob),src)

    def test_global_indices_are_32_bit(self):
        src = model()
        part = src["meshes"][0]
        # An independently valid second submesh with all global indices above 65535.
        first = {"vertices": part["vertices"] * 16384,
                 "strips": [list(range(i, i + 4)) for i in range(0, 65536, 4)]}
        blob = mesh.encode({"format":mesh.FORMAT, "meshes":[first,part]})
        self.assertEqual(struct.unpack_from("<4I",blob,len(blob)-48-16), (65536,65537,65538,65539))
        self.assertEqual(mesh.read(blob)["meshes"][1],part)
        with self.assertRaises(ValueError):
            mesh.encode({"format":mesh.FORMAT,"meshes":[part]*65536})

    def test_half_precision_and_signed_zero(self):
        src = model()
        v = src["meshes"][0]["vertices"][0]
        v["position"][:3] = [-.1, -0.0, 0.000000059604644775390625]
        v["tangent"][3] = -1
        v["uv"] = [-.25, 2.5]
        blob = mesh.encode(src)
        reloaded = json.loads(json.dumps(mesh.read(blob), allow_nan=False))
        self.assertEqual(mesh.encode(reloaded), blob)
        self.assertEqual(blob[78:82], b"\x00\x80\x01\x00")
        self.assertEqual(mesh.summary(blob)["meshes"][0]["xyz_min"][0], -.25)
        self.assertEqual(reloaded["meshes"][0]["vertices"][0]["position"][0], -.0999755859375)

    def test_strip_parity_on_odd_and_even_joins(self):
        part = model()["meshes"][0]
        part.pop("indices")
        part["strips"] = [[0,1,2], [2,1,3], [0,1,2,3], [2,1,3]]
        blob = mesh.encode({"format":mesh.FORMAT,"meshes":[part]})
        ix = mesh.read(blob)["meshes"][0]["indices"]
        self.assertEqual(list(mesh.triangles(ix)), [(0,1,2),(2,1,3),(0,1,2),(3,2,1),(2,1,3)])
        report = mesh.summary(blob)
        self.assertTrue(report["ok"])
        self.assertEqual(report["meshes"][0]["stitches"], 14)
        self.assertEqual(mesh.encode(mesh.read(blob)),blob)

    def test_bad_geometry_is_measured_after_half_rounding(self):
        src = model()
        part = src["meshes"][0]
        part["indices"] = [1,0,3,2]
        r = mesh.summary(mesh.encode(src))
        self.assertFalse(r["ok"])
        self.assertTrue(r["roundtrip"])
        self.assertEqual(r["meshes"][0]["winding_issues"], 2)
        part["indices"] = [0,1,2]
        part["vertices"][0]["position"][:3] = [.500001,0,0]
        r = mesh.summary(mesh.encode(src))["meshes"][0]
        self.assertEqual((r["degenerate"],r["unused_vertices"],r["stitches"]),(1,1,0))
        self.assertFalse(r["ok"])

    def test_basis_and_unused_vertices(self):
        src = model()
        v = src["meshes"][0]["vertices"][0]
        v["tangent"] = [0,0,1,1]
        r = mesh.summary(mesh.encode(src))["meshes"][0]
        self.assertFalse(r["ok"])
        self.assertEqual(r["orthogonality_error"],1)
        v["tangent"] = [2,0,0,1]
        r = mesh.summary(mesh.encode(src))["meshes"][0]
        self.assertFalse(r["ok"])
        self.assertEqual(r["tangent_length_error"],1)
        src["meshes"][0]["indices"] = [0,1,1,2,2,3]
        r = mesh.summary(mesh.encode(src))["meshes"][0]
        self.assertEqual(r["triangle_count"],0)
        self.assertFalse(r["ok"])

    def test_bad_source(self):
        bad = [None, {}, {"format":mesh.FORMAT,"meshes":[]}]
        for key,value in (("normal",[0,0,1,1]),("position",[1,0,0]),("position",[66000,0,0,1]),
                          ("tangent",[1,0,0,0]),("color",[256,1,2,3]),("color",[255.0,1,2,3]),
                          ("uv",[float("nan"),1]),("uv",[0,float("inf")])):
            src = model()
            src["meshes"][0]["vertices"][0][key] = value
            bad.append(src)
        for ix in (None, [-1,1,2], [1,2,4], [True,2,3], [0,1]):
            src = model()
            src["meshes"][0]["indices"] = ix
            bad.append(src)
        for n,src in enumerate(bad):
            with self.subTest(case=n), self.assertRaises(ValueError):
                mesh.encode(src)

    def test_bad_stream(self):
        src = model()
        src["meshes"] *= 2
        blob = mesh.encode(src)
        for cut in (0, 75, len(blob)-1):
            with self.subTest(cut=cut), self.assertRaises(ValueError):
                mesh.read(blob[:cut])
        with self.assertRaises(ValueError):
            mesh.read(blob+b"\0")
        # A global index into the preceding submesh must not silently cross the draw boundary.
        for at, val in ((0,0), (12,2), (24,0), (64,16), (72,1), (76,0x7c00),
                        (76+8*32+4*4,3), (-24,1), (-20,3), (-16,0), (-12,3), (-8,0), (-4,3)):
            b = bytearray(blob)
            struct.pack_into("<I",b,at,val)
            with self.subTest(offset=at), self.assertRaises(ValueError):
                mesh.read(bytes(b))


class CommandTests(unittest.TestCase):
    def test_roundtrip_commands_and_refuse_overwrite(self):
        with tempfile.TemporaryDirectory(dir=HERE) as name:
            folder = Path(name)
            a, b, j = folder/"样本.g1em", folder/"再编.g1em", folder/"源.json"
            rc, report = invoke("import", SAMPLE, a)
            self.assertEqual(rc,0)
            self.assertEqual(invoke("inspect",a),(0,report))
            self.assertEqual(invoke("export",a,j),(0,report))
            self.assertEqual(json.loads(j.read_bytes()),model())
            self.assertEqual(invoke("import",j,b),(0,report))
            self.assertEqual(a.read_bytes(),b.read_bytes())
            with self.assertRaises(FileExistsError):
                invoke("import", SAMPLE, a)
            self.assertEqual(a.read_bytes(),b.read_bytes())

    def test_import_never_publishes_invalid_geometry(self):
        with tempfile.TemporaryDirectory(dir=HERE) as name:
            folder = Path(name)
            a, j = folder/"bad.g1em", folder/"bad.json"
            src = model()
            src["meshes"][0]["indices"] = [1,0,3,2]
            j.write_text(json.dumps(src),encoding="utf-8")
            rc, result = invoke("import",j,a)
            self.assertEqual(rc,1)
            self.assertFalse(result["ok"])
            self.assertFalse(a.exists())


if __name__ == "__main__":
    unittest.main()
