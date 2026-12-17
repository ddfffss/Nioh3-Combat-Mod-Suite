"""Edit existing ME1G1000 geometry in Blender. No file I/O or dependency on a host UI."""
from __future__ import annotations

import math
import struct

from .. import mesh

from .shared import SOURCE, PART, VERTEX, UV, create_part, objects, topology, require as _require

COLOR = "Color"


def _checked(blob):
    report = mesh.summary(blob)
    for part in report["meshes"]:
        if not part["ok"]:
            raise ValueError(f'网格 {part["index"]} 检查失败，退化面 {part["degenerate"]}，'
                             f'绕序错误 {part["winding_issues"]}，未用点 {part["unused_vertices"]}。'
                             '请检查半精度舍入、面方向和原始法线切线')
    _require(report["roundtrip"], "原始 G1EM 无法无损重编")
    return report


def _stats(report):
    return {k: report[k] for k in ("ok", "format", "sha256", "mesh_count", "vertex_count", "triangle_count")}


def _preview(bpy):
    # Workbench shows the active vertex color. Material Preview additionally shows alpha.
    mat = bpy.data.materials.new("FX · 顶点 RGBA 预览")
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    nodes.clear()
    link = mat.node_tree.links.new
    rgba = nodes.new("ShaderNodeVertexColor")
    rgba.layer_name = COLOR
    rgba.location = (-510, 0)
    transparent = nodes.new("ShaderNodeBsdfTransparent")
    transparent.location = (-250, 220)
    emission = nodes.new("ShaderNodeEmission")
    emission.location = (-250, -90)
    mix = nodes.new("ShaderNodeMixShader")
    mix.location = (0, 100)
    output = nodes.new("ShaderNodeOutputMaterial")
    output.location = (210, 100)
    link(rgba.outputs["Color"], emission.inputs["Color"])
    link(rgba.outputs["Alpha"], mix.inputs[0])
    link(transparent.outputs[0], mix.inputs[1])
    link(emission.outputs[0], mix.inputs[2])
    link(mix.outputs[0], output.inputs["Surface"])
    return mat


def _frame(bpy, report):
    from mathutils import Euler
    parts = report["meshes"]
    lo = [min(m["xyz_min"][i] for m in parts) for i in range(3)]
    hi = [max(m["xyz_max"][i] for m in parts) for i in range(3)]
    x, y, z = [(a + b) / 2 for a, b in zip(lo, hi)]
    span = math.dist(lo, hi)
    bpy.context.scene.view_settings.view_transform = "Standard"
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type != "VIEW_3D":
                continue
            space = area.spaces.active
            space.shading.type = "SOLID"
            space.shading.light = "FLAT"
            space.shading.color_type = "VERTEX"
            space.overlay.show_floor = False
            space.overlay.show_axis_x = False
            space.overlay.show_axis_y = False
            view = space.region_3d
            view.view_perspective = "ORTHO"
            view.view_location = (x, -z, y)
            view.view_rotation = Euler((0.3, 0.1, 0.0)).to_quaternion()
            view.view_distance = max(span, 0.01)


def _part(bpy, source, group, material, j, part):
    vs = part["vertices"]
    faces = list(mesh.triangles(part["indices"]))
    _require(len({v for face in faces for v in face}) == len(vs),
             f"网格 {j} 含未参与三角面的点，无法保留这些点的 UV")
    label = f"FX {j:03d} · {len(vs)} 点"
    layer = bpy.data.collections.new(label)
    group.children.link(layer)
    layer.color_tag = f"COLOR_0{j % 8 + 1}"
    positions = [(x, -z, y) for x, y, z, _ in (v["position"] for v in vs)]
    obj = create_part(layer, source, j, label, positions, faces, [v["uv"] for v in vs])
    data = obj.data
    data.materials.append(material)
    colors = data.color_attributes.new(name=COLOR, type="BYTE_COLOR", domain="POINT")
    for item, vertex in zip(colors.data, vs, strict=True):
        item.color_srgb = [c / 255 for c in vertex["color"]]
    data.color_attributes.active_color_index = 0
    data.color_attributes.render_color_index = 0
    data.update()
    return obj


