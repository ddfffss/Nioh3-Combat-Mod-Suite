"""Material and orthographic previews of decoded bytes. These are Blender shaders."""
from __future__ import annotations

import bpy
from mathutils import Matrix, Vector

from nioh_assets.files import sha
from nioh_assets.fx_edit.shared import PART


def texture(work, info, effect):
    image = bpy.data.images.load(str(work / "color.dds"))
    if not image.has_data:
        image.pixels[0]  # force decoding before checking the size
    if not image.has_data or min(image.size) <= 0 or list(image.size) != info["size"]:
        raise ValueError(f'Blender 无法按 {info["size"]} 读取贴图')
    image.name = info["name"]
    image.pack()
    if image.packed_file is None or sha(image.packed_file.data) != info["dds_sha256"]:
        raise ValueError("Blender 内嵌贴图与 DDS 不同")
    image.filepath_raw = "//" + info["name"]
    image.packed_files[0].filepath = image.filepath_raw
    if effect:
        mat = next(obj for obj in bpy.context.scene.objects if obj.type == "MESH").data.materials[0]
    else:
        mat = bpy.data.materials.new("模型 · 贴图预览")
        mat.use_nodes = True
        for obj in bpy.context.scene.objects:
            obj.data.materials.append(mat)
    nodes = mat.node_tree.nodes
    link = mat.node_tree.links.new
    uv = nodes.new("ShaderNodeUVMap")
    uv.location = (-1190, 330)
    uv.uv_map = "UVMap"
    # DDS and Blender have opposite vertical image origins. Keep raw mesh UVs intact.
    vector = nodes.new("ShaderNodeVectorMath")
    vector.operation = "MULTIPLY_ADD"
    vector.location = (-960, 330)
    vector.inputs[1].default_value = (1, -1, 1)
    vector.inputs[2].default_value = (0, 1, 0)
    link(uv.outputs[0], vector.inputs[0])
    sampler = nodes.new("ShaderNodeTexImage")
    sampler.location = (-730, 330)
    sampler.image = image
    link(vector.outputs[0], sampler.inputs[0])
    if effect:
        color = next(n for n in nodes if n.type == "VERTEX_COLOR")
        emission = next(n for n in nodes if n.type == "EMISSION")
        alpha = next(n for n in nodes if n.type == "MIX_SHADER")
        multiply = nodes.new("ShaderNodeMixRGB")
        multiply.location = (-300, -230)
        multiply.blend_type = "MULTIPLY"
        multiply.inputs[0].default_value = 1
        link(color.outputs["Color"], multiply.inputs[1])
        link(sampler.outputs["Color"], multiply.inputs[2])
        link(multiply.outputs[0], emission.inputs[0])
        factor = nodes.new("ShaderNodeMath")
        factor.location = (-290, 360)
        factor.operation = "MULTIPLY"
        link(color.outputs["Alpha"], factor.inputs[0])
        link(sampler.outputs["Alpha"], factor.inputs[1])
        link(factor.outputs[0], alpha.inputs[0])
    else:
        bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
        link(sampler.outputs[0], bsdf.inputs["Base Color"])
        bsdf.inputs["Roughness"].default_value = .58
        for screen in bpy.data.screens:
            for area in screen.areas:
                if area.type == "VIEW_3D":
                    area.spaces.active.shading.color_type = "TEXTURE"
    return dict(info, embedded=True, flip_v_in_material=True)


def _camera(objects, view):
    # Axes in game space. The native XZ view looks down on Blender's XY plane.
    basis = dict(x=Vector((1, 0, 0)), y=Vector((0, 0, 1)), z=Vector((0, -1, 0)))
    points = [v.co for obj in objects for v in obj.data.vertices]
    if view == "auto":
        spans = {}
        for axis, vector in basis.items():
            xs = [p.dot(vector) for p in points]
            spans[axis] = max(xs) - min(xs)
        axes = sorted(spans, key=spans.get, reverse=True)
        view = "".join(axes[:2])
    right, up = [basis[c] for c in view]
    if view == "xz":
        up = -up
    back = right.cross(up)
    rotation = Matrix((right, up, back))
    coords = [rotation @ p for p in points]
    extents = list(zip(*coords))
    center = Vector([(min(v) + max(v)) * .5 for v in extents])
    width, height, depth = (max(v)-min(v) for v in extents)
    span = max(width, height)
    if span < 1e-8:
        raise ValueError("所选视图没有可见的几何范围")
    scene = bpy.context.scene
    if not scene.camera:
        camera = bpy.data.cameras.new("素材预览")
        scene.camera = bpy.data.objects.new(camera.name, camera)
        scene.collection.objects.link(scene.camera)
    camera = scene.camera.data
    camera.type = "ORTHO"
    camera.ortho_scale = span * 1.16
    camera.clip_start = max(0.00001, span / 100000.)
    camera.clip_end = (span + depth) * 8
    scene.camera.rotation_euler = rotation.transposed().to_euler()
    scene.camera.location = rotation.transposed() @ center + back * (span + depth) * 2
    scene.render.resolution_x = max(352, round(1024 * width / span))
    scene.render.resolution_y = max(352, round(1024 * height / span))
    scene.render.resolution_percentage = 100
    return view, (back, right, up)


def render(work, layer, view, effect, filename="preview.png"):
    scene = bpy.context.scene
    selected = []
    for obj in scene.objects:
        if obj.type != "MESH":
            continue
        obj.hide_render = layer is not None and obj[PART] != layer
        if not obj.hide_render:
            selected.append(obj)
    if not selected:
        raise ValueError(f"找不到第 {layer} 层")
    indices = sorted(o[PART] for o in selected)
    view, (back, right, up) = _camera(selected, view)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 1
    scene.cycles.transparent_max_bounces = 32
    scene.render.threads_mode = "FIXED"
    scene.render.threads = 6
    scene.view_settings.view_transform = "Standard"
    if not scene.world:
        scene.world = bpy.data.worlds.new("深色背景")
    scene.world.color = (.009, .015, .034)
    if not effect:
        for i, (power, direction) in enumerate(((3.1, back + up - right * .6),
                                                (1.3, back - up * .45 + right),
                                                (2.1, right * .6 + up - back))):
            lamp = bpy.data.lights.new(f"棚灯 {i}", type="SUN")
            lamp.energy = power
            lamp.use_shadow = False
            obj = bpy.data.objects.new(lamp.name, lamp)
            scene.collection.objects.link(obj)
            obj.rotation_euler = direction.to_track_quat("Z", "Y").to_euler()
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"
    scene.render.filepath = str(work / filename)
    bpy.ops.render.render(write_still=True)
    return dict(renderer="Blender Cycles CPU", view=view, layers=indices,
                resolution=[scene.render.resolution_x, scene.render.resolution_y])
