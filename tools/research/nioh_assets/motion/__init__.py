"""Read, rebuild and trace Nioh 3 animation resources without opening game files."""
from __future__ import annotations

import os
from pathlib import Path
import re
import sys
from functools import lru_cache

from ..files import emit, load_tool, number, sha, write_new

DEFAULT_BANK = 0x725A2849
FORMATS = {b"_A2G0400": ("G2A", "0040"), b"_A1G2400": ("G1A", "0042")}


def _bytes(source):
    return source if isinstance(source, bytes) else Path(source).read_bytes()


@lru_cache(maxsize=4)
def _load_pair(directory, scalar):
    packed = load_tool(directory / "g2a_codec.py")
    if not scalar:
        return packed
    # The existing G1A reader imports OpaqueSpan by this unqualified name.
    # Do not keep a directory in sys.path or leave a different codec installed.
    previous = sys.modules.get("g2a_codec")
    try:
        sys.modules["g2a_codec"] = packed
        return load_tool(directory / "g1a_codec.py")
    finally:
        if previous is None:
            del sys.modules["g2a_codec"]
        else:
            sys.modules["g2a_codec"] = previous


def codec_for(g1a, *, codec=None):
    """Return the same decoder module used by repack for curve edits and sampling."""
    raw = _bytes(g1a)
    if raw[:8] not in FORMATS:
        raise ValueError(f"不支持的动画头 {raw[:8]!r}，支持 G2A 0040 与 G1A 0042")
    location = codec or os.environ.get("NIOH3_ANIMATION_DIR")
    if not location:
        raise ValueError("请用 --codec 或 NIOH3_ANIMATION_DIR 指定可信的 animation 编解码器目录")
    directory = Path(location).resolve()
    if directory.name in ("g2a_codec.py", "g1a_codec.py"):
        directory = directory.parent
    return _load_pair(directory, raw[:8] == b"_A1G2400")


def decode(g1a, *, codec=None):
    """Return a decoded DragonBlade codec Clip, including its opaque spans."""
    raw = _bytes(g1a)
    return codec_for(raw, codec=codec).read(raw)


def _roundtrip(raw, codec, edit=None):
    reader = codec_for(raw, codec=codec)
    clip = reader.read(raw)
    if edit is not None:
        clip = edit(clip)
    result = reader.write_preserving_layout(clip)
    if reader.read(result) != clip:
        raise ValueError("重新解码的曲线或布局与目标不一致，请检查可表示的精度")
    if edit is None and result != raw:
        raise ValueError("无编辑回封出现字节差异")
    return result, clip


def repack(g1a, *, codec=None, edit=None):
    """Rebuild and re-read. An optional edit(clip) must return the intended Clip."""
    return _roundtrip(_bytes(g1a), codec, edit)[0]


def summary(g1a, *, codec=None):
    """Decode the complete asset. Scalar G1A carries seconds, without an FPS."""
    return _report(*_roundtrip(_bytes(g1a), codec))


def _report(raw, clip):
    kind, version = FORMATS[raw[:8]]
    tracks = sum(len(b.tracks if kind == "G2A" else b.components) for b in clip.bones)
    return dict(ok=True, roundtrip=True, sha256=sha(raw), bytes=len(raw), format=kind, version=version,
                bone_ids=[b.bone_id for b in clip.bones],
                frames=getattr(clip, "frame_count", None), fps=getattr(clip, "fps", None),
                seconds=clip.duration_seconds, bones=len(clip.bones), tracks=tracks)


def _kids(source):
    from ..kids import Kids

    return source if isinstance(source, Kids) else Kids(_bytes(source))


def _uints(db, oid, name):
    prop = db.prop(oid, name)
    if prop["type"] != 5:
        raise ValueError(f"{oid:#010x} 的属性 {name:#010x} 应为 uint32")
    return prop["values"]


def _reference(db, oid, kind, name, errors):
    if oid not in db.ids or db.kind(oid) != kind:
        errors.append(f"主库缺少类型为 {kind:#010x} 的记录 {oid:#010x}")
        return None
    values = _uints(db, oid, name)
    if len(values) != 1:
        raise ValueError(f"{oid:#010x} 的属性 {name:#010x} 不是单个引用")
    return values[0]


