"""Cross-check our mesh counts and layer selection using an offline G1 Viewer release."""
from __future__ import annotations

import json
import mimetypes
from pathlib import Path
import re
from urllib.parse import urlsplit
from zipfile import ZipFile, BadZipFile

from . import audit, emitter, mesh
from .files import emit, new_path, number, sha, write_new
from .resources import Package

REV = "bb29c2120e588a5b4494380efc94bcc3ee83dc16"
VIEWER = Path(__file__).resolve().parents[3] / "_reference" / f"G1Viewer-{REV[:12]}.zip"
ARCHIVE_SHA = "788c021fff106e932cebb878c6b601e9b404cfe742d902b731c0e44d6d775ad0"
ORIGIN = "http://127.0.0.1"


def _from_spec(path, raw, codec):
    spec = audit.read_spec(path)
    if raw is not None and raw not in spec["follow"]:
        raise ValueError(f"{raw} 未列在清单的 follow 中")
    report = audit.run(path, codec=codec)
    if not report["ok"]:
        raise ValueError(f"清单检查未通过 {report['summary']['errors']}，单独诊断请使用 --mesh")
    pkg = Package(spec["payload"] / "package", codec=codec, base=spec.get("base_package"),
                  streams=spec["base_streams"])
    if raw is None:
        if report["reference_model"] is None:
            raise ValueError("参考模型预览需要 mount_library")
        selected = [(report["reference_model"]["g1m"], "g1m")]
    else:
        target = report["routes"][raw]
        selected = [(target["g1em"], "g1em"), (target["g1e"], "g1e"),
                    (target["texture"]["g1t"], "g1t")]
    assets = {}
    for key, suffix in selected:
        data = pkg.read(number(key))
        if sha(data) != report["resources"][key]["sha256"]:
            raise ValueError(f"复读时资源已变动 {key}")
        assets[f"{key}.{suffix}"] = data
    return assets


def _inputs(args):
    if args.spec:
        if (args.raw is None and not args.reference) or args.emitter or args.texture:
            raise ValueError("--spec 需配 --raw 或 --reference，手动选文件请用 --mesh")
        return _from_spec(args.spec, args.raw, args.codec)
    if args.raw is not None or args.reference:
        raise ValueError("--raw 和 --reference 用于清单预览")
    if args.model:
        if args.emitter or args.texture:
            raise ValueError("普通模型预览仅支持单个解压后的 G1M")
        return {args.model.stem + ".g1m": args.model.read_bytes()}
    blob = args.mesh.read_bytes()
    if args.mesh.suffix.lower() == ".json":
        blob = mesh.encode(json.loads(blob))
    assets = {args.mesh.stem + ".g1em": blob}
    for path, ext in ((args.emitter, ".g1e"), (args.texture, ".g1t")):
        if path:
            assets[path.stem + ext] = path.read_bytes()
    return assets


def verify_draws(text, model, layer=None):
    """Compare visible G1 Viewer draw rows to independently measured strip triangles."""
    matches = re.findall(r"#(\d+) (\d+) tris? · buf 0 v(\d+)\+(\d+)", text)
    draws = [[int(v) for v in m] for m in matches]
    expected = []
    first = 0
    for part in model["meshes"]:
        expected.append([part["index"], part["triangle_count"], first, part["vertex_count"]])
        first += part["vertex_count"]
    if draws != expected:
        raise ValueError(f"G1 Viewer 子网格与复读结果不符，实际 {draws}，期望 {expected}")
    if layer is not None:
        binding = f"models {layer['index']}, tex {layer['slot']}"
        if binding not in text:
            raise ValueError(f"G1 Viewer 未识别指定层 {binding}")
    return [draw[1] for draw in draws]


def _page(page, assets, model, layer, has_texture):
    page.goto(ORIGIN + "/index.html", wait_until="networkidle")
    page.locator("#file-input").set_input_files([
        {"name": name, "mimeType": "application/octet-stream", "buffer": blob}
        for name, blob in assets.items()])
    if model is None:
        page.locator('select[title^="G1M v"]').first.wait_for()
        page.get_by_text("Inspector", exact=True).first.click()
        page.get_by_text("file size", exact=True).first.wait_for()
        rows = page.locator("body").inner_text().splitlines()
        details = next((s for s in rows if s.startswith("G1M v")), None)
        if not details or rows[rows.index("file size")+1] != str(len(next(iter(assets.values())))):
            raise ValueError("预览器识别的 G1M 长度不符")
        info = dict(model=details)
        for label in ("bbox min", "bbox max"):
            if label in rows:
                info[label.replace(" ", "_")] = rows[rows.index(label)+1]
        page.get_by_text("⌖ fit", exact=True).first.click()
        return info, page.screenshot()
    group = page.get_by_text(f"Effect models ({model['mesh_count']})", exact=True).first
    group.wait_for(state="visible")
    if layer is not None:
        page.get_by_text("Mesh managers (1)", exact=True).first.click()
    group.click()
    text = page.locator("body").inner_text()
    triangles = verify_draws(text, model, layer)
    texture = None
    if has_texture:
        # The release's status label can remain at "decoding" after success.
        # Check the displayed format and actual image panel instead.
        page.get_by_text("Textures", exact=True).first.click()
        page.get_by_text("3D view", exact=True).first.wait_for()
        panel = page.locator("body").inner_text()
        match = re.search(r"[^\r\n]+\.g1t #0\s+([^\r\n]+)\s+mip 0", panel, flags=re.I)
        if not match:
            raise ValueError("G1 Viewer 未识别 G1T 的首张图像")
        texture = match[1].strip()
        page.get_by_text("3D view", exact=True).first.click()
        page.get_by_text("Scene", exact=True).first.click()
    page.get_by_text("⌖ fit", exact=True).first.click()
    page.wait_for_load_state("networkidle")
    return dict(triangles=triangles, texture=texture, layer=layer["index"] if layer else None), page.screenshot()


