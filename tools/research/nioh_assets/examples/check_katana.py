"""Replay fixed local examples through the public CLI. Never installs or edits a game package."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
RESEARCH = HERE.parents[1]
ROOT = RESEARCH.parents[1]
WAVE = ROOT / "Wave11_next"
SPEC = HERE / "katana.json"
sys.path.insert(0, str(RESEARCH))
from nioh_assets import audit
from nioh_assets.files import new_path, sha, write_new


def require(condition, message):
    if not condition:
        raise ValueError(message)


def invoke(*args, expected=0):
    command = [sys.executable, "-B", "-I", "-X", "utf8", str(RESEARCH / "martial_assets.py")]
    proc = subprocess.run(command + list(map(str, args)), capture_output=True, encoding="utf-8", cwd=ROOT)
    require(proc.returncode == expected, f"{args} 返回 {proc.returncode} · {proc.stderr or proc.stdout[:800]}")
    return json.loads(proc.stdout)


def save(path, result):
    write_new(path, (json.dumps(result, indent=2, ensure_ascii=False)+"\n").encode())


def check_baseline(out):
    report = invoke("audit", SPEC)
    receipt = json.loads((WAVE / "D12/receipt.json").read_bytes())
    protected = receipt["protected"]
    require(report["ok"] and not report["warnings"], "D12 检查异常")
    for item, name in (("01[404]", "entry404"), ("02[764]", "entry764")):
        require(report["archives"][item]["sha256"] == receipt[name], item)
    for oid, name in (("0xD14D76EF", "master"), ("0x97485E9B", "scene")):
        require(report["resources"][oid]["sha256"] == receipt[name], name)
    for oid, digest in receipt["resources"].items():
        source = report["resources"]["0x"+oid]
        require(not source["external"] and source["sha256"] == digest, oid)
    library = {Path(p).name: v for p, v in protected.items() if p.endswith("kidsobjdb")}
    model = report["reference_model"]
    require(report["library_sha256"] == library["0x2082ad97.kidsobjdb"], "实际动作库")
    require(model["library_sha256"] == library["0xb290631c.kidsobjdb"], "实际参考模型库")
    require(model["matches_database"] and len(model["textures"]) == 5, "普通模型的贴图绑定")
    peaks = {}
    for key, clip in report["animations"].items():
        name = "mods/Katana_D3/" + Path(clip["source"]).name
        require(clip["sha256"] == protected[name], name)
        if clip["pose"]["peaks"]:
            peaks[key] = [row["frame"] for row in clip["pose"]["peaks"]]
    require(peaks == {"99682": [10], "99683": [16], "99684": [28], "99686": [28, 37]}, "参考端点速度")
    require(report["summary"]["mapped"] == report["summary"]["roundtrip"] == 9, "九段动画")
    require(report["summary"]["layers_reproduced"] == 4, "四份原生模板重建")
    require(report["controls"]["ok"] and report["controls"]["states"] == 37, "取消和默认收尾")
    save(out / "D12.json", report)
    return report


def control_history():
    from check_martial_art import WeaponAction01

    # These predate the added combo states. Use the same twelve-state controls as the design guide.
    spec = dict(base=WAVE / "D/payload/archive", owners=[0xF181, 0xF182],
                like=["6F81,6F82,6F88,6F89,6FA0=62F7", "6F86=61C4",
                      "6F83,6F84,6F85,6F87,6F8A,6F8B=6311"])
    result = {}
    for case, expected in (("D5", False), ("D6", True)):
        table = WeaponAction01(audit._entry(WAVE / case / "payload/archive", 1, 404))
        require(not table.errors, str(table.errors))
        item = audit.check_controls(table, 404, spec)
        require(item["ok"] == expected and item["states"] == 12, f"{case} 取消和收尾")
        result[case] = item["lines"][-1]
    return result


def counterexamples():
    old = WAVE / "D2/backup-pre-D2-20261215_083718/mods/DragonBlade independent model bindings (research)/0x2082ad97.kidsobjdb"
    tests = {
        "pre_D2_library": (["--library", old], {"animation_binding": 9}),
        "packed_animation": (["--packed-animations"], {"katana_grip": 9, "tip_timing": 3}),
        "D7_01": (["--archive01", WAVE / "D7/payload/archive"], {"contact_range": 125}),
        "D10_02_package": (["--payload", WAVE / "D10/payload"],
                           {"scene_binding": 4, "same_frame_stop": 15, "follow_transform": 4}),
        "D11_02_package": (["--payload", WAVE / "D11/payload"],
                           {"follow_transform": 4, "carry_sources": 2}),
    }
    result = {}
    for name, (options, failures) in tests.items():
        doc = invoke("audit", SPEC, *options, expected=1)
        summary = doc["summary"]
        for code, count in failures.items():
            require(summary["errors"].get(code) == count, f"{name} · {code}")
        if name.startswith("D11"):
            require(not summary["collisions"] and "scene_binding" not in summary["errors"], name)
        if name == "D7_01":
            require(doc["physical"]["out_of_range"] == 125, name)
        if name == "packed_animation":
            require(all(len(c["pose"]["missing_tracks"]) == 32 for c in doc["animations"].values()), name)
        result[name] = dict(exit=1, summary=summary, physical=doc["physical"],
                            first={key: next(e for e in doc["errors"] if e["code"] == key) for key in failures})
        print(name, "已检出", summary["errors"], flush=True)
    return result


def check_creation(out, baseline, preview):
    spec = json.loads(SPEC.read_bytes())
    views = {}
    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        dst = tmp / "built"
        made = invoke("build", SPEC, "--out", dst)
        for file, entry in made["files"].items():
            digest = sha((dst / file).read_bytes())
            key = Path(file).stem
            require(entry["identical"] and digest == baseline["resources"][key]["sha256"], file)
        require(len(made["files"]) == 5, "四个发射器和一个网格")
        source = tmp / "model.json"
        mesh = dst / "0x5D1A12A7.g1em"
        invoke("mesh", "export", mesh, source)
        data = json.loads(source.read_bytes())
        color = data["meshes"][0]["vertices"][0]["color"]
        color[0] ^= 1
        source.write_text(json.dumps(data), encoding="utf-8")
        variant = invoke("build", SPEC, "--mesh", source, "--out", tmp / "edited")
        changed = [p for p, r in variant["files"].items() if not r["identical"]]
        require(changed == [mesh.name], "只改一个顶点的颜色不得改变其它层")
        cooked = (tmp / "edited" / mesh.name).read_bytes()
        require(sum(a != b for a, b in zip(cooked, mesh.read_bytes(), strict=True)) == 1, "顶点色单字节")
        source_map, dds, new = tmp / "map.g1t", tmp / "map.dds", tmp / "checked.g1t"
        rid = baseline["routes"]["401145"]["texture"]["g1t"]
        invoke("extract", spec["base_package"], "--id", rid, "--out", source_map)
        require(sha(source_map.read_bytes()) == baseline["resources"][rid]["sha256"], "贴图来源")
        texture = invoke("texture", "export", source_map, "--out", dds)
        reread = invoke("texture", "import", source_map, dds, "--out", new)
        require(texture["pinned_tool"] and reread["reread"] and reread["byte_identical"], "G1T → DDS → G1T")
        if preview:
            for name, raw in (("blade", 401145), ("cut", 402535), ("summon", 80206), ("focus", 402920)):
                layer = baseline["routes"][str(raw)]
                args = (["--spec", SPEC, "--raw", raw] if name == "blade" else
                        ["--mesh", mesh, "--emitter", dst / (layer["g1e"]+".g1e"), "--texture", source_map])
                view = invoke("preview", *args, "--out", out / (name+".png"))
                require(view["layer"] == layer["layer"]["index"], name)
                require(view["triangles"] == [1392, 1728, 932, 480], name)
                view["output"] = name+".png"
                views[name] = view
                print("G1 Viewer", name, view["layer"], view["texture"], flush=True)
            reference = invoke("preview", "--spec", SPEC, "--reference", "--out", out / "reference.png")
            require(reference["bbox_max"].endswith("112.532"), "参考模型轴向长度")
            reference["output"] = "reference.png"
            views["reference"] = reference
        made.pop("output")
        texture.pop("output")
        return dict(rebuilt=made, one_byte_change=changed, texture_export=texture,
                    g1t_identical=reread["byte_identical"], previews=views)


def main():
    parser = argparse.ArgumentParser(description="在新目录核对太刀九段、五组反例及素材制作的证据")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--preview", action="store_true", help="另跑固定版本的 G1 Viewer")
    args = parser.parse_args()
    out = new_path(args.out).resolve()
    baseline = check_baseline(out)
    print("D12", baseline["summary"], flush=True)
    negative = counterexamples()
    result = check_creation(out, baseline, args.preview)
    save(out / "results.json", dict(ok=True, offline=True, baseline=baseline["summary"],
                                    control_history=control_history(), negative=negative, **result))
    print("离线回归通过", out)


if __name__ == "__main__":
    main()
