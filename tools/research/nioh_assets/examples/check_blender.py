"""Reproduce the Blender editing, creation and preview workflow on small local samples."""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_katana import RESEARCH, ROOT, SPEC, invoke, require, save
from nioh_assets import audit, blender, emitter
from nioh_assets.files import new_path, sha, write_new

KIT = RESEARCH / "nioh_assets"
NAMES = ("Star", "Halo", "Petals", "Rays")
ORBIT = "5e0aae9a315231a335cf1db9153066aaffe7ad493ec9c41f478a89b327d51d58"
NATIVE = {
    # Extents below are independent of the model adapter, fixed to these SHA-256s.
    # (resource, suffix, hash, first vertex byte, vertex count of first part, X bytes)
    "ordinary": ("0x52453B9E", ".g1m", "71d2976beadbe467e4c58d9d6550ad17b34d7ed143bf9a4899032e8f328e148a",
                 2304, 1349, 4),
    "streamed": ("0x00B5DFDC", ".g1ms", "5cf32a894fa7c9d8d9b6076d3f78d1bdbd4e6289756f6e5ae62b5ae3beee7f58",
                 1452, 2327, 2),
}


def negative(tmp, scene, src, reason):
    target = tmp / ("failed-" + scene + src.suffix)
    args = [sys.executable, "-B", "-I", "-X", "utf8", str(RESEARCH / "martial_assets.py"),
            "blender", "import", str(src), str(tmp / (scene+".blend")), "--out", str(target)]
    proc = subprocess.run(args, cwd=ROOT, capture_output=True, encoding="utf-8")
    require(proc.returncode == 2 and reason in proc.stderr and not target.exists(),
            f"反例 {scene} 应拒绝并且无输出 · {proc.stderr}")
    return proc.stderr.strip()


def check_native(tmp, out, package, preview):
    result = {}
    ordinary_map = tmp / "0xB1BAC6B0.g1t"
    invoke("extract", package, "--id", "0xB1BAC6B0", "--out", ordinary_map)
    for name, (rid, ext, digest, first, count, size) in NATIVE.items():
        src = tmp / (name+ext)
        origin = invoke("extract", package, "--id", rid, "--out", src)
        require(sha(src.read_bytes()) == digest, f"普通或流式原件 {rid} 已变更")
        scene = tmp / (name+".blend")
        args = ["--texture", ordinary_map] if name == "ordinary" else []
        info = invoke("blender", "export", src, *args, "--out", scene)
        if name == "ordinary":
            require(info["texture"]["reopened"], "普通模型重开后内嵌 DDS")
        unchanged = tmp / ("unchanged"+ext)
        verify = invoke("blender", "import", src, scene, "--out", unchanged)
        require(verify["byte_identical"] and unchanged.read_bytes() == src.read_bytes(), name)
        info["output"] = "models/" + scene.name
        write_new(out / info["output"], scene.read_bytes())
        result[name] = dict(id=rid, type=origin["type"], export=info, identical=True)
    require(result["streamed"]["export"]["triangle_references"] == 2186
            and result["streamed"]["export"]["triangle_count"] == 2181, "保留流式重复引用")
    blender.invoke(blender.executable(), KIT / "blender/sample_edits.py", [tmp], tmp)
    for name, (rid, ext, digest, first, count, size) in NATIVE.items():
        src = tmp / (name+ext)
        out_model = tmp / ("edited"+ext)
        info = invoke("blender", "import", src, tmp / (name+"-points.blend"), "--out", out_model)
        old, new = src.read_bytes(), out_model.read_bytes()
        require(sha(old) == digest and sha(new) == info["output_sha256"], f"{name} 输入与输出")
        actual = {j for j, (a, b) in enumerate(zip(old, new, strict=True)) if a != b}
        allowed = {first + 32*i + k for i in range(count) for k in range(size)}
        if name == "ordinary":
            # GM1G begins at 1076. Only the two X box limits and the first part's X may move.
            allowed.update(i + k for i in (1096, 1108) for k in range(4))
            require(info["bounds_changed"] and info["max_position_error"] == 0, "普通包围盒")
            xs = [struct.unpack_from("<f", new, base + i*32)[0]
                  for base, n in ((2304,1349), (45488,180)) for i in range(n)]
            require(struct.unpack_from("<f", new, 1096)[0] == min(xs) and
                    struct.unpack_from("<f", new, 1108)[0] == max(xs), "普通模型 X 包围复读")
        else:
            require(not info["bounds_changed"] and info["max_position_error"] <= info["quantization_step"]/2,
                    "流式坐标量化")
        require(info["moved_vertices"] and actual and len(actual) == info["changed_bytes"] and not actual-allowed,
                f"{name} 存在指定位置之外的改写")
        info.pop("output")
        result[name].update(edit=info, unexpected_changes=len(actual-allowed))
        if preview:
            args = ["--texture", ordinary_map] if name == "ordinary" else []
            path = out / "models" / (name+".png")
            image = invoke("blender", "render", src, *args, "--out", path)
            require(image["source_sha256"] == digest, "渲染文件来源")
            result[name]["render"] = image["output_sha256"]
    result["rejected"] = [
        negative(tmp, "bad-face", tmp/"ordinary.g1m", "绕序"),
        negative(tmp, "bad-uv", tmp/"ordinary.g1m", "UV"),
        negative(tmp, "bad-range", tmp/"streamed.g1ms", "量化范围"),
        negative(tmp, "streamed", tmp/"ordinary.g1m", "SHA-256"),
    ]
    return result


