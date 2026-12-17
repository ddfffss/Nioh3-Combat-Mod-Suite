"""Audit one explicit composition of weapon archive, loose assets and candidate package."""
from __future__ import annotations

from collections import Counter
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import struct
import zlib

from . import motion, routes, timeline
from .files import emit, hx, number, sha
from .kids import Kids, u32
from .resources import Package


def _entry(folder, archive, entry):
    from check_martial_art import LfmbArchive, LoadInf

    arc = LfmbArchive(folder / f"archive_{archive:02}.bin")
    index = LoadInf(folder / f"load_inf_{archive:02}.bin")
    errors = arc.errors + index.errors or index.verify_against_archive(arc)
    if errors:
        raise ValueError(f"{folder} · {errors[0]}")
    if not 0 <= entry < arc.entry_count:
        raise ValueError(f"{archive:02}[{entry}] 不存在")
    return arc.decompress_entry(entry)


def contacts(table, selected, errors):
    """Section 2 is consumed in action order. list[0] supplies the count, not the offset."""
    n, stride = struct.unpack_from("<HH", table.sections[0], 8)
    if stride != 192 or len(table.sections[2]) != n*stride:
        raise ValueError("01 物理判定表头与记录长度不符")
    rows = {m: [] for m in selected}
    start = outside = mismatches = 0
    for action, lists in zip(table.actions, table.state_lists, strict=True):
        end = start + len(lists[0])
        if lists[0] and (end > n or lists[0] != list(range(start, end))):
            outside += end > n
            mismatches += 1
            errors.append(dict(code="contact_range", action=hx(action.action_code),
                               start=start, end=end, count=n, stated=lists[0]))
        if action.motion_id in rows:
            windows = []
            for slot in range(start, min(n, end)):
                first, _, length = struct.unpack_from("<3H", table.sections[2], slot*stride+8)
                windows.append([first, first+length])
            rows[action.motion_id].append(dict(action=hx(action.action_code), owner=hx(action.owner_skill_id),
                                               key=u32(action.raw, 240), start=start, hits=windows))
        start = end
    if n != start:
        errors.append(dict(code="contact_total", consumed=start, available=n))
    return rows, dict(actions=len(table.actions), consumed=start, available=n,
                      mismatches=mismatches, out_of_range=outside)


def _mapping(data):
    if not isinstance(data, dict):
        raise ValueError("清单编号表应为 JSON 对象")
    values = {number(k): v for k, v in data.items()}
    if len(data) != len(values):
        raise ValueError("清单编号重复")
    return values


def read_spec(path):
    spec = json.loads(path.read_text(encoding="utf-8-sig"))
    required = {"payload", "entry01", "entry02", "library", "bank", "motions"}
    optional = {"archive01", "archive03", "base_package", "base_streams", "bones",
                "mount", "hits", "follow", "carry", "animations", "katana_grip", "template",
                "mount_library", "database", "controls"}
    if not isinstance(spec, dict) or not required.issubset(spec) or not spec["motions"]:
        raise ValueError(f"清单需要 {sorted(required)}，motions 不得为空")
    unknown = spec.keys() - required - optional
    if unknown:
        raise ValueError(f"清单字段不支持 {sorted(unknown)}")
    if (("database" in spec and "mount_library" not in spec)
            or ("mount_library" in spec and "mount" not in spec)):
        raise ValueError("参考模型贴图核对需先指定 mount 和 mount_library")
    for field in ("payload", "archive01", "archive03", "base_package", "library",
                  "animations", "mount_library", "database"):
        if field in spec:
            if not isinstance(spec[field], str) or not spec[field]:
                raise ValueError(f"{field} 需要路径")
            spec[field] = (path.parent / spec[field]).resolve()
    if "controls" in spec:
        controls = spec["controls"]
        if (not isinstance(controls, dict) or set(controls) != {"base", "owners", "like"}
                or not isinstance(controls["base"], str) or not controls["base"]
                or not isinstance(controls["owners"], list) or not controls["owners"]
                or not isinstance(controls["like"], list) or not controls["like"]
                or not all(isinstance(s, str) for s in controls["like"])):
            raise ValueError("controls 需指定基线 base、技能编号列表 owners 和同阶段对照列表 like")
        controls["base"] = (path.parent / controls["base"]).resolve()
        controls["owners"] = [number(n) for n in controls["owners"]]
    if "katana_grip" in spec:
        config = spec["katana_grip"]
        if not isinstance(config, dict) or not isinstance(config.get("bind"), str):
            raise ValueError("katana_grip 需要 bind 路径")
        config["bind"] = (path.parent / config["bind"]).resolve()
    for field in ("entry01", "entry02", "bank", "mount", "template"):
        if field in spec:
            spec[field] = number(spec[field])
    for field in ("motions", "hits", "follow", "carry"):
        spec[field] = _mapping(spec.get(field, {}))
    for raw, layer in spec["follow"].items():
        if (not isinstance(layer, dict) or not {"bone", "index"} <= layer.keys()
                or layer.keys() - {"bone", "index", "power", "color"}):
            raise ValueError(f"follow.{raw} 需要 bone 和 index")
        for field in layer:
            layer[field] = number(layer[field])
    for field in ("base_streams", "bones"):
        if not isinstance(spec.get(field, []), list):
            raise ValueError(f"{field} 应为编号列表")
        spec[field] = [number(i) for i in spec.get(field, [])]
    for m in spec["motions"]:
        spec["motions"][m] = number(spec["motions"][m])
    if not spec["hits"].keys() <= spec["motions"].keys():
        raise ValueError("hits 中含未列入 motions 的动作")
    return spec


