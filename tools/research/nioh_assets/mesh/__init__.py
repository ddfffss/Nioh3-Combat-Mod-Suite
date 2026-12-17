"""Read and build custom ME1G1000 single-stream effect meshes, without game files."""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
import struct

FORMAT = "ME1G1000"
_HEADER = struct.Struct("<8sIHH")
# Stream 1. Each tuple is (offset, storage type, semantic).
_LAYOUT = ((0, 11, 0), (8, 11, 3), (16, 13, 10), (20, 10, 5), (24, 11, 6))
_DECL = struct.pack("<I", len(_LAYOUT)) + b"".join(struct.pack("<4H", 1, *x) for x in _LAYOUT)
_COUNTS = struct.Struct("<4I")
_VERTEX = struct.Struct("<8e4B6e")
_DRAW = struct.Struct("<6I")
_FIELDS = (("position", 4), ("normal", 4), ("color", 4), ("uv", 2), ("tangent", 4))
_FIELD_NAMES = {name for name, _ in _FIELDS}
_START = _HEADER.size + len(_DECL) + _COUNTS.size


def _sequence(seq, where, minimum):
    if not isinstance(seq, (list, tuple)) or len(seq) < minimum:
        raise ValueError(f"{where} 需要至少 {minimum} 项的数组")
    return seq


def _check_vertex(v, where):
    if not isinstance(v, dict) or v.keys() != _FIELD_NAMES:
        raise ValueError(f"{where} 需要 position、normal、color、uv、tangent 五项")
    for name, n in _FIELDS:
        a = v[name]
        if not isinstance(a, (list, tuple)) or len(a) != n:
            raise ValueError(f"{where}.{name} 必须有 {n} 个分量")
        if name == "color":
            if any(type(x) is not int or not 0 <= x <= 255 for x in a):
                raise ValueError(f"{where}.color 需为四个 0 到 255 的整数")
        elif any(type(x) not in (int, float) or not -65504 <= x <= 65504 for x in a):
            raise ValueError(f"{where}.{name} 含超出半精度范围的值或非有限数")
    if v["position"][3] != 1 or v["normal"][3] != 0 or abs(v["tangent"][3]) != 1:
        raise ValueError(f"{where} 的 position.w、normal.w、tangent.w 应为 1、0、±1")


def join_strips(strips) -> list[int]:
    """Stitch triangle strips in local index space, preserving each strip's leading parity."""
    result = []
    for j, strip in enumerate(_sequence(strips, "strips", 1)):
        _sequence(strip, f"strips[{j}]", 3)
        if result:
            # The first non-stitch triangle in each strip must start at an even offset.
            extra = len(result) & 1
            result.extend((result[-1], strip[0]))
            if extra:
                result.append(strip[0])
        result.extend(strip)
    return result


def _check_indices(indices, count, where):
    _sequence(indices, where, 3)
    for i, index in enumerate(indices):
        if type(index) is not int or not 0 <= index < count:
            raise ValueError(f"{where}[{i}] 超出本子网格的索引范围 0..{count-1}")


