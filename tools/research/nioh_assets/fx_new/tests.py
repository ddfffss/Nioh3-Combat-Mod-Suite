"""Blender background regression and original four-layer orbital blossom sample."""
from math import cos, sin, tau
from pathlib import Path
import sys
import unittest

import bpy

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from nioh_assets import fx_new, mesh
from nioh_assets.files import new_path, write_new

NAMES = ["Star", "Halo", "Petals", "Rays"]


def object_with_uv(name, points, faces, palette, uvs=None):
    data = bpy.data.meshes.new(name)
    data.from_pydata(points, [], faces)
    data.update()
    layer = data.uv_layers.new(name="UVMap")
    for i, loop in enumerate(data.loops):
        x, y, _ = points[loop.vertex_index]
        layer.uv[i].vector = uvs[i] if uvs else (.5+x/3, .5+y/3)
    if palette:
        colors = data.color_attributes.new(name="Color", type="BYTE_COLOR", domain="POINT")
        for c, value in zip(colors.data, palette):
            c.color_srgb = [v/255 for v in value]
    obj = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(obj)
    return obj


def blossom():
    # A raised eight-point gold star.
    pts = [(0., 0., .18)]
    colors = [(255, 255, 238, 255)]
    for i in range(16):
        a = i*tau/16
        r = (.67, .21, .46, .21)[i % 4]
        pts.append((r*cos(a), r*sin(a), .04))
        colors.append((255, 150, 43, 210) if i % 2 == 0 else (255, 238, 152, 255))
    object_with_uv("Star", pts, [(0, i+1, 1+(i+1)%16) for i in range(16)], colors)

    # A continuous rippling ribbon, split only in UV at the closing edge.
    pts, faces, colors, uv = [], [], [], []
    count = 48
    for i in range(count):
        a = tau*i/count
        r = .98 + .08*cos(4*a)
        for side in (-1, 1):
            radius = r + side*(.056 + .034*sin(4*a))
            pts.append((radius*cos(a), radius*sin(a), .16*sin(2*a)))
        colors.extend([(122, 245, 255, 244), (30, 94, 255, 96)])
        j = 2*((i+1)%count)
        faces.append((2*i, 2*i+1, j+1, j))
        uv.extend([(i/count, 0), (i/count, 1), ((i+1)/count, 1), ((i+1)/count, 0)])
    halo = object_with_uv("Halo", pts, faces, colors, uv)
    for p in halo.data.polygons:
        p.use_smooth = True

    # Eight curved petals with raised veins and eight orbiting diamonds.
    for name in ("Petals", "Rays"):
        pts, faces, colors = [], [], []
        for i in range(8):
            a = tau*(i+.5)/8
            start = len(pts)
            if name == "Petals":
                outline = [(.28, -.02, .0), (.6, -.124, .0), (.86, .106, .08), (.55, .1, .0)]
                colors.extend([(236, 239, 255, 255), (170, 88, 247, 158),
                               (84, 177, 255, 198), (241, 150, 232, 224)])
            else:
                outline = [(1.09, 0., 0.), (1.21, -.047, .06), (1.4, 0., 0.), (1.21, .047, .06)]
                colors.extend([(255, 212, 85, 248), (255, 245, 184, 255),
                               (255, 142, 64, 80), (255, 245, 184, 255)])
            pts.extend((x*cos(a)-y*sin(a), x*sin(a)+y*cos(a), z) for x, y, z in outline)
            faces.append(tuple(range(start, start+4)))
        object_with_uv(name, pts, faces, colors)


def setup_preview():
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.render.resolution_x = scene.render.resolution_y = 768
    scene.render.resolution_percentage = 100
    scene.view_settings.view_transform = "Standard"
    scene.world = bpy.data.worlds.new("Midnight")
    scene.world.color = (.009, .015, .034)
    camera = bpy.data.cameras.new("Top")
    camera.type = "ORTHO"
    camera.ortho_scale = 3.2
    scene.camera = bpy.data.objects.new("Top", camera)
    scene.collection.objects.link(scene.camera)
    scene.camera.location.z = 5
    for name in NAMES:
        colors = bpy.data.objects[name].data.color_attributes
        colors.active_color = colors["Color"]
        colors.render_color_index = colors.active_color_index

    def shade(s):
        s.light = "FLAT"
        s.color_type = "VERTEX"
        s.background_type = "WORLD"
        s.show_object_outline = False

    shade(scene.display.shading)
    for area in bpy.context.screen.areas:
        if area.type == "VIEW_3D":
            view = area.spaces.active
            view.shading.type = "SOLID"
            shade(view.shading)
            view.overlay.show_overlays = False
            view.region_3d.view_perspective = "ORTHO"
            view.region_3d.view_location = (0, 0, 0)
            view.region_3d.view_rotation = (1, 0, 0, 0)
            view.region_3d.view_distance = 5.2


def plane(name):
    return object_with_uv(name, [(0,0,0), (1,0,0), (1,1,0), (0,1,0)],
                          [(0,1,2), (0,2,3)], [], [(0,0), (1,0), (1,1), (0,0), (1,1), (0,1)])


