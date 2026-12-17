"""Blender identity, object and topology checks for fixed-geometry editing."""
from __future__ import annotations

from collections import Counter

SOURCE = "nioh_source"
PART = "nioh_part"
VERTEX = "nioh_vertex"
UV = "UVMap"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def create_part(collection, source, j, label, positions, faces, uvs):
    """Create a tagged mesh. Positions are in Blender space, UVs are per vertex."""
    import bpy
    require(type(j) is int and j >= 0, "子网格编号必须为非负整数")
    require(len(uvs) == len(positions), f"网格 {j} 的顶点与 UV 数量不匹配")
    data = bpy.data.meshes.new(label)
    data.from_pydata(positions, [], faces)
    data.update()
    require(not data.validate(verbose=False), f"网格 {j} 含 Blender 无法原样表示的面")
    obj = bpy.data.objects.new(label, data)
    collection.objects.link(obj)
    for block in (obj, data):
        block[SOURCE] = source
        block[PART] = j
    ids = data.attributes.new(VERTEX, "INT", "POINT")
    ids.data.foreach_set("value", list(range(len(positions))))
    uv = data.uv_layers.new(name=UV, do_init=False)
    for loop in data.loops:
        uv.uv[loop.index].vector = uvs[loop.vertex_index]
    data.update()
    return obj


def _face(a, b, c):
    # A cyclic change of loop start preserves winding. Reflection does not.
    return min((a, b, c), (b, c, a), (c, a, b))


def _identity(mat):
    return all(mat[i][j] == (i == j) for i in range(4) for j in range(4))


def objects(scene, source, count):
    require(scene.get(SOURCE) == source, "场景与所给模型原件的 SHA-256 不匹配")
    objects = {}
    for obj in scene.objects:
        require(obj.type == "MESH", f"发现额外对象 {obj.name}，请移除后再回编")
        data = obj.data
        j = obj.get(PART)
        require(type(j) is int and 0 <= j < count and j not in objects,
                 f"{obj.name} 的网格编号缺失、越界或重复")
        require(data.get(PART) == j and obj.get(SOURCE) == data.get(SOURCE) == source,
                 f"网格 {j} 的对象、几何或原件标识不符")
        require(not obj.library and not data.library, f"网格 {j} 使用了外部链接数据")
        require(not data.is_editmode, f"网格 {j} 尚在编辑模式，请切回物体模式后保存")
        require(obj.parent is None and _identity(obj.matrix_basis) and _identity(obj.matrix_world),
                 f"网格 {j} 存在父级或物体变换，请在编辑模式移动点，或先应用物体变换")
        require(not (obj.constraints or obj.modifiers or obj.vertex_groups or data.shape_keys
                      or obj.animation_data or data.animation_data),
                 f"网格 {j} 含约束、修改器、顶点组、形态键或动画，不能回编为静态网格")
        require(not data.has_custom_normals, f"网格 {j} 含自定义法线，此工具保留原始法线和切线")
        objects[j] = obj
    require(len(objects) == count, f"场景中需要原来的 {count} 个子网格，当前有 {len(objects)} 个")
    return objects


def topology(data, count: int, faces: list[tuple[int, int, int]], j: int) -> list[int]:
    require(len(data.vertices) == count, f"网格 {j} 顶点数改变")
    keys = data.attributes.get(VERTEX)
    require(keys and keys.domain == "POINT" and keys.data_type == "INT" and len(keys.data) == count,
             f"网格 {j} 缺少原始 {VERTEX} 点编号")
    ids = [v.value for v in keys.data]
    require(sorted(ids) == list(range(count)), f"网格 {j} 的点编号重复或越界")
    require(len(data.polygons) == len(faces) and all(len(p.vertices) == 3 for p in data.polygons),
             f"网格 {j} 的三角面数量或面类型改变")
    actual = Counter(_face(*(ids[k] for k in p.vertices)) for p in data.polygons)
    require(actual == Counter(_face(*f) for f in faces), f"网格 {j} 的三角面连接或绕序改变")
    expected = {tuple(sorted((f[k], f[k-1]))) for f in faces for k in range(3)}
    edges = {tuple(sorted(ids[v] for v in edge.vertices)) for edge in data.edges}
    require(len(data.edges) == len(expected) and edges == expected, f"网格 {j} 的边连接改变或多出孤立边")
    return ids