def render(viewer, assets):
    try:
        from playwright.sync_api import sync_playwright, Error
    except ImportError as exc:
        raise ValueError("preview 需要 Playwright Python 和它的 Chromium") from exc
    if sha(viewer.read_bytes()) != ARCHIVE_SHA:
        raise ValueError(f"预览器 ZIP 与已核对的 G1 Viewer {REV[:12]} 不同，见 README")
    files = {Path(name).suffix: blob for name, blob in assets.items()}
    model = mesh.summary(files[".g1em"]) if ".g1em" in files else None
    if model is None and not files.get(".g1m", b"").startswith(b"_M1G"):
        raise ValueError("普通模型仅支持解压后的小端 G1M")
    if model is not None and not model["ok"]:
        raise ValueError("网格未通过离线检查")
    layer = emitter.summary(files[".g1e"]) if ".g1e" in files else None
    if layer and (model is None or layer["index"] >= model["mesh_count"]):
        raise ValueError("发射器指定的子网格不存在")
    prefix = f"G1Viewer-{REV}/"
    with ZipFile(viewer) as archive, sync_playwright() as pw:
        def local_only(route):
            request = route.request
            url = urlsplit(request.url)
            name = url.path.lstrip("/")
            if (request.method != "GET" or url.scheme != "http" or url.netloc != "127.0.0.1"
                    or prefix + name not in archive.namelist()):
                route.abort()
                return
            mime = {".js": "application/javascript", ".html": "text/html; charset=utf-8",
                    ".wasm": "application/wasm"}.get(Path(name).suffix)
            policy = ("default-src 'self' blob: data: 'unsafe-inline' 'wasm-unsafe-eval'; "
                      "connect-src 'self' blob: data:; form-action 'none'; base-uri 'none'; frame-src 'none'")
            route.fulfill(status=200, body=archive.read(prefix + name),
                          content_type=mime or mimetypes.guess_type(name)[0] or "application/octet-stream",
                          headers={"Content-Security-Policy": policy})

        try:
            browser = pw.chromium.launch(headless=True, executable_path=pw.chromium.executable_path,
                                         args=["--enable-unsafe-swiftshader", "--disable-background-networking"])
            try:
                context = browser.new_context(offline=True, accept_downloads=False, service_workers="block",
                                              viewport={"width": 1480, "height": 940})
                context.route("**/*", local_only)
                page = context.new_page()
                page.set_default_timeout(12000)
                failures = []
                page.on("pageerror", lambda exc: failures.append(str(exc)))
                observed, png = _page(page, assets, model, layer, ".g1t" in files)
                if failures:
                    raise ValueError(f"G1 Viewer 页面错误 {failures[0]}")
            finally:
                browser.close()
        except Error as exc:
            raise ValueError(f"离线预览失败 {exc}") from exc
    report = dict(ok=True, offline=True, viewer=REV, **observed,
                  inputs={name: sha(data) for name, data in assets.items()})
    return report, png


def _run(args):
    new_path(args.out)
    assets = _inputs(args)
    try:
        report, image = render(args.viewer, assets)
    except BadZipFile as exc:
        raise ValueError("预览器 ZIP 损坏") from exc
    write_new(args.out, image)
    return emit(dict(report, output=str(args.out)))


def register(commands):
    parser = commands.add_parser("preview", help="用本地 G1 Viewer 和 Playwright 交叉检查并截取 PNG")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--spec", type=Path, help="通过 audit 的清单，配 --raw 或 --reference")
    source.add_argument("--mesh", type=Path, help="手动指定单个 G1EM 或网格 JSON")
    source.add_argument("--model", type=Path, help="手动指定单个解压 G1M，查看结构和几何")
    selected = parser.add_mutually_exclusive_group()
    selected.add_argument("--raw", type=number, help="清单内的 03 特效号")
    selected.add_argument("--reference", action="store_true", help="清单内的挂接参考模型，几何与骨架信息")
    parser.add_argument("--emitter", type=Path, help="手动指定 G1E")
    parser.add_argument("--texture", type=Path, help="手动指定 G1T")
    parser.add_argument("--viewer", type=Path, default=VIEWER, help="G1 Viewer 固定版本 ZIP")
    parser.add_argument("--codec", type=Path, help="清单模式的 animation 目录")
    parser.add_argument("--out", type=Path, required=True, help="新的 PNG 路径")
    parser.set_defaults(func=_run)
