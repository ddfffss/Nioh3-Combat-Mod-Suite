"""Bake explicitly named Blender meshes as new ME1G1000 effect layers."""
from __future__ import annotations

import math
import struct

from .. import mesh


def _game(v, w):
    # Blender (x, -z, y) -> game (x, y, z), a proper rotation.
    return (v.x, v.z, -v.y, w)


def _part(obj, data):
    name = obj.name
    world = obj.matrix_world
    linear = world.to_3x3()
    mirrored = linear.determinant() < 0
    try:
        normal_matrix = linear.inverted().transposed()
    except ValueError as exc:
        raise ValueError(f"{name} 世界变换不可逆，请检查对象和父级的零缩放") from exc

    if not data.polygons:
        raise ValueError(f"{name} 没有可导出的面")
    # calc_tangents only accepts triangles and quads, even with cached loop triangles.
    if any(p.loop_total > 4 for p in data.polygons):
        import bmesh

        bm = bmesh.new()
        try:
            bm.from_mesh(data)
            bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts) > 4])
            bm.to_mesh(data)
        finally:
            bm.free()
        data.update()
    layer = data.uv_layers.get("UVMap") or data.uv_layers.active
    if layer is None:
        raise ValueError(f"{name} 缺少 UV，请先展开网格")
    uv_name = layer.name
    data.calc_loop_triangles()
    try:
        data.calc_tangents(uvmap=uv_name)
    except RuntimeError as exc:
        raise ValueError(f"{name} 无法计算切线，请检查 UV 与三角化结果") from exc

    layer = data.uv_layers[uv_name]
    colors = data.color_attributes.get("Color") or data.color_attributes.active_color
    vertices, triangles, seen = [], [], {}

    def corner(i):
        loop = data.loops[i]
        j = loop.vertex_index
        p = world @ data.vertices[j].co
        n = (normal_matrix @ loop.normal).normalized()
        t = linear @ loop.tangent
        t = (t - n * n.dot(t)).normalized()
        sign = -loop.bitangent_sign if mirrored else loop.bitangent_sign
        rgba = (255,) * 4
        if colors is not None:
            c = colors.data[j if colors.domain == "POINT" else i].color_srgb
            rgba = tuple(round(255 * min(1., max(0., v))) for v in c)
        uv = tuple(layer.uv[i].vector)
        if not all(math.isfinite(x) and abs(x) <= 65504 for x in uv):
            raise ValueError(f"{name} UV 超出半精度范围")
        uv = struct.unpack("<2e", struct.pack("<2e", *uv))
        key = (j, _game(n, 0), _game(t, sign), rgba, uv)
        if key not in seen:
            seen[key] = len(vertices)
            vertices.append(dict(position=_game(p, 1), normal=key[1], tangent=key[2],
                                 color=rgba, uv=uv))
        return seen[key]

    for tri in data.loop_triangles:
        a, b, c = map(corner, tri.loops)
        (u, v), (s, t), (x, y) = (vertices[k]["uv"] for k in (a, b, c))
        if (s-u)*(y-v) == (x-u)*(t-v):
            raise ValueError(f"{name} 面 {tri.polygon_index} 的 UV 在半精度下退化，请重新展开")
        triangles.append((a, c, b) if mirrored else (a, b, c))
    return dict(vertices=vertices, indices=mesh.join_strips(triangles)), mirrored


def build(names: list[str]) -> tuple[bytes, dict]:
    """Evaluate the current Blender frame and return bytes and a JSON-compatible report."""
    import bpy

    if not isinstance(names, list) or not names or not all(isinstance(n, str) and n for n in names):
        raise ValueError("请按子网格顺序指定对象名")
    if len(set(names)) != len(names):
        raise ValueError("对象名重复")
    deps = bpy.context.evaluated_depsgraph_get()
    parts, mirrored = [], []
    for name in names:
        source = bpy.context.view_layer.objects.get(name)
        if source is None or source.type != "MESH":
            raise ValueError(f"{name} 不是当前视图层中的网格对象")
        obj = source.evaluated_get(deps)
        data = obj.to_mesh(preserve_all_data_layers=True, depsgraph=deps)
        try:
            part, flip = _part(obj, data)
            parts.append(part)
            mirrored.append(flip)
        finally:
            obj.to_mesh_clear()

    blob = mesh.encode(dict(format=mesh.FORMAT, meshes=parts))
    report = mesh.summary(blob)
    for name, flip, stats in zip(names, mirrored, report["meshes"]):
        stats.update(name=name, mirrored=flip)
        if not stats["ok"]:
            raise ValueError(f"{name} 编码后检查失败，退化面 {stats['degenerate']}，"
                             f"绕序问题 {stats['winding_issues']}，请检查尺寸、法线和切线")
    if not report["ok"]:
        raise ValueError("G1EM 字节往返失败")
    return blob, report