def check_controls(table, entry, controls):
    """Reuse the project's existing comparison and keep its specific diagnostics."""
    import check_martial_art as compare

    output = io.StringIO()
    owners = controls["owners"]
    with redirect_stdout(output):
        base = compare.read_table(controls["base"], entry)
        status = compare.audit(table, base, owners, compare.pairs(controls["like"]))
    return dict(ok=status == 0, states=sum(a.owner_skill_id in owners and a.motion_id >= 0
                                           for a in table.actions),
                base=str(controls["base"]), base_sha256=sha(base.blob),
                lines=output.getvalue().splitlines())


def check_carry(timings, expected, errors):
    """An inherited raw alone does not establish which starts a stop can close."""
    for raw, destinations in expected.items():
        for dest, sources in _mapping(destinations).items():
            if not isinstance(sources, list) or not sources:
                raise ValueError("carry 要求至少一个来源动作")
            origins = []
            for source in sources:
                events = timings.get(number(source), {}).get("effects", [])
                starts = [row.get("oid") for row in events if row["raw"] == raw and row["kinds"] == [0]]
                if len(starts) == 1 and starts[0] is not None:
                    origins.append(starts[0])
            actual = [row.get("links") for row in timings.get(dest, {}).get("effects", [])
                      if row["raw"] == raw and row["carry"] == raw]
            if (len(origins) != len(sources) or len(actual) != 1
                    or sorted(actual[0] or []) != sorted(origins)):
                errors.append(dict(code="carry_sources", motion=dest, raw=raw, sources=sources,
                                   expected_ids=origins, actual=actual))


def _check_action(m, rows, info, spec, errors, warnings):
    hits = spec["hits"].get(m)
    if hits is not None:
        bad = [row["action"] for row in rows if row["hits"] != hits]
        if bad:
            errors.append(dict(code="hit_windows", motion=m, actions=bad, expected=hits))
    if "mount" in spec and not any(row.get("target") == spec["mount"] and row["times"] == [0]
                                  for row in info["mounts"]):
        errors.append(dict(code="mount", motion=m, target=hx(spec["mount"])))
    for event in info["collisions"]:
        errors.append(dict(code="same_frame_stop", motion=m, **event))
    for event in info["effects"]:
        raw = event["raw"]
        if raw in spec["follow"]:
            if event["bone"] != spec["follow"][raw]["bone"]:
                errors.append(dict(code="follow_bone", motion=m, raw=raw, actual=event["bone"]))
            if event["kinds"] == [0, 1] and event["times"][1] - event["times"][0] <= 1:
                warnings.append(dict(code="short_span", motion=m, raw=raw, times=event["times"]))


