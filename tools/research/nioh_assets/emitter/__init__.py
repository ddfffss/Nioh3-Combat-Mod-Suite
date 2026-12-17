"""Inspect the two verified XF1G5200 mesh layouts and bind a direct mesh."""
from __future__ import annotations

import math
from pathlib import Path
import struct

DIRECT = 0x580
NESTED = 0xD00
SIDE_10530 = 0x787ED9A2
DIRECT_OPS = ((0, 6), (1, 9), (2, 1), (4, 27), (5, 0), (5, 1), (5, 2),
              (6, 3), (10, 3), (15, 48), (15, 49), (15, 50))
NESTED_OPS = ((0, 6), (1, 8), (2, 0), (5, 0), (5, 1), (5, 2),
              (6, 3), (19, 0), (10, 3))


def _require(ok, message):
    if not ok:
        raise ValueError(message)


def _index(value):
    # G1EM has a uint16 mesh count. 0xFFFF is never a valid zero-based index.
    _require(type(value) is int and 0 <= value < 0xFFFF, "网格序号超出范围")


def _bounds(values):
    try:
        xyz = tuple(values)
        if len(xyz) != 3 or any(type(v) not in (int, float) for v in xyz):
            raise ValueError
        xyz = struct.unpack("<3f", struct.pack("<3f", *xyz))
    except (ValueError, TypeError, OverflowError, struct.error) as exc:
        raise ValueError("包围值需要三个 float32 数值") from exc
    _require(all(math.isfinite(v) and v >= 0 for v in xyz)
             and sum(v > 0 for v in xyz) >= 2, "包围值须有限、非负并至少有两个正轴")
    return list(xyz)


def summary(blob: bytes) -> dict:
    """Read an unpacked native 33 / 25 layout. No asset lookup or runtime claims."""
    _require(blob[:8] == b"XF1G5200" and len(blob) in (0xA90, 0x11B0),
             "仅支持解压后的 XF1G5200 直接 33 或嵌套 25")
    direct = len(blob) == 0xA90
    layer = DIRECT if direct else NESTED
    material = 0x860 if direct else 0xFC0

    def expect(p, *words):
        actual = struct.unpack_from(f"<{len(words)}I", blob, p)
        _require(actual == words, f"G1E 结构不符 @0x{p:X}")

    def ref(p, target):
        _require(p + struct.unpack_from("<i", blob, p)[0] == target,
                 f"G1E 相对指针错误 @0x{p:X}")

    expect(8, len(blob), 9, 1, 24)
    expect(0x68, 1)
    expect(0xC0, len(blob) - 0xC0, 0, 1, 1, 1, 0, 56, 56, 56, 56)
    outer = DIRECT if direct else 0x4E0
    ref(0x110, 0x120)
    ref(0x114, 0x350)
    ref(0x118, outer)
    expect(0x120, 0x230, 0x1F0)
    ref(0x1B4, 0xC0)
    expect(0x350, outer - 0x350, 0)
    ref(0x370, outer)
    ref(0x3BC, 0xC0)
    if not direct:
        expect(outer, len(blob) - outer, 3, 0x162)
        ref(outer + 0x18, 0xC0)
        ref(0x720, 0xA20)
        ref(0x724, 0xA50)
        ref(0x728, 0xAD0)
        ref(0x72C, layer)
        ref(0xA6C, outer)
        ref(0xA78, 0xAD0)
        expect(0xAD0, 0x230, 0)
        ref(0xAF0, layer)
        ref(0xB3C, 0xC0)

    expect(layer, len(blob) - layer, 7, 0x162 if direct else 0x160)
    ref(layer + 0x18, 0xC0)
    expect(layer + 0x34, 0x50, 0x80)
    expect(layer + 0x8C, 0x100 if direct else 0xFFFFFFFF)
    expect(layer + 0x210, 2 if direct else 3)
    expect(layer + 0x23C, 0x3F800000, 0x10001, 20, 20, 0, 0, 0, 0x3F800000)
    ops = DIRECT_OPS if direct else NESTED_OPS
    op_pos = 0x800 if direct else 0xF70
    ref(layer + 0x1C, op_pos)
    expect(op_pos, len(ops))
    actual = tuple(struct.iter_unpack("<HH", blob[op_pos + 4:op_pos + 4 + 4*len(ops)]))
    _require(actual == ops, "父级或更新程序不匹配")
    ref(layer + 0x14, material - 0x20)
    expect(material - 0x1C, 0x70006)
    expect(material + 4, 0x90)
    header, _, state, tex, color, *scale = struct.unpack_from("<5I3f", blob, material)
    index, = struct.unpack_from("<I", blob, layer + 0x25C)
    _index(index)
    xyz = _bounds(struct.unpack_from("<3f", blob, layer + 0x230))
    translation = list(struct.unpack_from("<3f", blob, 0x310))
    _require(all(math.isfinite(n) for n in scale + translation), "尺寸或位移含非有限值")
    _require(header in (0x01000006, 0x01200006, 0x01600006)
             and state in (0x81A80006, 0x80800006, 0x00800000)
             and tex & 0xFF00FFFF == 0x40000000, "不支持该网格材质")
    queue = state & 0xFFFF
    # 1E46DB -> 469BC2, 469CB4 and 469CF1. Bit 3 is separate from the queue.
    return {
        "ok": True, "format": "XF1G5200", "bytes": len(blob),
        "template": "direct33" if direct else "nested25",
        "direct": direct, "parent_chain": [7] if direct else [3, 7],
        "parent_update": (1, 9) in actual, "ops": [list(x) for x in actual],
        "index": index, "bounds": xyz, "translation": translation, "scale": scale,
        "layer_offset": layer, "material_offset": material, "header": header,
        "view_bit": bool(header & 0x400000), "gamma_bit": bool(header & 0x200000),
        "state": state, "queue": queue, "queue_name": "tail" if queue == 6 else "front",
        "packet_bit3": bool(state & 0x80000000), "slot": tex & 0xFFFF,
        "power": (tex >> 16) & 255, "color": color,
        "binding_required": SIDE_10530 if direct and header == 0x01200006 and state == 0x00800000 else None,
    }