def vertices(name):
    return mesh.read(fx_new.build([name])[0])["meshes"][0]["vertices"]


class Regression(unittest.TestCase):
    def test_order_and_seam(self):
        blob, report = fx_new.build(NAMES[::-1])
        self.assertEqual([x["name"] for x in report["meshes"]], NAMES[::-1])
        self.assertEqual([x["triangle_count"] for x in report["meshes"]], [16, 16, 96, 16])
        self.assertEqual(blob, mesh.encode(mesh.read(blob)))
        ring = mesh.read(blob)["meshes"][2]["vertices"]
        first = next(v for v in ring if v["uv"] == [0, 0])
        last = next(v for v in ring if v["uv"] == [1, 0])
        self.assertEqual(first["position"], last["position"])
        self.assertEqual(first["color"], [122, 245, 255, 244])

    def test_world_and_mirror(self):
        obj = plane("Mirror")
        obj.location = (1, 2, 3)
        obj.scale = (-2, 3, 1)
        blob, info = fx_new.build(["Mirror"])
        part = mesh.read(blob)["meshes"][0]
        self.assertTrue(info["meshes"][0]["mirrored"])
        self.assertEqual(list(mesh.triangles(part["indices"])), [(0, 2, 1), (0, 3, 2)])
        second = part["vertices"][1]
        self.assertEqual(second["position"], [-1, 3, -2, 1])
        self.assertEqual(second["normal"], [0, 1, 0, 0])
        self.assertEqual(second["tangent"], [-1, 0, 0, -1])
        self.assertEqual(second["color"], [255]*4)

    def test_evaluated_geometry(self):
        obj = plane("Array")
        mod = obj.modifiers.new(name="Two", type="ARRAY")
        mod.count = 2
        mod.relative_offset_displace = (2, 0, 0)
        _, info = fx_new.build(["Array"])
        self.assertEqual(info["triangle_count"], 4)
        self.assertEqual(info["meshes"][0]["bounds"], [3, 0, 1])
        self.assertEqual(len(obj.data.polygons), 2)

    def test_ngon(self):
        points = [(0,0,0), (1,0,0), (1,.5,0), (.5,1,0), (0,.5,0)]
        obj = object_with_uv("Pentagon", points, [(0,1,2,3,4)], [])
        obj.data.polygons[0].use_smooth = True
        obj.data.normals_split_custom_set([(.6, 0, .8)]*5)
        blob, report = fx_new.build(["Pentagon"])
        self.assertEqual(report["triangle_count"], 3)
        self.assertEqual(len(obj.data.polygons), 1)
        for v in mesh.read(blob)["meshes"][0]["vertices"]:
            self.assertAlmostEqual(v["normal"][0], .6, places=3)
            self.assertAlmostEqual(v["normal"][1], .8, places=3)
            self.assertAlmostEqual(v["uv"][0], .5 + v["position"][0]/3, places=3)
            self.assertAlmostEqual(v["uv"][1], .5 - v["position"][2]/3, places=3)

    def test_corner_color(self):
        obj = plane("Corner")
        colors = obj.data.color_attributes.new(name="Color", type="FLOAT_COLOR", domain="CORNER")
        for i, c in enumerate(colors.data):
            c.color_srgb = (1, 0, 0, 1) if i < 3 else (0, 128/255, 1, .25)
        split = [v["color"] for v in vertices("Corner") if v["position"][:3] == [0, 0, 0]]
        self.assertEqual(split, [[255, 0, 0, 255], [0, 128, 255, 64]])

    def test_bad_inputs(self):
        for names in ([], ["Star", "Star"], ["missing"]):
            with self.assertRaises(ValueError):
                fx_new.build(names)
        obj = plane("Zero")
        obj.scale.x = 0
        with self.assertRaisesRegex(ValueError, "不可逆"):
            fx_new.build(["Zero"])
        obj = plane("NoUV")
        obj.data.uv_layers.remove(obj.data.uv_layers.active)
        with self.assertRaisesRegex(ValueError, "缺少 UV"):
            fx_new.build(["NoUV"])
        obj = plane("Collapsed")
        obj.data.uv_layers.active.uv[1].vector = (0,0)
        with self.assertRaisesRegex(ValueError, "UV.*退化"):
            fx_new.build(["Collapsed"])
        obj = plane("Tiny")
        obj.location.x = 10000
        with self.assertRaisesRegex(ValueError, "退化面"):
            fx_new.build(["Tiny"])


if __name__ == "__main__":
    if not bpy.app.background or bpy.data.filepath:
        raise RuntimeError("请使用 Blender 后台空启动运行，勿加载已有项目")
    root = new_path(Path(sys.argv[sys.argv.index("--")+1]).resolve())
    bpy.ops.wm.read_factory_settings(use_empty=True)
    blossom()
    setup_preview()
    binary, report = fx_new.build(NAMES)
    root.mkdir(parents=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(root/"orbit.blend"), copy=True)
    write_new(root/"orbit.g1em", binary)
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(Regression)
    if not unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful():
        raise RuntimeError("Blender 回归未通过")
    print("orbit.g1em", report["sha256"], report["triangle_count"], "triangles")