def run(path, *, codec=None, payload=None, library=None, archive01=None, packed=False):
    from check_martial_art import WeaponAction01

    spec = read_spec(path)
    payload = (payload or spec["payload"]).resolve()
    library = (library or spec["library"]).resolve()
    selected = spec["motions"]
    errors, warnings = [], []
    sources = {}
    docs = {}
    for archive, entry, folder in (
            (1, spec["entry01"], archive01 or spec.get("archive01", payload / "archive")),
            (2, spec["entry02"], payload / "archive"),
            (3, 690, spec.get("archive03", payload / "archive"))):
        data = _entry(folder, archive, entry)
        sources[f"{archive:02}[{entry}]"] = dict(path=str(folder.resolve()), sha256=sha(data))
        docs[archive] = data
    table = WeaponAction01(docs[1], f"01[{spec['entry01']}]")
    if table.errors:
        raise ValueError(table.errors[0])
    rows, physical = contacts(table, selected, errors)
    controls = None
    if "controls" in spec:
        controls = check_controls(table, spec["entry01"], spec["controls"])
        if not controls["ok"]:
            errors.append(dict(code="control_rules", detail="请查 controls.lines 中的同阶段对照差异"))
    times = timeline.pack(docs[2])
    registry = timeline.effect_table(docs[3])
    package = Package(payload / "package", codec=codec, base=spec.get("base_package"),
                      streams=spec["base_streams"])
    model = None
    if "mount_library" in spec:
        try:
            model = routes.model_reference(package, spec["mount_library"], spec["mount"], spec.get("database"))
            if model.get("matches_database") is False:
                warnings.append(dict(code="mapping_difference", g1m=model["g1m"]))
        except (ValueError, OSError, struct.error, zlib.error) as exc:
            errors.append(dict(code="model_reference", detail=str(exc)))
    master = Kids(package.read(routes.MASTER, routes.KIDS))
    lib = Kids(library.read_bytes())
    timings = {}
    animations = {}
    rig = None
    if "katana_grip" in spec:
        from . import katana
        rig = katana.reference(spec["katana_grip"], package, codec)
    packed = packed or "animations" not in spec
    used = set()
    for m, ktid in selected.items():
        keys = {row["key"] for row in rows[m]}
        if len(keys) != 1:
            errors.append(dict(code="motion_key", motion=m, keys=sorted(keys)))
            continue
        key = keys.pop()
        try:
            if packed:
                blob = package.read(ktid, 0x6FA91671)
                source = package.sources[hx(ktid)]["source"]
            else:
                source = spec["animations"] / f"0x{ktid:08x}.g1a"
                blob = source.read_bytes()
            result = motion.check(blob, lib, key=key, bank=spec["bank"],
                                  master=master, ktid=ktid, codec=codec)
            animations[m] = dict(result, source=str(source), packed=packed)
            if not result["ok"]:
                errors.append(dict(code="animation_binding", motion=m, detail=result["errors"]))
            missing = sorted(set(spec["bones"]) - set(result["bone_ids"]))
            if missing:
                errors.append(dict(code="bone_tracks", motion=m, missing=missing))
            if rig:
                pose = katana.measure(blob, rig, rows[m][0]["hits"], codec)
                animations[m]["pose"] = pose
                if not pose["grip_ok"]:
                    errors.append(dict(code="katana_grip", motion=m,
                                       missing_tracks=len(pose["missing_tracks"]),
                                       max_grip_error=pose["max_grip_error"]))
                if not pose["aligned"]:
                    errors.append(dict(code="tip_timing", motion=m, peak=pose["global_peak"]))
        except (ValueError, OSError, struct.error, zlib.error) as exc:
            errors.append(dict(code="animation_input", motion=m, detail=str(exc)))
        if m not in times:
            errors.append(dict(code="missing_timeline", motion=m))
            continue
        try:
            info = timings[m] = timeline.decode(times[m])
            used.update(event["raw"] for event in info["effects"])
            for issue in timeline.compare(info, master, key, registry):
                errors.append(dict(issue, motion=m))
            _check_action(m, rows[m], info, spec, errors, warnings)
            frames = animations.get(m, {}).get("frames")
            if frames is not None:
                for group in ("effects", "sounds", "mounts"):
                    for i, event in enumerate(info[group]):
                        if any(t >= frames for t in event["times"]):
                            errors.append(dict(code="event_frame", motion=m, group=group, index=i,
                                               frames=frames, times=event["times"]))
        except (ValueError, struct.error) as exc:
            errors.append(dict(code="timeline_input", motion=m, detail=str(exc)))
    check_carry(timings, spec["carry"], errors)
    effects, meshes = routes.inspect(package, master, registry, used, spec["follow"],
                                     errors, warnings, spec.get("template"))
    summary = dict(motions=len(selected), action_rows=sum(map(len, rows.values())),
                   control_states=controls["states"] if controls else None,
                   mapped=sum(a["mapped"] for a in animations.values()),
                   roundtrip=sum(a["roundtrip"] for a in animations.values()),
                   layers_reproduced=sum(bool(r.get("reproduced")) for r in effects.values()),
                   **{group: sum(len(v[group]) for v in timings.values())
                      for group in ("effects", "sounds", "mounts", "collisions")},
                   errors=dict(Counter(e["code"] for e in errors)),
                   warnings=dict(Counter(e["code"] for e in warnings)))
    return dict(ok=not errors, offline=True, summary=summary, errors=errors, warnings=warnings,
                archives=sources, package=str(package.root), library=str(library),
                library_sha256=sha(lib.raw), physical=physical, controls=controls,
                actions=rows, animations=animations,
                timings=timings, reference_model=model, routes=effects,
                meshes=meshes, resources=package.sources)


def _run(args):
    result = run(args.spec, codec=args.codec, payload=args.payload,
                 library=args.library, archive01=args.archive01, packed=args.packed_animations)
    if args.out:
        emit(dict(ok=result["ok"], summary=result["summary"], physical=result["physical"]))
    return emit(result, args.out)


def register(commands):
    parser = commands.add_parser("audit", help="按清单对照 01、02、03、动作库、主库及特效资源")
    parser.add_argument("spec", type=Path, help="JSON 清单，清单内的相对路径从清单所在目录算起")
    parser.add_argument("--out", type=Path, help="保存完整 JSON 报告到新文件，默认输出到终端")
    parser.add_argument("--codec", type=Path, help="可信 animation 目录，默认读 NIOH3_ANIMATION_DIR")
    parser.add_argument("--payload", type=Path, help="替换 package 和 02 的来源目录")
    parser.add_argument("--library", type=Path, help="替换实际生效的动作库")
    parser.add_argument("--archive01", type=Path, help="替换 01 档案和索引所在目录")
    parser.add_argument("--packed-animations", action="store_true", help="用包内动画做对照，忽略清单指定的散文件")
    parser.set_defaults(func=_run)
