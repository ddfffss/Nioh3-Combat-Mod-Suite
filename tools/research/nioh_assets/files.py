"""Common file output for offline asset commands."""
from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import sys


def load_tool(path: Path):
    """Import one explicitly selected local Python tool, keeping sys.path unchanged."""
    name = "_nioh_assets_" + path.stem
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise ImportError(f"找不到工具 {path}")
    module = importlib.util.module_from_spec(spec)
    # dataclasses with postponed annotations consult sys.modules while loading.
    sys.modules[name] = module
    try:
        spec.loader.exec_module(module)
    finally:
        del sys.modules[name]
    return module


def number(value) -> int:
    if isinstance(value, str):
        value = int(value, 0)
    if type(value) is not int or not 0 <= value <= 0xFFFFFFFF:
        raise ValueError(f"需要 uint32 编号，收到 {value!r}")
    return value


def hx(value: int) -> str:
    return f"0x{value:08X}"


def new_path(path: str | Path) -> Path:
    """Check the target of an offline file or a new output directory."""
    path = Path(path)
    target = path.resolve()
    live = Path(r"<NIOH3_GAME_DIR>").resolve()
    if target.is_relative_to(live) or any((p / "Nioh3.exe").is_file() for p in target.parents):
        raise ValueError(f"输出请选择游戏目录外的离线位置，收到 {path}")
    if path.exists() or path.is_symlink():
        raise FileExistsError(f"输出已存在，请换新路径 {path}")
    return path


def write_new(path: str | Path, content: bytes) -> None:
    """Create one new offline artefact without replacing a source or a prior result."""
    path = new_path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("xb") as stream:
        stream.write(content)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def emit(report: dict, output: str | Path | None = None) -> int:
    text = json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False)
    if output:
        write_new(output, (text + "\n").encode("utf-8"))
        print(f"报告已写入 {output}")
    else:
        print(text)
    return 0 if report.get("ok", True) else 1
