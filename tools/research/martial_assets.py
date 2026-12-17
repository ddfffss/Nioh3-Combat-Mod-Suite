"""One offline CLI for authored Nioh 3 motion and mesh effects."""
from __future__ import annotations

import argparse
from pathlib import Path
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nioh_assets import audit, blender, build, emitter, mesh, motion, preview, resources, texture


def parser() -> argparse.ArgumentParser:
    tool = argparse.ArgumentParser(
        description="仁王 3 武技素材工具 · 只读检查，制作只写新文件",
        epilog="编号使用十进制或 0x 前缀。实例见 tools/research/nioh_assets/README.md。")
    commands = tool.add_subparsers(dest="command", required=True)
    for module in (audit, build, motion, mesh, emitter, resources, texture, blender, preview):
        module.register(commands)
    return tool


def main(argv=None) -> int:
    args = parser().parse_args(argv)
    try:
        return args.func(args)
    except (ValueError, OSError, ImportError, struct.error, zlib.error, OverflowError) as exc:
        print(f"无法完成 {args.command} · {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
