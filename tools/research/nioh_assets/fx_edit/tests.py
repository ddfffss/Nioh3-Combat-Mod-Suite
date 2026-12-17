"""Run in the project Blender with --background --factory-startup --disable-autoexec."""
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]))

import argparse
import json
import struct
import unittest

import bpy
from nioh_assets import fx_edit, mesh
from nioh_assets.files import new_path, sha

D12_SHA = "c59dca80347963a156c5f88e0a8518c5d98e239241b0c8541450a3c879f3078a"


def sample():
    """Three custom layers. Include signed zero, stitched strips and all RGBA byte values."""
    source = (HERE.parent / "mesh" / "example.json").read_bytes()
    model = json.loads(source)
    model["meshes"][0]["vertices"][0]["position"][1] = -0.0
    gradient = []
    for i in range(256):
        gradient.append(dict(position=[i % 2, (i // 2) / 64, -0.25, 1],
                             normal=[0.0, -0.0, 1, 0],
                             color=[i, 255-i, i * 7 % 256, i * 17 % 256],
                             uv=[i % 2, i / 256], tangent=[1, 0, 0, -1]))
    model["meshes"].append({"vertices": gradient, "indices": list(range(len(gradient)))})
    part = json.loads(source)["meshes"][0]
    part["strips"] = [[0, 1, 2], [2, 1, 3]]
    part.pop("indices")
    for v in part["vertices"]:
        v["position"][0] += 2
    model["meshes"].append(part)
    return mesh.encode(model)


def create_scene(blob):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    stats = fx_edit.create(blob)
    assert stats["ok"] and stats["sha256"] == sha(blob)
    json.dumps(stats, ensure_ascii=False, allow_nan=False)
    return stats


def save(path):
    assert not path.exists()
    result = bpy.ops.wm.save_as_mainfile(filepath=str(path), check_existing=False)
    assert "FINISHED" in result


def reopen(path):
    assert "FINISHED" in bpy.ops.wm.open_mainfile(filepath=str(path), use_scripts=False)


def obj(n=0):
    return next(x for x in bpy.context.scene.objects if x.get(fx_edit.PART) == n)


def selected_loops(data, k):
    return [loop.index for loop in data.loops if loop.vertex_index == k]


def edit():
    # Synthetic and D12 point 1 both start at game Z=0 and touch multiple faces.
    data = obj().data
    assert data.vertices[1].co.y == 0
    data.vertices[1].co.y = -1 / 4096
    colors = data.color_attributes.active_color
    colors.data[1].color_srgb = [c / 255 for c in (5, 37, 127, 219)]
    loops = selected_loops(data, 1)
    assert len(loops) > 1
    for i in loops:
        data.uv_layers.active.uv[i].vector = (0.25, 0.875)
    data.update()


def expected(blob):
    # Independent byte check. Only corresponding Z, RGBA and UV fields of point 1 may change.
    expected = bytearray(blob)
    struct.pack_into("<e", expected, 76+32+4, 1/4096)
    struct.pack_into("<4B2e", expected, 76+32+16, 5, 37, 127, 219, .25, .875)
    return bytes(expected)


class BlenderRoundtrip(unittest.TestCase):
    def exercise(self, name, blob):
        stats = create_scene(blob)
        self.assertEqual(len(bpy.context.scene.objects), stats["mesh_count"])
        self.assertEqual(len(obj().data.uv_layers), 1)
        self.assertEqual(obj().data.color_attributes.active_color.domain, "POINT")
        self.assertEqual(obj().data.color_attributes.active_color.data_type, "BYTE_COLOR")
        self.assertEqual(obj().data.attributes[fx_edit.VERTEX].domain, "POINT")
        self.assertEqual(len(obj().data.materials), 1)
        self.assertTrue(any(node.type == "VERTEX_COLOR" for node in obj().active_material.node_tree.nodes))
        original = OUT / (name + ".blend")
        save(original)
        reopen(original)
        views = [area.spaces.active for screen in bpy.data.screens
                 for area in screen.areas if area.type == "VIEW_3D"]
        self.assertTrue(any(v.shading.type == "SOLID" and v.shading.color_type == "VERTEX"
                            and v.shading.light == "FLAT" for v in views))
        unchanged, report = fx_edit.apply(blob)
        self.assertEqual(sha(unchanged), sha(blob))
        self.assertTrue(unchanged == blob)
        self.assertEqual(set(report["changed"].values()), {0})
        self.assertTrue(report["unchanged"])
        print(name, "saved/reopened byte exact", json.dumps(report, ensure_ascii=False), flush=True)
        edit()
        edited = OUT / (name + "-edited.blend")
        save(edited)
        reopen(edited)
        changed, report = fx_edit.apply(blob)
        self.assertEqual(sha(changed), sha(expected(blob)))
        self.assertTrue(changed == expected(blob))
        self.assertFalse(report["unchanged"])
        self.assertEqual(report["changed"], {"positions":1,"uv":1,"colors":1,"rounded_away_components":0})
        self.assertEqual(report["bounds_changed"], [0] if name == "sample" else [])
        print(name, "point 1 Z/RGBA/UV only", json.dumps(report, ensure_ascii=False), flush=True)

    def test_synthetic_save_and_reload(self):
        blob = sample()
        self.assertEqual(mesh.summary(blob)["mesh_count"], 3)
        self.exercise("sample", blob)

    def test_d12_save_and_reload(self):
        if not D12:
            self.skipTest("未指定已解包的自制 D12 网格")
        blob = D12.read_bytes()
        self.assertEqual(sha(blob), D12_SHA)
        self.exercise("D12", blob)


class InvalidSceneTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = sample()
        create_scene(cls.raw)
        cls.path = OUT / "failure-controls.blend"
        save(cls.path)

    def setUp(self):
        reopen(self.path)

    def test_blender_edit_mode_geometry(self):
        import bmesh
        target = obj()
        bpy.context.view_layer.objects.active = target
        target.select_set(True)
        bpy.ops.object.mode_set(mode="EDIT")
        try:
            with self.assertRaisesRegex(ValueError, "编辑模式"):
                fx_edit.apply(self.raw)
            bm = bmesh.from_edit_mesh(target.data)
            bm.verts.ensure_lookup_table()
            bm.verts[1].co.y = -1 / 4096
            uv = bm.loops.layers.uv.active
            for loop in bm.verts[1].link_loops:
                loop[uv].uv = (0.25, 0.875)
            bmesh.update_edit_mesh(target.data)
        finally:
            bpy.ops.object.mode_set(mode="OBJECT")
        wanted = bytearray(self.raw)
        struct.pack_into("<e", wanted, 76+32+4, 1/4096)
        struct.pack_into("<2e", wanted, 76+32+20, .25, .875)
        result, report = fx_edit.apply(self.raw)
        self.assertEqual(sha(result), sha(wanted))
        self.assertEqual(report["changed"]["positions"], 1)
        self.assertEqual(report["changed"]["uv"], 1)

    def test_rounding_is_reported(self):
        obj().data.vertices[1].co.x += 1 / 65536
        result, report = fx_edit.apply(self.raw)
        self.assertEqual(sha(result), sha(self.raw))
        self.assertEqual(report["changed"]["rounded_away_components"], 1)

    def test_color_corner_split(self):
        data = obj().data
        attrs = data.color_attributes
        values = [tuple(item.color_srgb) for item in attrs.active_color.data]
        attrs.remove(attrs.active_color)
        colors = attrs.new(name="Color", type="BYTE_COLOR", domain="CORNER")
        for loop in data.loops:
            colors.data[loop.index].color_srgb = values[loop.vertex_index]
        attrs.active_color_index = 0
        self.assertEqual(sha(fx_edit.apply(self.raw)[0]), sha(self.raw))
        colors.data[selected_loops(data, 1)[0]].color_srgb = (0, 0, 0, 1)
        with self.assertRaisesRegex(ValueError, "多套 顶点色"):
            fx_edit.apply(self.raw)

    def test_wrong_blob(self):
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            fx_edit.apply(expected(self.raw))

    def test_bad_key(self):
        obj().data.attributes[fx_edit.VERTEX].data[0].value = 1
        with self.assertRaisesRegex(ValueError, "编号重复"):
            fx_edit.apply(self.raw)

    def test_missing_part(self):
        bpy.data.objects.remove(obj(1), do_unlink=True)
        with self.assertRaisesRegex(ValueError, "子网格"):
            fx_edit.apply(self.raw)

    def test_duplicate_part(self):
        bpy.context.scene.collection.objects.link(obj().copy())
        with self.assertRaisesRegex(ValueError, "编号"):
            fx_edit.apply(self.raw)

    def test_transform(self):
        obj().location.x = 2
        bpy.context.view_layer.update()
        with self.assertRaisesRegex(ValueError, "物体变换"):
            fx_edit.apply(self.raw)

    def test_modifier(self):
        obj().modifiers.new(name="extra", type="SUBSURF")
        with self.assertRaisesRegex(ValueError, "修改器"):
            fx_edit.apply(self.raw)

    def test_changed_point_count(self):
        obj().data.vertices.add(1)
        with self.assertRaisesRegex(ValueError, "顶点数"):
            fx_edit.apply(self.raw)

    def test_flipped_winding(self):
        obj().data.polygons[0].flip()
        with self.assertRaisesRegex(ValueError, "绕序"):
            fx_edit.apply(self.raw)

    def test_extra_edge(self):
        data = obj().data
        data.edges.add(1)
        data.edges[-1].vertices = (0, 3)
        with self.assertRaisesRegex(ValueError, "边连接"):
            fx_edit.apply(self.raw)

    def test_missing_color(self):
        colors = obj().data.color_attributes
        colors.remove(colors.active_color)
        with self.assertRaisesRegex(ValueError, "顶点色"):
            fx_edit.apply(self.raw)

    def test_missing_uv(self):
        layers = obj().data.uv_layers
        layers.remove(layers.active)
        with self.assertRaisesRegex(ValueError, "UV"):
            fx_edit.apply(self.raw)

    def test_split_uv(self):
        data = obj().data
        i = selected_loops(data, 1)[0]
        data.uv_layers.active.uv[i].vector = (0.125, 0.25)
        with self.assertRaisesRegex(ValueError, "多套 UV"):
            fx_edit.apply(self.raw)

    def test_collapsed_geometry(self):
        data = obj().data
        data.vertices[0].co = data.vertices[1].co
        with self.assertRaisesRegex(ValueError, "退化面"):
            fx_edit.apply(self.raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--d12", type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    OUT = new_path(args.out).resolve()
    D12 = args.d12.resolve() if args.d12 else None
    OUT.mkdir(parents=True, exist_ok=False)
    print("Blender", bpy.app.version_string, "Python", sys.version, flush=True)
    suite = unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(t)
                               for t in (BlenderRoundtrip, InvalidSceneTests))
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    if not result.wasSuccessful():
        raise RuntimeError("Blender G1EM 回归失败")