def create(blob: bytes, *, focus=None) -> dict:
    """Populate an empty Blender scene. One local identity per submesh and point."""
    import bpy
    report = _checked(blob)
    if focus is not None and not 0 <= focus < report["mesh_count"]:
        raise ValueError(f"找不到第 {focus} 层")
    scene = bpy.context.scene
    _require(not scene.objects, "创建 G1EM 工作区前请先清空场景")
    scene[SOURCE] = report["sha256"]
    group = bpy.data.collections.new("G1EM · 特效分层")
    scene.collection.children.link(group)
    material = _preview(bpy)
    for j, part in enumerate(mesh.read(blob)["meshes"]):
        obj = _part(bpy, scene[SOURCE], group, material, j, part)
        if j == (focus if focus is not None else 0):
            bpy.context.view_layer.objects.active = obj
    if focus is not None:
        bpy.context.view_layer.update()
        for obj in scene.objects:
            obj.hide_set(obj[PART] != focus)
        report["meshes"] = [report["meshes"][focus]]
    _frame(bpy, report)
    return _stats(report)


def _corner(rows, k, value, j, name):
    if rows[k] is None:
        rows[k] = value
    elif rows[k] != value:
        raise ValueError(f"网格 {j} 的原始顶点 {k} 有多套 {name}，请统一该点的所有面角")


def _rgba(item, j):
    rgba = tuple(item.color_srgb)
    _require(all(0 <= c <= 1 for c in rgba), f"网格 {j} 的顶点色超出 0 到 1 范围")
    return tuple(round(c * 255) for c in rgba)


def _values(data, ids, j):
    uv = data.uv_layers.active
    color = data.color_attributes.active_color
    _require(len(data.uv_layers) == 1 and uv and len(uv.uv) == len(data.loops),
             f"网格 {j} 需要唯一的活动 UV 层")
    _require(len(data.color_attributes) == 1 and color and color.domain in {"POINT", "CORNER"}
             and color.data_type in {"BYTE_COLOR", "FLOAT_COLOR"},
             f"网格 {j} 需要唯一的活动顶点色层")
    n = len(ids) if color.domain == "POINT" else len(data.loops)
    _require(len(color.data) == n, f"网格 {j} 顶点色数量不匹配")
    coords = [None] * len(ids)
    rgba = [None] * len(ids)
    for loop in data.loops:
        k = ids[loop.vertex_index]
        _corner(coords, k, tuple(uv.uv[loop.index].vector), j, "UV")
        if color.domain == "CORNER":
            _corner(rgba, k, _rgba(color.data[loop.index], j), j, "顶点色")
    if color.domain == "POINT":
        for k, item in zip(ids, color.data, strict=True):
            rgba[k] = _rgba(item, j)
    _require(None not in coords and None not in rgba, f"网格 {j} 有顶点缺少 UV 或颜色")
    return coords, rgba


def _half(old, values, label, changes, j, k):
    dirty = False
    for axis, x in enumerate(values):
        _require(-65504 <= x <= 65504, f"网格 {j} 点 {k} 的 {label} 超出半精度范围或非有限数")
        if old[axis] == x:
            continue  # Preserve original signed zero even if Blender normalizes the sign.
        stored, = struct.unpack("<e", struct.pack("<e", x))
        if old[axis] == stored:
            changes["rounded_away_components"] += 1
            continue
        old[axis] = stored
        dirty = True
    changes[label] += int(dirty)


def apply(blob: bytes) -> tuple[bytes, dict]:
    """Take positions, consistent UVs and vertex RGBA only. Reuse original draw order and basis."""
    import bpy
    original = _checked(blob)
    model = mesh.read(blob)
    parts = objects(bpy.context.scene, original["sha256"], original["mesh_count"])
    changes = dict(positions=0, uv=0, colors=0, rounded_away_components=0)
    for j, part in enumerate(model["meshes"]):
        data = parts[j].data
        ids = topology(data, len(part["vertices"]), list(mesh.triangles(part["indices"])), j)
        coords, rgba = _values(data, ids, j)
        for k, point in zip(ids, data.vertices, strict=True):
            v = part["vertices"][k]
            x, y, z = point.co
            _half(v["position"], (x, z, -y), "positions", changes, j, k)
            _half(v["uv"], coords[k], "uv", changes, j, k)
            if tuple(v["color"]) != rgba[k]:
                v["color"] = list(rgba[k])
                changes["colors"] += 1
    out = mesh.encode(model)
    result = _checked(out)
    bounds = [m["index"] for m in result["meshes"]
              if m["bounds"] != original["meshes"][m["index"]]["bounds"]]
    return out, dict(**_stats(result), source_sha256=original["sha256"], changed=changes,
                     bounds_changed=bounds, unchanged=out == blob)
