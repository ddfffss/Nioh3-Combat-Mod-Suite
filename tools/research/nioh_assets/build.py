"""Rebuild one shared G1EM and its authored G1E layers without repacking the game."""
from __future__ import annotations

import json
from pathlib import Path

from . import audit, mesh, routes, timeline
from .files import emit, hx, new_path, sha, write_new
from .kids import Kids
from .resources import Package


def compose(template, model, layers):
    """Build every layer in memory. An invalid final index must leave no earlier outputs."""
    blob = mesh.encode(model)
    stats = mesh.summary(blob)
    if not stats["ok"]:
        raise ValueError("G1EM 未通过检查，请先用 mesh inspect 核对几何")
    planned = {rid: routes.build_layer(template, stats, settings) for rid, settings in layers.items()}
    return blob, planned


def run(spec_path, output, *, codec=None, source=None):
    output = new_path(output)
    spec = audit.read_spec(spec_path)
    if not spec["follow"] or "template" not in spec:
        raise ValueError("build 需要清单内的原生 template 和 follow 各层")
    package = Package(spec["payload"] / "package", codec=codec, base=spec.get("base_package"),
                      streams=spec["base_streams"])
    table = timeline.effect_table(audit._entry(spec.get("archive03", spec["payload"] / "archive"), 3, 690))
    master = Kids(package.read(routes.MASTER, routes.KIDS))
    template = package.read(spec["template"], 0xB097D41F)
    models = set()
    layers = {}
    bindings = {}
    for raw, layer in spec["follow"].items():
        if raw not in table or table[raw][2] & 0x2000:
            raise ValueError(f"{raw} 需要 03 普通特效表中已登记的资源")
        ec = table[raw][1]
        if master.kind(ec) != 0xEC5647E9:
            raise ValueError(f"{raw} 的特效对象类型不符")
        rid = master.one(ec, 0x96D20025)
        models.add(master.one(ec, 0x8D69C872))
        if rid in layers or rid == spec["template"]:
            raise ValueError(f"输出编号重复或与模板重合 {hx(rid)}")
        layers[rid] = layer
        bindings[raw] = hx(rid)
    if len(models) != 1:
        raise ValueError("请按每组共用一个 G1EM 的发射器分别制作")
    mid = models.pop()
    original = package.read(mid, 0x4D0102AC)
    if source is not None and source.suffix.lower() == ".json":
        model = json.loads(source.read_bytes())
    else:
        model = mesh.read(original if source is None else source.read_bytes())
    blob, generated = compose(template, model, layers)
    files = {f"{hx(mid)}.g1em": (blob, original)}
    for rid, data in generated.items():
        files[f"{hx(rid)}.g1e"] = data, package.read(rid, 0xB097D41F)
    report = dict(offline=True, template=hx(spec["template"]), template_sha256=sha(template),
                  source=str(source) if source else hx(mid), layers=bindings,
                  files={name: dict(sha256=sha(data), original=sha(base), identical=data == base)
                         for name, (data, base) in files.items()})
    output.mkdir(parents=True, exist_ok=False)
    for name, (data, _) in files.items():
        write_new(output / name, data)
        if (output / name).read_bytes() != data:
            raise ValueError(f"落盘复读不同 {name}")
    write_new(output / "manifest.json", (json.dumps(report, indent=2, ensure_ascii=False)+"\n").encode())
    return dict(report, output=str(output), ok=True)


def _run(args):
    return emit(run(args.spec, args.out, codec=args.codec, source=args.mesh))


def register(commands):
    parser = commands.add_parser("build", help="从原生模板重建一个共用网格和对应的多层 G1E 散件")
    parser.add_argument("spec", type=Path, help="含 template 和 follow 的武技清单")
    parser.add_argument("--out", type=Path, required=True, help="新的离线目录")
    parser.add_argument("--mesh", type=Path, help="自制 JSON 或 G1EM，默认复读清单中的现有网格")
    parser.add_argument("--codec", type=Path, help="可信 animation 目录，默认读 NIOH3_ANIMATION_DIR")
    parser.set_defaults(func=_run)
