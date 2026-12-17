"""Launch a private, offline Blender process. Only this CLI writes final files."""
from __future__ import annotations

import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from .. import mesh, model
from ..files import emit, load_tool, new_path, sha, write_new

HERE = Path(__file__).resolve().parent
PORTABLE = HERE.parents[3] / "_reference/blender-4.5.9-windows-x64/blender.exe"


def executable(path=None):
    target = Path(path or os.environ.get("NIOH3_BLENDER") or PORTABLE).resolve()
    if not target.is_file():
        raise ValueError(f"找不到 Blender，请指定 --blender 或 NIOH3_BLENDER · {target}")
    return target


def invoke(exe, script, args, work):
    """Run a local worker without a user's startup file, add-ons or embedded scripts."""
    env = {k: v for k, v in os.environ.items() if not k.startswith("BLENDER_USER_")}
    env.update(BLENDER_USER_RESOURCES=str(work / "profile"), TEMP=str(work), TMP=str(work))
    command = [str(exe), "--background", "--factory-startup", "--offline-mode", "--disable-autoexec",
               "--python-exit-code", "1", "--python", str(script), "--", *map(str, args)]
    proc = subprocess.run(command, cwd=work, env=env, stdin=subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding="utf-8", errors="replace")
    if proc.returncode:
        lines = [line for line in proc.stdout.splitlines() if line.strip()]
        clue = next((s for s in reversed(lines) if "Error:" in s and not s.startswith("Error:")), None)
        raise ValueError(f"Blender 返回 {proc.returncode} · {clue or proc.stdout[-1200:]}")
    return proc.stdout


def _check_path(path, suffix):
    if path.suffix.lower() != suffix:
        raise ValueError(f"该步骤需要 {suffix} 文件 · {path}")


def _texture(path, work):
    source = path.read_bytes()
    if path.suffix.lower() == ".g1t":
        folder = os.environ.get("NIOH3_MAPPING_DIR")
        if not folder:
            raise ValueError("G1T 预览需要 NIOH3_MAPPING_DIR，或先用 texture export 导出 DDS")
        codec = load_tool(Path(folder) / "g1t_tool_v2.py")
        bank = codec.G1TFile.parse(str(path))
        if len(bank.textures) != 1 or bank.textures[0].depth != 1:
            raise ValueError("请用 texture export --index 单独导出需要的二维 DDS")
        dds = codec.build_dds(bank.textures[0])
    else:
        dds = source
    if len(dds) < 128 or not dds.startswith(b"DDS "):
        raise ValueError("材质参照需要单图 G1T 或 DDS")
    height, width = struct.unpack_from("<II", dds, 12)
    (work / "color.dds").write_bytes(dds)
    return dict(name=path.stem + ".dds", size=[width, height], source_sha256=sha(source),
                dds_sha256=sha(dds))


def run(args):
    op = args.blend_op
    out = new_path(args.out)
    exe = executable(args.blender)
    request = dict(op=op)
    source = None
    ordinary = None
    if op in ("new", "import"):
        _check_path(args.blend, ".blend")
        request["blend"] = str(args.blend.resolve(strict=True))
    if op == "new":
        request["names"] = args.objects
        suffix = ".g1em"
    else:
        source = args.source.read_bytes()
        if source.startswith(b"ME1G1000"):
            suffix = ".g1em"
        elif source.startswith(b"_M1G"):
            if op == "review":
                raise ValueError("review 用于 G1EM 顶点色和贴图对照，普通模型请用 render")
            ordinary = model.Model(source)
            request["model"] = ordinary.view
            suffix = "." + ordinary.view["format"].lower()
        else:
            raise ValueError("按文件头未识别到 G1M、G1MS 或单流 ME1G1000")
    _check_path(out, {"export": ".blend", "render": ".png", "review": ".html"}.get(op, suffix))
    if op == "export" and args.layer is not None:
        if ordinary:
            raise ValueError("导出时的 --layer 仅用于按特效阶段查看 G1EM")
        request["focus"] = args.layer
    with tempfile.TemporaryDirectory(prefix="nioh_blender_") as folder:
        work = Path(folder)
        if source is not None and not ordinary:
            (work / "source.g1em").write_bytes(source)
        if op in ("export", "render", "review") and args.texture:
            request["texture"] = _texture(args.texture, work)
        if op in ("render", "review"):
            request.update(view=args.view, layer=args.layer)
        (work / "request.json").write_text(json.dumps(request, allow_nan=False), encoding="utf-8")
        invoke(exe, HERE / "worker.py", [work], work)
        report = json.loads((work / "result.json").read_bytes())
        if op == "review":
            from .review import page
            data = page(work, source, args.source.name, report)
        elif op in ("export", "render"):
            data = (work / ("work.blend" if op == "export" else "preview.png")).read_bytes()
            if ordinary:
                report.update(ordinary.summary())
        elif ordinary:
            data, details = ordinary.apply(report.pop("points"))
            report.update(details)
        else:
            data = (work / "result.g1em").read_bytes()
            info = mesh.summary(data)
            if not info["ok"] or info["sha256"] != report["sha256"]:
                raise ValueError("Blender 保存的特效网格复读失败")
            report.update(reread=True)
    if not data or not report.get("ok", True):
        raise ValueError("Blender 未生成有效结果")
    if source is not None:
        report["source_sha256"] = sha(source)
    write_new(out, data)
    return dict(report, ok=True, offline=True, operation=op, output=str(out),
                output_bytes=len(data), output_sha256=sha(data))


def _run(args):
    return emit(run(args))


def register(commands):
    group = commands.add_parser("blender", help="用 Blender 编辑普通模型与特效网格，或制作全新 G1EM")
    sub = group.add_subparsers(dest="blend_op", required=True)
    for op, description in (("export", "导出带点编号的 .blend 工作文件"),
                            ("render", "从回编的模型或特效网格直接渲染离线材质参照图"),
                            ("review", "逐层对照 G1EM 的顶点色、贴图和 UV，生成独立 HTML"),
                            ("import", "将编辑结果写入新的同类型文件"),
                            ("new", "用指定的 Blender 对象按顺序生成全新 G1EM")):
        parser = sub.add_parser(op, help=description)
        if op != "new":
            parser.add_argument("source", type=Path, help="原始 G1M、G1MS 或 G1EM 文件")
        if op in ("new", "import"):
            parser.add_argument("blend", type=Path, help="已保存的 .blend 工作文件")
        if op in ("export", "render", "review"):
            parser.add_argument("--texture", type=Path, required=op == "review",
                                help="单图 G1T 或 DDS 材质参照，review 需要此项")
        if op == "export":
            parser.add_argument("--layer", type=int, help="打开 G1EM 时聚焦此层，其他层隐藏并保留")
        if op in ("render", "review"):
            parser.add_argument("--layer", type=int, help="单独显示此子网格，编号从 0 开始")
            parser.add_argument("--view", choices=("auto", "xy", "xz", "yz", "yx", "zx", "zy"), default="auto",
                                help="游戏坐标平面，自动模式按轮廓最长的两轴取景")
        if op == "new":
            parser.add_argument("--object", dest="objects", action="append", required=True,
                                help="对象名，可重复使用，依次生成 0、1、2… 层")
        parser.add_argument("--out", type=Path, required=True, help="新文件路径")
        parser.add_argument("--blender", type=Path, help="可信 Blender 程序，默认用项目便携版")
        parser.set_defaults(func=_run)