def bindings(library, *, key, bank=DEFAULT_BANK, master=None, ktid=None, log=None):
    """Trace a motionKey in a specific effective library, optionally to its G1A."""
    key, bank = number(key), number(bank)
    if ktid is not None:
        ktid = number(ktid)
    if ktid is None and (master is not None or log is not None):
        raise ValueError("核主库或日志需给 --ktid，或用 0xXXXXXXXX.g1a 文件名")
    db = _kids(library)
    errors = []
    pos = size = companion = None
    if bank not in db.ids or db.kind(bank) != 0xD186CEEB:
        errors.append(f"指定动作库缺少 bank {bank:#010x} 或记录类型不符")
    else:
        keys = _uints(db, bank, 0x7245DD82)
        adjacent = _uints(db, bank, 0x9A025F22)
        size = len(keys)
        if len(adjacent) != size:
            raise ValueError(f"bank {bank:#010x} 两列长度不同")
        count = keys.count(key)
        if count == 1:
            pos = keys.index(key)
            companion = adjacent[pos]
        else:
            errors.append(f"bank {bank:#010x} 的 motionKey {key:#010x} 出现 {count} 次，期望 1 次")

    clip = actual = bound = requested = None
    if master is not None:
        db_master = _kids(master)
        clip = _reference(db_master, key, 0x11A85121, 0x9E1E3953, errors)
        if clip is not None:
            actual = _reference(db_master, clip, 0x34F2EC8B, 0x1927F731, errors)
        bound = actual == ktid
        if actual is not None and not bound:
            errors.append(f"主库解析到 {actual:#010x}，期望 G1A {ktid:#010x}")
    if log is not None:
        request = rb"\bLoading asset:[ \t]*0x([0-9a-f]{1,8})[ \t]*\|[ \t]*Type:[ \t]*G1AFile\b"
        requested = any(int(m[1], 16) == ktid for m in re.finditer(request, _bytes(log), re.I))
        if not requested:
            errors.append(f"所给日志未找到 G1AFile {ktid:#010x} 的加载请求")
    return dict(ok=not errors, key=key, bank=bank, bank_size=size, index=pos,
                companion=companion, mapped=pos is not None, library_sha256=sha(db.raw),
                clip=clip, ktid=actual, expected_ktid=ktid, bound=bound,
                requested=requested, errors=errors)


def check(g1a, library, *, key, bank=DEFAULT_BANK, master=None, ktid=None, log=None, codec=None):
    """Decode the asset and check the supplied library, master and loader evidence."""
    result = summary(g1a, codec=codec)
    if not isinstance(g1a, bytes) and re.fullmatch(r"0x[0-9A-Fa-f]{8}\.g1a", Path(g1a).name, re.I):
        from_name = int(Path(g1a).stem, 16)
        if ktid is not None and number(ktid) != from_name:
            raise ValueError("给定 --ktid 与 G1A 文件名不一致")
        ktid = from_name
    result.update(bindings(library, key=key, bank=bank, master=master, ktid=ktid, log=log))
    return result


def _run(args):
    if args.motion_op in ("summary", "inspect"):
        result = summary(args.g1a, codec=args.codec)
    elif args.motion_op == "check":
        result = check(args.g1a, args.library, key=args.key, bank=args.bank, master=args.master,
                       ktid=args.ktid, log=args.log, codec=args.codec)
    else:
        rebuilt, clip = _roundtrip(args.g1a.read_bytes(), args.codec)
        result = _report(rebuilt, clip)
        write_new(args.out, rebuilt)
        result.update(byte_identical=True, output=str(args.out))
    return emit(result)


def register(subparsers):
    parser = subparsers.add_parser("motion", help="G1A/G2A 动画解码、回封与实际动作库核对")
    actions = parser.add_subparsers(dest="motion_op", required=True)
    for name, description in (("summary", "解码并显示时长、骨骼、轨道"),
                              ("repack", "按原布局回封并复读，输出须为新文件"),
                              ("check", "核指定动作库，可加主库和既有加载日志")):
        aliases = ["inspect"] if name == "summary" else []
        command = actions.add_parser(name, aliases=aliases, help=description, description=description)
        command.set_defaults(func=_run)
        command.add_argument("g1a", type=Path, help="输入动画")
        command.add_argument("--codec", type=Path, help="可信编解码器目录，默认读 NIOH3_ANIMATION_DIR")
        if name == "repack":
            command.add_argument("--out", type=Path, required=True, help="新 .g1a 输出路径")
        elif name == "check":
            command.add_argument("--library", type=Path, required=True, help="实际生效的动作库 KIDS")
            command.add_argument("--key", type=number, required=True, help="motionKey，十进制或 0x 十六进制")
            command.add_argument("--bank", type=number, default=DEFAULT_BANK, help="bank OID，默认太刀 0x725A2849")
            command.add_argument("--master", type=Path, help="解压后的主库 KIDS")
            command.add_argument("--ktid", type=number, help="预期 G1A 资源号，默认取 0xXXXXXXXX.g1a 文件名")
            command.add_argument("--log", type=Path, help="既有 LooseFileLoader.log，核 G1A 请求")