def suite(script, args, tmp, log):
    text = blender.invoke(blender.executable(), KIT / script, args, tmp)
    match = re.search(r"Ran (\d+) tests?", text)
    require(match and "\nOK\n" in text, f"{script} 未完整通过")
    write_new(log, text.replace(str(tmp), "<temp>").encode("utf-8"))
    return int(match[1])


def browser_check(html, report, screenshots=None):
    from playwright.sync_api import sync_playwright
    with sync_playwright() as pw:
        browser = pw.chromium.launch(headless=True, executable_path=pw.chromium.executable_path,
                                     args=["--disable-background-networking"])
        try:
            ctx = browser.new_context(offline=True, accept_downloads=False, service_workers="block")
            page = ctx.new_page()
            page.set_default_timeout(4500)
            errors = []
            page.on("pageerror", lambda exc: errors.append(str(exc)))
            page.on("request", lambda r: errors.append(r.url[:120]) if r.url.startswith("http") else None)
            page.goto(html.resolve().as_uri())
            require(report["source_sha256"][:12] in page.locator("body").inner_text(), "审阅页模型哈希")
            require(report["texture"]["dds_sha256"][:12] in page.locator("body").inner_text(), "审阅页 DDS 哈希")
            require(page.locator("img").count() == 2*len(report["views"]), "对照图数量")
            require(page.locator("img").evaluate_all("(ims)=>ims.every(i=>i.complete&&i.naturalWidth>0)"),
                    "内嵌 PNG 解码")
            for width, height in ((1360, 900), (390, 844)):
                page.set_viewport_size(dict(width=width, height=height))
                for i, view in enumerate(report["views"]):
                    page.locator("nav button").nth(i).click()
                    layers = page.locator("section:visible")
                    require(layers.count() == 1 and layers.get_attribute("id") == "layer"+str(view["layers"][0]),
                            "对照页图层不匹配")
                    require(page.evaluate("document.documentElement.scrollWidth <= innerWidth"), "页面超宽")
                    s = page.get_by_role("slider")
                    for label, target in (("只看顶点色", "100"), ("只看贴图合成", "0"), ("左右对照", "50")):
                        page.get_by_role("button", name=label, exact=True).click()
                        require(s.input_value() == target, label)
                    s.press("ArrowRight")
                    require(s.input_value() == "51", "方向键调整")
                    s.scroll_into_view_if_needed()
                    rect = s.bounding_box()
                    y = rect["y"] + rect["height"]/2
                    page.mouse.move(rect["x"]+rect["width"]*.51, y)
                    page.mouse.down()
                    page.mouse.move(rect["x"]+rect["width"]*.75, y, steps=4)
                    page.mouse.up()
                    require(73 <= int(s.input_value()) <= 77, "拖动分界")
                    require(layers.locator(".frame").evaluate(
                        "(el)=>el.style.getPropertyValue('--pct') === el.querySelector('input').value+'%'"),
                        "分界与渲染图不一致")
                    page.get_by_role("button", name="左右对照").click()
                    if screenshots and i == 0:
                        write_new(screenshots / f"{html.stem}-{width}.png", page.screenshot(full_page=True))
            require(not errors, str(errors))
        finally:
            browser.close()
    return dict(offline=True, desktop_width=1360, mobile_width=390, arrow_keys=True,
                layers=len(report["views"]), slider=True, images=2*len(report["views"]))

