"""Cross the preload and scene paths before inspecting the requested mesh layers."""
from __future__ import annotations

import struct
import zlib

from . import emitter, mesh, texture
from .files import hx, number, sha
from .kids import Kids, u32
from .resources import Package, texture_slots
from .timeline import EFFECT

MASTER = 0xD14D76EF
KIDS = 0x20A6A0BB


def _slots(pkg, objects, material):
    if objects.kind(material) != 0x3059B9C3:
        raise ValueError(f"{hx(material)} 并非贴图集合")
    side = objects.one(material, 0x7A1E1EF8)
    bindings = texture_slots(pkg.read(side, 0x8E39AA37))
    return side, bindings


def _texture(pkg, objects, material, slot, table=None):
    side, bindings = table or _slots(pkg, objects, material)
    if slot >= len(bindings) or objects.kind(bindings[slot]) != 0xFF7DBFD4:
        raise ValueError(f"材质 {hx(material)} 缺少贴图槽 {slot}")
    rid = objects.one(bindings[slot], 0x6C7321D2)
    raw = pkg.read(rid, 0xAD57EBBA)
    if (len(raw) < 28 or raw[:4] != b"GT1G" or not 28 <= u32(raw, 8) <= len(raw)
            or not u32(raw, 16) or u32(raw, 12) + 4*u32(raw, 16) > u32(raw, 8)):
        raise ValueError(f"G1T 头或图像表错误 {hx(rid)}")
    return dict(side=hx(side), slots=len(bindings), slot=slot, object=hx(bindings[slot]),
                g1t=hx(rid), version=raw[4:8].decode("ascii"), images=u32(raw, 16))


def model_reference(pkg, library, mount, database=None):
    """Trace the reference mount. The in-game equipped appearance can override this."""
    objects = Kids(library.read_bytes())
    if objects.kind(mount) != 0xD40B3C8F:
        raise ValueError(f"{hx(mount)} 挂接目标并非模型对象")
    model = objects.one(mount, 0x8AB68B3F)
    blob = pkg.read(model, 0x563BDEF1)
    if len(blob) < 24 or blob[:4] != b"_M1G" or u32(blob, 8) != len(blob):
        raise ValueError(f"模型 {hx(model)} 头或长度不符")
    material = objects.one(mount, 0xF92C5190)
    table = _slots(pkg, objects, material)
    side, bindings = table
    images = [_texture(pkg, objects, material, i, table) for i in range(len(bindings))]
    result = dict(mount=hx(mount), library=str(library), library_sha256=sha(objects.raw),
                  g1m=hx(model), material=hx(material), ktid=hx(side), textures=images)
    if database:
        lookup = texture.lookup(database, model)
        expected = {str(r["slot"]): r["g1t"] for r in images}
        matched = [m for m in lookup["matches"] if number(m["ktid_hashes"]) == side
                   and m["g1t_hashes"] == expected]
        result.update(database_sha256=lookup["database_sha256"], database_rows=lookup["rows"],
                      matches_database=len(matched) == 1)
    return result


def build_layer(template, model, layer):
    index = layer["index"]
    if not model["ok"] or index >= model["mesh_count"]:
        raise ValueError(f"子网格 {index} 不存在或几何未通过检查")
    return emitter.bind(template, index=index, bounds=model["meshes"][index]["bounds"],
                        power=layer.get("power", 17), color=layer.get("color", 0xFFFFFFFF))


def inspect(pkg: Package, master: Kids, table, used, follow, errors, warnings, template_id=None):
    """Check all used registry pairs. Only custom follow layers require direct parenting."""
    banks = {MASTER: master}
    meshes = {}
    textures = {}
    routes = {}
    template = None if template_id is None else pkg.read(template_id, 0xB097D41F)
    for raw in sorted(used | follow.keys()):
        item = routes[raw] = dict(used=raw in used)
        if raw not in used:
            errors.append(dict(code="unused_effect", raw=raw))
        if raw not in table:
            errors.append(dict(code="missing_registry", raw=raw))
            continue
        key, ec, flags = table[raw]
        bank, dest = (0xB7EFA6B7, 0x0D421FE3) if flags & 0x2000 else (0x97485E9B, MASTER)
        item.update(bank=hx(bank), scene=hx(key), preload=hx(ec), master=hx(dest))
        try:
            for rid in (bank, dest):
                if rid not in banks:
                    banks[rid] = Kids(pkg.read(rid, KIDS))
            scene, objects = banks[bank], banks[dest]
            target = None
            if key in scene.ids and scene.kind(key) == 0xE736B039:
                target = scene.one(key, EFFECT)
            item["playback"] = hx(target) if target is not None else None
            if target != ec:
                errors.append(dict(code="scene_binding", raw=raw, scene=hx(key),
                                   expected=hx(ec), playback=item["playback"]))
            if objects.kind(ec) != 0xEC5647E9:
                raise ValueError(f"{hx(ec)} 特效对象类型错误")
            g1e = objects.one(ec, 0x96D20025)
            item["g1e"] = hx(g1e)
            if raw not in follow:
                continue
            g1em = objects.one(ec, 0x8D69C872)
            material = objects.one(ec, 0xF92C5190)
            item.update(g1em=hx(g1em), material=hx(material))
            blob = pkg.read(g1e, 0xB097D41F)
            info = emitter.summary(blob)
            item["layer"] = {k: v for k, v in info.items() if k != "ops"}
            if not info["parent_update"] or info["view_bit"]:
                errors.append(dict(code="follow_transform", raw=raw,
                                   parent_update=info["parent_update"], view_bit=info["view_bit"]))
            if info["queue"] == 6:
                warnings.append(dict(code="tail_queue", raw=raw))
            if hx(g1em) not in meshes:
                meshes[hx(g1em)] = mesh.summary(pkg.read(g1em, 0x4D0102AC))
            model = meshes[hx(g1em)]
            index = info["index"]
            if not model["ok"] or index >= model["mesh_count"] or index != follow[raw]["index"]:
                errors.append(dict(code="mesh_index_or_shape", raw=raw, index=index,
                                   expected=follow[raw]["index"], meshes=model["mesh_count"]))
            else:
                bounds = model["meshes"][index]["bounds"]
                if bounds != info["bounds"]:
                    errors.append(dict(code="bounds", raw=raw, measured=bounds, layer=info["bounds"]))
                if template is not None:
                    item["template"] = hx(template_id)
                    item["reproduced"] = build_layer(template, model, follow[raw]) == blob
                    if not item["reproduced"]:
                        errors.append(dict(code="template_difference", raw=raw))
            slot = info["slot"]
            if (dest, material, slot) not in textures:
                textures[dest, material, slot] = _texture(pkg, objects, material, slot)
            item["texture"] = textures[dest, material, slot]
            if info["binding_required"] is not None and (
                    material != info["binding_required"] or item["texture"]["g1t"] != "0xA6B6095D"):
                errors.append(dict(code="material_binding", raw=raw, material=hx(material),
                                   texture=item["texture"]["g1t"]))
        except (ValueError, OSError, zlib.error, struct.error) as exc:
            errors.append(dict(code="effect_resource", raw=raw, detail=str(exc)))
    return routes, meshes
