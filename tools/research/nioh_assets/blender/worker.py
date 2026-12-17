"""Blender-side worker. Uses only Blender's Python, bpy and the local mesh editor."""
from __future__ import annotations

import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Euler

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from nioh_assets import fx_edit, fx_new
from nioh_assets.blender import art
from nioh_assets.files import sha
from nioh_assets.fx_edit import shared


def create_model(model):
    scene = bpy.context.scene
    source = model["sha256"]
    scene[shared.SOURCE] = source
    group = bpy.data.collections.new(model["format"] + " · 位置编辑")
    scene.collection.children.link(group)
    for j, part in enumerate(model["parts"]):
        label = f'{model["format"]} {j:02} · material {part["material"]} · bone {part["bone"]}'
        coords = [(x, -z, y) for x, y, z in part["positions"]]
        obj = shared.create_part(group, source, j, label, coords, part["faces"], part["uv"])
        if j == 0:
            bpy.context.view_layer.objects.active = obj
        obj.data.polygons.foreach_set("use_smooth", [True] * len(part["faces"]))
    bpy.context.view_layer.update()
    corners = [p for obj in group.objects for p in obj.bound_box]
    lo, hi = [[fn(axis) for axis in zip(*corners)] for fn in (min, max)]
    size = max(math.dist(lo, hi), 0.01)
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                space = area.spaces.active
                space.clip_end = max(space.clip_end, size * 8)
                space.overlay.show_floor = False
                space.overlay.show_axis_x = False
                space.overlay.show_axis_y = False
                view = space.region_3d
                view.view_perspective = "ORTHO"
                view.view_location = tuple((a+b)*.5 for a, b in zip(lo, hi))
                view.view_distance = size
                view.view_rotation = Euler((0.2, 0.1, 0.8)).to_quaternion()


def edited_points(model):
    parts = model["parts"]
    objects = shared.objects(bpy.context.scene, model["sha256"], len(parts))
    result = []
    for j, part in enumerate(parts):
        data = objects[j].data
        count = len(part["positions"])
        ids = shared.topology(data, count, part["faces"], j)
        if len(data.uv_layers) != 1 or data.color_attributes:
            raise ValueError(f"第 {j} 组仅支持原有顶点移位，请勿修改 UV 层或顶点色")
        uv = data.uv_layers.active.uv
        for loop in data.loops:
            if list(uv[loop.index].vector) != part["uv"][ids[loop.vertex_index]]:
                raise ValueError(f"第 {j} 组 UV 发生变化，仅支持原有顶点移位")
        positions = [None] * count
        for i, orig in enumerate(ids):
            x, y, z = data.vertices[i].co
            positions[orig] = (x, z, -y)
        result.append(positions)
    return result


def main(work):
    request = json.loads((work / "request.json").read_bytes())
    ordinary = request.get("model")
    op = request["op"]
    report = {}
    if op in ("export", "render", "review"):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        if ordinary:
            create_model(ordinary)
        else:
            report = fx_edit.create((work / "source.g1em").read_bytes(), focus=request.get("focus"))
        if op == "review":
            ids = [request["layer"]] if request["layer"] is not None else list(range(report["mesh_count"]))
            report["views"] = [art.render(work, i, request["view"], True, f"base-{i}.png") for i in ids]
        if request.get("texture"):
            report["texture"] = art.texture(work, request["texture"], not ordinary)
        if op == "export":
            saved = str(work / "work.blend")
            bpy.ops.wm.save_as_mainfile(filepath=saved, compress=True, copy=True)
            if request.get("texture"):
                (work / "color.dds").unlink()
            if request.get("texture") or "focus" in request:
                bpy.ops.wm.open_mainfile(filepath=saved, load_ui=False, use_scripts=False)
            if "focus" in request:
                visible = [obj[shared.PART] for obj in bpy.context.scene.objects if not obj.hide_get()]
                if visible != [request["focus"]] or len(bpy.context.scene.objects) != report["mesh_count"]:
                    raise ValueError("重开后丢失特效层或聚焦状态")
                report["focus"] = request["focus"]
            if request.get("texture"):
                expected = request["texture"]
                image = bpy.data.images.get(expected["name"])
                if (not image or not image.packed_file or sha(image.packed_file.data) != expected["dds_sha256"]
                        or not image.packed_files[0].filepath.startswith("//") or list(image.size) != expected["size"]
                        or not len(image.pixels)):
                    raise ValueError("Blender 工程重开后无法独立读取内嵌 DDS")
                report["texture"]["reopened"] = True
        elif op == "review":
            for i, original in zip(ids, report["views"], strict=True):
                result = art.render(work, i, request["view"], True, f"map-{i}.png")
                if result != original:
                    raise ValueError(f"第 {i} 层两次取景不一致")
        else:
            report.update(art.render(work, request["layer"], request["view"], not ordinary))
    else:
        status = bpy.ops.wm.open_mainfile(filepath=request["blend"], load_ui=False, use_scripts=False)
        if "FINISHED" not in status:
            raise ValueError("Blender 无法打开工作文件")
        if ordinary:
            report["points"] = edited_points(ordinary)
        else:
            if op == "new":
                data, report = fx_new.build(request["names"])
            else:
                data, report = fx_edit.apply((work / "source.g1em").read_bytes())
            (work / "result.g1em").write_bytes(data)
    report["blender"] = bpy.app.version_string
    (work / "result.json").write_text(json.dumps(report, allow_nan=False), encoding="utf-8")


if __name__ == "__main__":
    main(Path(sys.argv[sys.argv.index("--") + 1]))
