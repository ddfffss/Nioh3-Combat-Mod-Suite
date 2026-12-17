"""Position edits on existing Nioh 3 DX11 G1M/G1MS. The upstream code never opens the input."""
from __future__ import annotations

from contextlib import redirect_stdout
from functools import lru_cache
import io
import math
from pathlib import Path
import struct
import sys

from .files import sha

REV = "5622efa7e279272890db01e4c05d688386683458"
UPSTREAM = Path(__file__).resolve().parents[3] / "_reference" / f"Nioh3-G1MS-{REV[:12]}.zip"
ARCHIVE_SHA = "a0d901ee485c6d052477d0aad01e7eb057d0853a6fac95c57ce15f846bdb4f33"
XYZ = struct.Struct("<3f")
QUANTIZED = struct.Struct("<3H")


@lru_cache(maxsize=1)
def _codec():
    if not UPSTREAM.is_file() or sha(UPSTREAM.read_bytes()) != ARCHIVE_SHA:
        raise ValueError(f"请按上游工具.md 准备已核验的 vlyro ZIP · {UPSTREAM}")
    # Preflight these before importing a tool which prompts on dependency errors.
    import numpy
    import pyquaternion
    names = ("lib_fmtibvb", "g1m_export_meshes", "nioh3_g1ms_export_meshes", "nioh3_g1ms_import_meshes")
    saved = {k: sys.modules.pop(k) for k in names if k in sys.modules}
    sys.path.insert(0, str(UPSTREAM / f"Nioh3-G1MS-{REV}"))
    try:
        import nioh3_g1ms_export_meshes as reader
        import nioh3_g1ms_import_meshes as writer
        return reader, writer
    finally:
        sys.path.pop(0)
        for k in names:
            sys.modules.pop(k, None)
        sys.modules.update(saved)


def geometry(blob):
    """Distinguish both containers by section tables. SM1G is shared skeleton data."""
    if len(blob) < 24 or blob[:8] != b"_M1G9300":
        raise ValueError("普通模型和流式模型需要 _M1G9300")
    size, offset, _, count = struct.unpack_from("<4I", blob, 8)
    if size != len(blob) or not 24 <= offset <= size:
        raise ValueError("G1M 头部长度或块起点错误")
    at = None
    for _ in range(count):
        if offset + 12 > size:
            raise ValueError("G1M 块头越界")
        length, = struct.unpack_from("<I", blob, offset + 8)
        if length < 12 or offset + length > size:
            raise ValueError("G1M 块长度越界")
        if blob[offset:offset+4] == b"GM1G":
            if at is not None:
                raise ValueError("只支持单个 GM1G 几何块")
            at = offset
            geom = blob[offset:offset+length]
        offset += length
    if offset != size or at is None or len(geom) < 48:
        raise ValueError("缺少完整的 GM1G 或块没有覆盖文件")
    if geom[:8] != b"GM1G5400" or geom[12:16] != b"DX11":
        raise ValueError("目前只核过 DX11 GM1G5400")
    sections, = struct.unpack_from("<I", geom, 44)
    if sections not in (9, 22):
        raise ValueError(f"尚未核对含 {sections} 个分段的 GM1G")
    offset = 48
    for expected in range(0x10001, 0x10001 + sections):
        if offset + 12 > len(geom):
            raise ValueError("GM1G 分段头截断")
        tag, length = struct.unpack_from("<II", geom, offset)
        if tag != expected or length < 12 or offset + length > len(geom):
            raise ValueError(f"GM1G 分段 {expected:#x} 编号或长度不符")
        offset += length
    if offset != len(geom):
        raise ValueError("GM1G 分段长度之和不符")
    return at, geom, "G1MS" if sections == 22 else "G1M"


def _bounds(rows):
    return [fn(axis) for fn in (min, max) for axis in zip(*rows)]


def _faces(indices, count):
    if (not indices or len(indices) % 3 or min(indices) < 0 or max(indices) >= count):
        raise ValueError("三角形索引数量或顶点号错误")
    # Several streaming meshlets can reference the same triangle. A Blender mesh
    # gets one face per unordered triple. The real index tables are never rebuilt.
    unique = {}
    for i in range(0, len(indices), 3):
        triangle = indices[i:i+3]
        if len(set(triangle)) != 3:
            raise ValueError("模型含重复顶点号的退化面")
        unique.setdefault(tuple(sorted(triangle)), triangle)
    return list(unique.values())


def _check_region(block, buffer):
    start = buffer["offset"]
    if (buffer["count"] < 1 or start < block["offset"] + 12
            or start + buffer["stride"] * buffer["count"] > block["offset"] + block["size"]):
        raise ValueError(f'{block["type"]} 数据超出本段边界')