def bind(template: bytes, *, index: int, bounds, power: int = 17, color: int = 0xFFFFFFFF) -> bytes:
    """Bind the direct layer to a private mesh and the 10530 slot-0 draw state."""
    before = summary(template)
    _require(before["direct"], "嵌套 25 仅供对照，请用直接 33 作模板")
    _index(index)
    xyz = _bounds(bounds)
    _require(type(power) is int and 16 <= power <= 22, "亮度编码须为 16..22 的整数")
    _require(type(color) is int and 0 <= color <= 0xFFFFFFFF, "颜色须为 32 位 AARRGGBB")
    out = bytearray(template)
    struct.pack_into("<3f", out, 0x310, 0., 0., 0.)
    struct.pack_into("<3f", out, 0x7B0, *xyz)
    struct.pack_into("<I", out, 0x7DC, index)
    # Copy only the confirmed material settings. Native 10530's 5/5/5 sizes would shrink a ME1G mesh.
    struct.pack_into("<5I3f", out, 0x860, 0x01200006, 0x90, 0x00800000,
                     0x40000000 | (power << 16), color, 100., 100., 100.)
    result = bytes(out)
    info = summary(result)
    expected = dict(index=index, bounds=xyz, power=power, color=color, parent_update=True,
                    translation=[0., 0., 0.], scale=[100.]*3, view_bit=False, queue=0,
                    packet_bit3=False, binding_required=SIDE_10530)
    _require(all(info[k] == v for k, v in expected.items()), "绑定结果复读失败")
    return result


def _inspect(args):
    from ..files import emit
    return emit(summary(Path(args.input).read_bytes()))


def _bind(args):
    from ..files import emit, write_new
    _index(args.index)
    bounds = args.bounds
    if args.mesh:
        from ..mesh import summary as mesh_summary
        model = mesh_summary(Path(args.mesh).read_bytes())
        _require(model["ok"], "G1EM 未通过检查")
        _require(args.index < len(model["meshes"]), "G1EM 中没有该网格序号")
        bounds = model["meshes"][args.index]["bounds"]
    result = bind(Path(args.input).read_bytes(), index=args.index, bounds=bounds,
                  power=args.power, color=args.color)
    write_new(args.output, result)
    return emit(summary(result))


def register(subparsers):
    parser = subparsers.add_parser("emitter", help="检查 33/25 单网格 G1E，绑定直接跟随层")
    actions = parser.add_subparsers(required=True)
    inspect = actions.add_parser("inspect", help="读取解压后的 G1E")
    inspect.add_argument("input")
    inspect.set_defaults(func=_inspect)
    create = actions.add_parser("bind", help="为自制网格创建直接跟随的 G1E，需配套 10530 材质")
    create.add_argument("input")
    create.add_argument("output")
    create.add_argument("--index", required=True, type=int, help="从 0 开始的网格序号")
    source = create.add_mutually_exclusive_group(required=True)
    source.add_argument("--mesh", help="已解压的 G1EM，按序号读取包围值")
    source.add_argument("--bounds", type=float, nargs=3, metavar=("X", "Y", "Z"),
                        help="各轴绝对值上限，按 G1EM 顶点单位填写")
    create.add_argument("--power", type=int, default=17, help="亮度编码 16..22，默认 17")
    create.add_argument("--color", type=lambda s: int(s, 0), default=0xFFFFFFFF,
                        help="颜色，如 0xFFFFFFFF")
    create.set_defaults(func=_bind)