def check_effects(tmp, out, spec, preview):
    test_dir = tmp / "edits"
    base = out / "D12" / "0x5D1A12A7.g1em"
    tex = tmp / "0xA6B6095D.g1t"
    invoke("extract", spec["payload"] / "package", "--id", "0x5D1A12A7", "--out", base)
    invoke("extract", spec["base_package"], "--id", "0xA6B6095D", "--out", tex)
    original = base.read_bytes()
    scene = base.with_suffix(".blend")
    exported = invoke("blender", "export", base, "--texture", tex, "--layer", 0, "--out", scene)
    exported["output"] = "D12/" + scene.name
    require(exported["texture"]["reopened"] and exported["focus"] == 0, "D12 重开后内嵌 DDS 和初始层")
    unchanged = tmp / "unchanged.g1em"
    readback = invoke("blender", "import", base, scene, "--out", unchanged)
    require(readback["unchanged"] and unchanged.read_bytes() == original, "D12 字节回封")
    edit_n = suite("fx_edit/tests.py", ["--out", test_dir, "--d12", base], tmp, out/"fx-edit.log")
    edited = tmp / "edit.g1em"
    change = invoke("blender", "import", base, test_dir/"D12-edited.blend", "--out", edited)
    expected = bytearray(original)
    struct.pack_into("<e", expected, 76+32+4, 1/4096)
    struct.pack_into("<4B2e", expected, 76+32+16, 5, 37, 127, 219, .25, .875)
    require(edited.read_bytes() == expected and original == base.read_bytes(), "D12 单点 Z、RGBA、UV")
    change.pop("output")
    star = out / "orbit"
    new_n = suite("fx_new/tests.py", [star], tmp, out/"fx-new.log")
    replay = tmp / "orbit.g1em"
    order = [token for name in NAMES for token in ("--object", name)]
    creation = invoke("blender", "new", star/"orbit.blend", *order, "--out", replay)
    require(sha(replay.read_bytes()) == ORBIT and replay.read_bytes() == (star/"orbit.g1em").read_bytes(),
            "新建四层与 Blender 重开结果")
    creation.pop("output")
    invoke("blender", "export", replay, "--out", tmp/"orbit-edit.blend")
    again = invoke("blender", "import", replay, tmp/"orbit-edit.blend", "--out", tmp/"orbit-again.g1em")
    require(again["unchanged"] and again["output_sha256"] == ORBIT, "新建网格进入原件编辑后无改动回编")
    creation["reopened_for_edit"] = True
    # Use the same production binding route as D12 but never put the replacements in a game package.
    directory = tmp / "layers"
    made = invoke("build", SPEC, "--mesh", replay, "--out", directory)
    require((directory / base.name).read_bytes() == replay.read_bytes(), "新建网格导入 build")
    sizes = {m["index"]:m["bounds"] for m in creation["meshes"]}
    bound = {}
    for path in directory.glob("*.g1e"):
        layer = emitter.summary(path.read_bytes())
        i = layer["index"]
        require(i not in bound and layer["bounds"] == sizes[i], "G1E 层与 G1EM 包围值")
        bound[i] = dict(file=path.name, bounds=layer["bounds"], sha256=made["files"][path.name]["sha256"])
    require(len(bound) == 4, "四份 G1E")
    result = dict(identical=True, export=exported, edit=change, new=creation, bound=bound,
                  fx_edit_tests=edit_n, fx_new_tests=new_n)
    if preview:
        view = invoke("preview", "--mesh", replay, "--out", star / "viewer.png")
        require(view["triangles"] == [16, 96, 16, 16], "独立 G1 Viewer")
        view["output"] = "orbit/viewer.png"
        result["viewer"] = view
        for src in (star/"orbit.g1em", base):
            folder = src.parent
            extra = ["--layer", 0] if src == base else []
            image = invoke("blender", "render", src, *extra, "--out", folder / "color.png")
            require(image["source_sha256"] == sha(src.read_bytes()), "渲染图哈希")
            uv = invoke("texture", "inspect", tex, "--mesh", src)["uv"]
            html = folder / "review.html"
            review = invoke("blender", "review", src, "--texture", tex, "--out", html)
            require([v["uv"] for v in review["views"]] == uv["layers"], "材质诊断与渲染页对应")
            if src == base:
                require(all(s["span_texels"] == [4., 2.] and s["unique_values"] == 2
                            for s in uv["layers"]), "D12 UV")
            else:
                require(uv["layers"][1]["span_texels"] == [128., 64.], "星环光带 UV")
            review["output"] = folder.name + "/" + html.name
            review["browser"] = browser_check(html, review)
            result[folder.name + "_review"] = review
            print(folder.name, "材质对照", [v["comparison"]["max_channel_delta"] for v in review["views"]],
                  flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description="在新目录复核 Blender 离线工具及本机小样")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--preview", action="store_true", help="生成整组预览、G1 Viewer 比对及两份交互页")
    args = parser.parse_args()
    out = new_path(args.out).resolve()
    spec = audit.read_spec(SPEC)
    blender.executable()
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="nioh_blender_test_") as folder:
        tmp = Path(folder)
        native = check_native(tmp, out, spec["base_package"], args.preview)
        print("G1M / G1MS 复核通过，移点数", [native[n]["edit"]["moved_vertices"] for n in NATIVE], flush=True)
        effects = check_effects(tmp, out, spec, args.preview)
        save(out / "results.json", dict(ok=True, offline=True, preview=args.preview,
                                        models=native, effects=effects))
        print("离线工作流复核通过", out)


if __name__ == "__main__":
    main()
