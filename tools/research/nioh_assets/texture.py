"""Adapt the locally installed kassent mapping database and G1T toolkit."""
from __future__ import annotations

import io
import json
import math
import os
from pathlib import Path
import tempfile

from .files import emit, hx, load_tool, number, sha, write_new
from . import mesh

# The inspected upstream revision is listed in README.md. Report drift, don't hide it.
DB_SHA = "734cba8e2f753f7030c1507276852e8a08f1afdd835d0495aab7ae0c8caef861"
TOOL_SHA = "92f85730271b048bd082cc9f8c144a153ccd4f405cc4b51fb71995840341aecf"


def lookup(database, model):
    raw = Path(database).read_bytes()
    data = json.loads(raw)
    if not isinstance(data, dict) or not isinstance(data.get("mappings"), list):
        raise ValueError("需要 all_g1m2glt_agg.json 的 mappings 数组")
    matches = [r for r in data["mappings"] if number(r.get("g1m_hash")) == model]
    return dict(ok=bool(matches), g1m=hx(model), rows=len(data["mappings"]),
                database_sha256=sha(raw), pinned_database=sha(raw) == DB_SHA,
                matches=matches)


def _entry(texture):
    return dict(index=texture.index, width=texture.width, height=texture.height,
                depth=texture.depth, mips=texture.mip_count, streaming=texture.is_streaming,
                dxgi=texture.dxgi_format(), format_id=texture.format_id,
                pixel_sha256=sha(texture.image_data))


def uv_windows(blob: bytes, dds: bytes):
    """Source UV extents, plus a point-sampled mip-0 diagnostic, before shader transforms."""
    from PIL import Image
    with Image.open(io.BytesIO(dds)) as image:
        width, height = image.size
        if image.mode not in ("RGB", "RGBA"):
            raise ValueError(f"目前 UV 顶点取样只核对 RGB 和 RGBA，实际为 {image.mode}")
        pixels = image.load()
        layers = []
        for i, part in enumerate(mesh.read(blob)["meshes"]):
            uv = [v["uv"] for v in part["vertices"]]
            lo, hi = [[fn(axis) for axis in zip(*uv)] for fn in (min, max)]
            span = [(b-a)*size for a, b, size in zip(lo, hi, image.size)]
            addresses = {(math.floor(u*width) % width, math.floor(v*height) % height) for u, v in uv}
            values = {pixels[xy] for xy in addresses}
            low, high = [[fn(axis) for axis in zip(*values)] for fn in (min, max)]
            layers.append(dict(index=i, uv_min=lo, uv_max=hi, span_texels=span,
                               unique_addresses=len(addresses), unique_values=len(values),
                               channel_min=low, channel_max=high))
    return dict(image_size=[width, height], channels=image.mode, sampling="raw UV, mip 0, nearest, repeat",
                g1em_sha256=sha(blob), dds_sha256=sha(dds), layers=layers)


def _import(tool, bank, index, dds):
    # Keep dimensions, mip count, format and payload length. Ask the same codec
    # to read back every image before publishing even one edited texture.
    tool.apply_dds_to_texture(bank.textures[index], tool.parse_dds(str(dds)), strict_streaming=True)
    target = [_entry(t) for t in bank.textures]
    data = bank.serialize()
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / "check.g1t"
        path.write_bytes(data)
        again = tool.G1TFile.parse(str(path))
    if (again.version_ascii != bank.version_ascii or again.platform != bank.platform
            or [_entry(t) for t in again.textures] != target):
        raise ValueError("G1T 复读后图像或布局与预期不一致")
    return data


def _run(args):
    folder = args.mapping or os.environ.get("NIOH3_MAPPING_DIR")
    if not folder:
        raise ValueError("请用 --mapping 或 NIOH3_MAPPING_DIR 指定可信的 mapping-database 目录")
    if args.texture_op == "lookup":
        return emit(lookup(Path(folder) / "all_g1m2glt_agg.json", args.g1m))
    script = Path(folder) / "g1t_tool_v2.py"
    tool = load_tool(script)
    tool_hash = sha(script.read_bytes())
    original = args.g1t.read_bytes()
    bank = tool.G1TFile.parse(str(args.g1t))
    report = dict(ok=True, g1t_sha256=sha(original), tool_sha256=tool_hash,
                  pinned_tool=tool_hash == TOOL_SHA, platform=bank.platform,
                  version=bank.version_ascii, textures=[_entry(t) for t in bank.textures])
    if args.texture_op == "inspect" and args.mesh:
        if not 0 <= args.index < len(bank.textures):
            raise ValueError("G1T 中没有该图像序号")
        report.update(index=args.index, uv=uv_windows(args.mesh.read_bytes(),
                                                     tool.build_dds(bank.textures[args.index])))
    if args.texture_op != "inspect":
        if not 0 <= args.index < len(bank.textures):
            raise ValueError("G1T 中没有该图像序号")
        if args.texture_op == "export":
            data = tool.build_dds(bank.textures[args.index])
        else:
            data = _import(tool, bank, args.index, args.dds)
            report.update(reread=True, byte_identical=data == original,
                          edited=_entry(bank.textures[args.index]))
        write_new(args.out, data)
        report.update(index=args.index, output=str(args.out), output_sha256=sha(data))
    return emit(report)


def register(commands):
    group = commands.add_parser("texture", help="复用 kassent 的 G1M 贴图映射库和 G1T / DDS 工具")
    sub = group.add_subparsers(dest="texture_op", required=True)
    for op, help_text in (("lookup", "按 G1M 资源号查所有映射"),
                          ("inspect", "读取 G1T 的图像元数据"),
                          ("export", "导出单项 DDS"), ("import", "将同规格 DDS 合到新的 G1T")):
        command = sub.add_parser(op, help=help_text)
        command.set_defaults(func=_run)
        command.add_argument("--mapping", type=Path, help="可信目录，默认读 NIOH3_MAPPING_DIR")
        if op == "lookup":
            command.add_argument("g1m", type=number, help="普通模型资源号")
        else:
            command.add_argument("g1t", type=Path, help="已解压的 G1T")
        if op == "import":
            command.add_argument("dds", type=Path)
        if op == "inspect":
            command.add_argument("--mesh", type=Path, help="附带 G1EM 时核对各层 UV 跨度及顶点取样")
        if op in ("inspect", "export", "import"):
            command.add_argument("--index", type=int, default=0, help="图像序号，默认 0")
        if op in ("export", "import"):
            command.add_argument("--out", type=Path, required=True, help="新文件路径")