def _attributes(decl, index, streamed):
    attrs = decl["attributes_list"]
    position = (0, "R16G16B16A16_UINT") if streamed else (0, "R32G32B32_FLOAT")
    uv = (16, "R32G32_FLOAT") if streamed else (20, "R16G16_FLOAT")
    layout = {a["semantic"]: (a["offset"], a["dataType"]) for a in attrs}
    if (tuple(decl["buffer_list"]) != (index,) or len(attrs) != 4
            or any(a["bufferID"] or a["layer"] for a in attrs)
            or layout != dict(POSITION=position, NORMAL=(8 if streamed else 12, "R16G16B16A16_FLOAT"),
                              TEXCOORD=uv, TANGENT=(24, "R16G16B16A16_FLOAT"))):
        raise ValueError(f"第 {index} 组顶点不符合已验证的刚性布局，暂不支持蒙皮、布料或多 UV")
    return uv[0], struct.Struct("<2f" if streamed else "<2e")


class Model:
    """One indexed Blender part per rigid draw. Vertex slots and stream offsets stay here."""

    def __init__(self, blob: bytes):
        self.blob = blob
        self.at, geom, kind = geometry(blob)
        self.view = dict(format=kind, sha256=sha(blob), parts=[])
        self.streamed = kind == "G1MS"
        self.box = list(struct.unpack_from("<6f", geom, 20))
        self.offsets = []
        self.counts = []
        self.quant = None
        reader, writer = _codec()
        try:
            # This revision prints every section number during parsing.
            with redirect_stdout(io.StringIO()):
                meta = reader.parseG1MS_GM1G(geom, "<")
            sections = {s["type"]: s for s in meta["sections"]}
            if self.streamed:
                self.quant = sections["UNKNOWN_0001000A"]
                quant = self.quant["data"]
                if len(quant) != 1 or not 0 < quant[0]["radius"] < math.inf:
                    raise ValueError("G1MS 只支持单组有效量化中心和半径")
            vertex = sections["VERTEX_BUFFERS"]
            index = sections["INDEX_BUFFER"]
            attrs = sections["VERTEX_ATTRIBUTES"]["data"]
            draws = sections["SUBMESH"]["data"]
            if (not draws or len(draws) != len(vertex["data"]) or len(draws) != len(attrs)
                    or {d["vertexBufferIndex"] for d in draws} != set(range(len(draws)))):
                raise ValueError("需要每次绘制独占一份连续的顶点流")
            for i, draw in enumerate(draws):
                v = draw["vertexBufferIndex"]
                vb = vertex["data"][v]
                ib = index["data"][draw["indexBufferIndex"]]
                if vb["stride"] != 32 or draw["indexBufferPrimType"] != 3:
                    raise ValueError(f"第 {i} 组需要 32 字节顶点和三角形列表")
                _check_region(vertex, vb)
                _check_region(index, ib)
                uv_offset, uv_pair = _attributes(attrs[v], v, self.streamed)
                points = writer.decode_original_position_rows(meta, geom, draw, "<")
                if not points or len(points) != vb["count"]:
                    raise ValueError(f"第 {i} 组顶点数不符")
                if self.streamed:
                    mapping = sections["UNKNOWN_00010010"]["data"]
                    descriptors = sections["UNKNOWN_0001000C"]["data"]
                    owners = [r["meshletIndex"] for r in mapping if r["submeshIndex"] == i]
                    ids = writer.rebuild_original_meshlet_indices(meta, geom, i, "<")
                    if not owners or len(ids) != 3*sum(descriptors[k]["triangleCount"] for k in owners):
                        raise ValueError(f"第 {i} 组 meshlet 索引不完整")
                else:
                    if draw["vertexBufferOffset"] != 0 or draw["vertexCount"] != vb["count"]:
                        raise ValueError("G1M 绘制未覆盖独立顶点流")
                    begin, count = draw["indexBufferOffset"], draw["indexCount"]
                    ids = writer.read_index_buffer_values(geom, ib, "<")[begin:begin+count]
                    if len(ids) != count:
                        raise ValueError("G1M 索引范围越界")
                faces = _faces(ids, len(points))
                offset = vb["offset"]
                uv = [uv_pair.unpack_from(geom, offset + 32*j + uv_offset) for j in range(len(points))]
                if not all(math.isfinite(x) for rows in (points, uv) for row in rows for x in row):
                    raise ValueError("模型坐标或 UV 非有限数")
                self.offsets.append(self.at + offset)
                self.counts.append(len(ids)//3)
                self.view["parts"].append(dict(positions=points, faces=faces, uv=uv,
                                               material=draw["materialIndex"], bone=draw["boneIndex"]))
        except (KeyError, IndexError, TypeError, struct.error, RuntimeError) as exc:
            raise ValueError(f"{kind} 结构无法完整解码 · {exc}") from exc

    def summary(self):
        parts = self.view["parts"]
        return dict(format=self.view["format"], sha256=self.view["sha256"],
                    mesh_count=len(parts), vertex_count=sum(len(p["positions"]) for p in parts),
                    triangle_references=sum(self.counts), triangle_count=sum(len(p["faces"]) for p in parts),
                    bounds=self.box, codec=REV, streamed=self.streamed,
                    quantization_step=self.quant["data"][0]["radius"]/32767 if self.streamed else None)

    def _pack(self, points):
        if not self.streamed:
            return [XYZ.pack(*row) for row in points]
        info = self.quant["data"][0]
        step = info["radius"] / 32767
        # The upstream function clamps. Reject overflow before invoking it.
        for point in points:
            for x, c in zip(point, info["center"]):
                if not 0 <= round((x-c)/step + 32768) <= 65535:
                    raise ValueError("G1MS 顶点超出原有量化范围，拒绝截断")
        _, writer = _codec()
        vb = [dict(SemanticName="POSITION", Buffer=points)]
        fmt = dict(stride="36", elements=[dict(SemanticName="POSITION", Format="R32G32B32_FLOAT",
                                                AlignedByteOffset="0")])
        encoded, _ = writer.quantize_positions_to_raw(vb, fmt, self.quant)
        return [QUANTIZED.pack(*row[:3]) for row in encoded[0]["Buffer"]]

    def apply(self, edits):
        parts = self.view["parts"]
        if len(edits) != len(parts):
            raise ValueError("返回的模型分组与原件不符")
        result = bytearray(self.blob)
        touched = rounded = 0
        encoding = QUANTIZED if self.streamed else XYZ
        width = encoding.size // 3
        for part, new, start in zip(parts, edits, self.offsets, strict=True):
            old = part["positions"]
            if len(new) != len(old) or not all(len(p) == 3 and all(map(math.isfinite, p)) for p in new):
                raise ValueError("回传顶点数或位置不符")
            packed = self._pack(new)
            for i, (src, dst, raw) in enumerate(zip(old, new, packed, strict=True)):
                off = start + i*32
                # Blender works in float32. Never requantize an unchanged axis.
                original = XYZ.unpack(XYZ.pack(*src))
                for a in range(3):
                    if original[a] == dst[a]:
                        continue
                    idx = off + a * width
                    component = raw[a*width:(a+1)*width]
                    if result[idx:idx+width] == component:
                        rounded += 1
                    result[idx:idx+width] = component
                touched += result[off:off+encoding.size] != self.blob[off:off+encoding.size]
        if rounded and not touched:
            raise ValueError("改动全部落在同一量化格，未改变任何模型坐标")
        if touched and not self.streamed:
            box = _bounds([p for rows in edits for p in rows])
            struct.pack_into("<6f", result, self.at + 20, *box)
        out = bytes(result)
        check = Model(out)
        step = check.summary()["quantization_step"] or 0
        max_error = 0.0
        for original, actual, expected in zip(parts, check.view["parts"], edits, strict=True):
            if actual["faces"] != original["faces"] or actual["uv"] != original["uv"]:
                raise ValueError("复读后拓扑或 UV 改变")
            before, after = original["positions"], actual["positions"]
            for src, dst, target in zip(before, after, expected, strict=True):
                for a in range(3):
                    if src[a] == dst[a] and XYZ.unpack(XYZ.pack(*src))[a] == target[a]:
                        continue
                    error = abs(dst[a] - target[a])
                    max_error = max(max_error, error)
                    if error > step * 0.50001:
                        raise ValueError("模型复读位置偏差超出量化半格")
                    if self.streamed and not self.box[a]-step <= dst[a] <= self.box[a+3]+step:
                        raise ValueError("G1MS 超出原包围盒，当前不重建流式可见性数据")
            if touched:
                _check_changed_faces(before, after, original["faces"])
        if not touched and out != self.blob:
            raise ValueError("未改点的模型应与原件逐字节相同")
        return out, dict(check.summary(), moved_vertices=touched,
                         rounded_away_components=rounded, max_position_error=max_error,
                         bounds_changed=check.box != self.box, byte_identical=out == self.blob,
                         changed_bytes=sum(a != b for a, b in zip(self.blob, out, strict=True)),
                         reread=True)


def _check_changed_faces(before, after, faces):
    """Moving points may collapse a face even when the index list hasn't changed."""
    def cross(points, face):
        a, b, c = [points[k] for k in face]
        x, y, z = (b[j] - a[j] for j in range(3))
        u, v, w = (c[j] - a[j] for j in range(3))
        return y*w - z*v, z*u - x*w, x*v - y*u

    for face in faces:
        if all(before[k] == after[k] for k in face):
            continue
        a, b = cross(before, face), cross(after, face)
        if any(a) and math.sumprod(a, b) <= 0:
            raise ValueError(f"面 {face} 移点后退化或反向，原法线不再适用")
