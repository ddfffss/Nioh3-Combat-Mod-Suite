"""Shared paths and helpers for the Nioh 3 mod harness tools.

All tools are read-only with respect to the game install. They only read the
workspace and write into engine_db/generated/.
"""
from __future__ import annotations

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ENGINE_DB = ROOT / "engine_db"
GENERATED = ENGINE_DB / "generated"

YOKAI = ROOT / "仁王3妖怪技变身复活"
SKATES = ROOT / "仁王3冲A滑板鞋优化"
USS = ROOT / "仁王3武技槽位魔改"

# C++ source roots that run inside Nioh3.exe, with the owning project tag.
CPP_SOURCES = {
    "yokai": YOKAI / "build_plugin" / "src",
    "uss": USS / "build_plugin" / "src",
}

# Which subsystem owns which source file (used for default ownership).
FILE_OWNER = {
    "plugin_main.cpp": "yokai.core",
    "proxy_morph_controller.cpp": "yokai.morph",
    "burst_counter_controller.cpp": "yokai.burst",
    "gs_skill_revival.cpp": "yokai.gs",
    "input_lt_remap.cpp": "yokai.input",
    "soul_core_stat_scaler.cpp": "yokai.stat",
    "summon_and_reiryoku.cpp": "yokai.summon",
    "owned_soul_core_inventory.cpp": "yokai.inventory",
    "loadout_store.cpp": "yokai.loadout",
    "dx12_overlay_hook.cpp": "yokai.ui",
    "combat_hud_renderer.cpp": "yokai.ui",
    "shrine_attunement_menu.cpp": "yokai.ui",
    "config_and_catalog.cpp": "yokai.config",
    "aob_resolver.cpp": "yokai.core",
    "action_arbiter.cpp": "yokai.arbiter",
}

# Archive build manifests: (project tag, path). Order = deploy stack order (bottom first).
ARCHIVE_MANIFESTS = [
    ("uss", USS / "releases" / "profiles" / "v3.0_Universal_All16" / "build_manifest.json"),
    ("skates", SKATES / "releases" / "profiles" / "Combined_FullSkates" / "dash_build_manifest.json"),
    ("yokai", YOKAI / "releases" / "profiles" / "FullSuite_YokaiV41" / "yokai_v41_manifest.json"),
]

LOOSE_MANIFESTS = [
    ("yokai", YOKAI / "releases" / "mods" / "YokaiMorph_V4_N2Port_manifest.json"),
]


def load_yaml(path: Path):
    import yaml  # PyYAML (available in the workspace python)

    with open(path, encoding="utf-8") as f:
        return yaml.safe_load(f)


def dump_yaml(obj, path: Path) -> None:
    import yaml

    class _NoAliasDumper(yaml.SafeDumper):
        def ignore_aliases(self, data):
            return True

    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        yaml.dump(obj, f, Dumper=_NoAliasDumper, allow_unicode=True, sort_keys=False, width=120)


def load_json(path: Path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def dump_json(obj, path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(obj, f, ensure_ascii=False, indent=1)


_FUNC_DEF = re.compile(
    r"^(?:static\s+|inline\s+|bool\s+|void\s+|int\s+|uint\w*\s+|float\s+|auto\s+|[\w:<>\*&]+\s+)+"
    r"([\w:~]+)\s*\([^;]*$"
)


def enclosing_functions(lines: list[str]) -> list[str]:
    """Best-effort: for each line index, the name of the enclosing top-level function."""
    out: list[str] = []
    current = ""
    for line in lines:
        if line and not line[0].isspace() and not line.startswith(("//", "#", "}", "{")):
            m = _FUNC_DEF.match(line)
            if m:
                current = m.group(1)
        out.append(current)
    return out


def rel(path: Path) -> str:
    return path.relative_to(ROOT).as_posix()