def encode(model: dict) -> bytes:
    """Pack a source model. Summary measures the actual stored half-precision geometry."""
    if not isinstance(model, dict) or model.keys() != {"format", "meshes"} or model["format"] != FORMAT:
        raise ValueError("需要 format 为 ME1G1000 且含 meshes 的源模型")
    parts = _sequence(model["meshes"], "meshes", 1)
    if len(parts) > 65535:
        raise ValueError("子网格数超出 16 位计数范围")
    vertices, indices, draws = bytearray(), bytearray(), bytearray()
    for j, part in enumerate(parts):
        tag = f"meshes[{j}]"
        if not isinstance(part, dict) or part.keys() not in ({"vertices", "indices"}, {"vertices", "strips"}):
            raise ValueError(f"{tag} 需要 vertices 和 indices 或 strips 其中一种索引")
        vs = _sequence(part["vertices"], f"{tag}.vertices", 3)
        ix = part["indices"] if "indices" in part else join_strips(part["strips"])
        _check_indices(ix, len(vs), f"{tag}.indices")
        nv, ni = len(vertices) // _VERTEX.size, len(indices) // 4
        if nv + len(vs) > 0xFFFFFFFF or ni + len(ix) > 0xFFFFFFFF:
            raise ValueError("顶点或索引数量超出 32 位计数范围")
        for i, v in enumerate(vs):
            _check_vertex(v, f"{tag}.vertices[{i}]")
            vertices.extend(_VERTEX.pack(*v["position"], *v["normal"], *v["color"], *v["uv"], *v["tangent"]))
        indices.extend(struct.pack(f"<{len(ix)}I", *(nv + k for k in ix)))
        draws.extend(_DRAW.pack(0, 4, nv, len(vs), ni, len(ix)))
    header = _HEADER.pack(FORMAT.encode("ascii"), 1, 1, len(parts)) + _DECL
    counts = _COUNTS.pack(len(vertices) // _VERTEX.size, _VERTEX.size, len(indices) // 4, 2)
    return b"".join((header, counts, vertices, indices, draws))


def read(blob: bytes) -> dict:
    """Decode the supported contiguous layout to a JSON model with local strip indices."""
    if len(blob) < _START:
        raise ValueError("G1EM 文件头不完整")
    magic, word8, streams, count = _HEADER.unpack_from(blob)
    if (magic, word8, streams) != (b"ME1G1000", 1, 1) or count == 0:
        raise ValueError("仅支持 ME1G1000 的非空单流特效网格")
    if blob[_HEADER.size:_START - _COUNTS.size] != _DECL:
        raise ValueError("顶点字段声明与自制特效网格不一致")
    nv, stride, ni, kind = _COUNTS.unpack_from(blob, _START - _COUNTS.size)
    if (stride, kind) != (_VERTEX.size, 2):
        raise ValueError("仅支持 32 字节顶点、32 位条带索引")
    index_at = _START + nv * stride
    draw_at = index_at + 4 * ni
    if draw_at + count * _DRAW.size != len(blob):
        raise ValueError("顶点、索引或子网格表长度与文件不符")
    parts = []
    next_v = next_i = 0
    for j in range(count):
        tag = f"meshes[{j}]"
        stream, mode, v0, vn, i0, n = _DRAW.unpack_from(blob, draw_at + j * _DRAW.size)
        if (stream, mode) != (0, 4):
            raise ValueError(f"{tag} 不是本格式的三角条带")
        if (v0, i0) != (next_v, next_i) or vn < 3 or n < 3 or v0 + vn > nv or i0 + n > ni:
            raise ValueError(f"{tag} 的顶点或索引区间不连续、越界或过短")
        ix = [k - v0 for k in struct.unpack_from(f"<{n}I", blob, index_at + i0 * 4)]
        _check_indices(ix, vn, f"{tag}.indices")
        vs = []
        for i in range(vn):
            q = _VERTEX.unpack_from(blob, _START + (v0 + i) * stride)
            v = dict(position=list(q[:4]), normal=list(q[4:8]), color=list(q[8:12]),
                     uv=list(q[12:14]), tangent=list(q[14:18]))
            _check_vertex(v, f"{tag}.vertices[{i}]")
            vs.append(v)
        parts.append({"vertices": vs, "indices": ix})
        next_v, next_i = v0 + vn, i0 + n
    if (next_v, next_i) != (nv, ni):
        raise ValueError("子网格记录未覆盖全部顶点或索引")
    return {"format": FORMAT, "meshes": parts}


def triangles(indices):
    """Yield the oriented, distinct-index triples in a strip, including zero-area faces."""
    for i in range(len(indices) - 2):
        a, b, c = indices[i:i+3]
        if a != b and b != c and c != a:
            yield (c, b, a) if i & 1 else (a, b, c)


def _measure(index, part):
    # Blender 4.5 embeds Python 3.11, before math.sumprod.
    def dot3(a, b):
        return math.fsum(a[i] * b[i] for i in range(3))

    vs, ix = part["vertices"], part["indices"]
    def limits(name, dimensions):
        axes = list(zip(*(v[name] for v in vs)))[:dimensions]
        return [min(a) for a in axes], [max(a) for a in axes]
    lo, hi = limits("position", 3)
    uv_lo, uv_hi = limits("uv", 2)
    color_lo, color_hi = limits("color", 4)
    normal_err = max(abs(math.hypot(*v["normal"][:3]) - 1) for v in vs)
    tangent_err = max(abs(math.hypot(*v["tangent"][:3]) - 1) for v in vs)
    orth_err = max(abs(dot3(v["normal"], v["tangent"])) for v in vs)
    count = degenerate = winding = 0
    for face in triangles(ix):
        count += 1
        a, b, c = [vs[i]["position"] for i in face]
        x, y, z = (b[j] - a[j] for j in range(3))
        u, v, w = (c[j] - a[j] for j in range(3))
        cross = (y*w - z*v, z*u - x*w, x*v - y*u)
        if math.hypot(*cross) < 1e-10:
            degenerate += 1
        elif sum(dot3(cross, vs[i]["normal"]) for i in face) <= 0:
            winding += 1
    unused = len(vs) - len(set(ix))
    ok = bool(count and not (unused or winding or degenerate) and max(normal_err, tangent_err, orth_err) < 0.001)
    return dict(index=index, vertex_count=len(vs), index_count=len(ix), triangle_count=count,
                stitches=len(ix) - 2 - count, degenerate=degenerate, winding_issues=winding,
                unused_vertices=unused, xyz_min=lo, xyz_max=hi,
                bounds=[max(abs(a), abs(b)) for a, b in zip(lo, hi)],
                uv_min=uv_lo, uv_max=uv_hi, color_min=color_lo, color_max=color_hi,
                normal_length_error=normal_err, tangent_length_error=tangent_err,
                orthogonality_error=orth_err, ok=ok)


def summary(blob: bytes) -> dict:
    """Measure stored vertices and strip winding. Structural errors raise ValueError."""
    model = read(blob)
    measured = [_measure(i, part) for i, part in enumerate(model["meshes"])]
    same = encode(model) == blob
    return dict(format=FORMAT, bytes=len(blob), sha256=hashlib.sha256(blob).hexdigest(),
                mesh_count=len(measured), vertex_count=sum(m["vertex_count"] for m in measured),
                index_count=sum(m["index_count"] for m in measured),
                triangle_count=sum(m["triangle_count"] for m in measured),
                roundtrip=same, ok=same and all(m["ok"] for m in measured), meshes=measured)


def _run(args) -> int:
    from ..files import emit, write_new

    if args.mesh_action == "import":
        blob = encode(json.loads(args.source.read_text(encoding="utf-8-sig")))
    else:
        blob = args.source.read_bytes()
    report = summary(blob)
    if args.mesh_action == "export":
        model = json.dumps(read(blob), ensure_ascii=False, allow_nan=False, indent=2)
        write_new(args.output, (model + "\n").encode("utf-8"))
    elif args.mesh_action == "import" and report["ok"]:
        write_new(args.output, blob)
    return emit(report)


def register(subparsers):
    """Register mesh commands under the project's shared argument parser."""
    parser = subparsers.add_parser("mesh", help="制作、查验和导出自制 G1EM 特效网格")
    actions = parser.add_subparsers(dest="mesh_action", required=True)
    for name, help_text, src, dest in (
        ("inspect", "检查几何、索引、正反面和字节往返", "G1EM", None),
        ("export", "导出为局部索引的可编辑 JSON", "G1EM", "JSON"),
        ("import", "将源 JSON 编成自制特效网格并回读验证", "JSON", "G1EM"),
    ):
        action = actions.add_parser(name, help=help_text)
        action.add_argument("source", type=Path, metavar=src)
        if dest:
            action.add_argument("output", type=Path, metavar=dest)
        action.set_defaults(func=_run)
