# AGENTS.md

Repository constitution for AI coding agents and human contributors working on **Nioh 3 Combat Mod Suite**.

## Mandatory Rules

1. **Python**: Run Python via `python3` (or `& $env:NIOH3_PYTHON` on Windows when the Microsoft Store alias intercepts bare `python`).
2. **Offline CI Gate**: Always run `python3 tools/harness/run_checks.py` (Windows PowerShell: `& $env:NIOH3_PYTHON tools\harness\run_checks.py`) before finishing any change to `engine_db/`, `plugins/`, or `tools/`.
3. **Live Game Directory Safety**: NEVER write to `<NIOH3_GAME_DIR>` (the player's Steam installation) unless explicitly requested by the user and verified that `Nioh3.exe` is not running. NEVER touch player save files automatically.
4. **Evidence Discipline**:
   - Strictly separate **offline/unit verification** from **live-game loading** and **in-game combat verification**.
   - Never fabricate addresses, sizes, counts, or hashes.
   - When an existing hypothesis in `engine_db/` is refuted, mark it `status: wrong` with evidence instead of silently deleting it.
5. **Zero-Asset / Clean-Room Boundary**: Never commit official game binaries, archives (`.bin`, `.fdata`, `.rdb`, `.g1a`, `.g1m`, `.srsa`), compiled patch banks, personal paths, or `LooseFileLoader.dll`.

## Domain Skills (`.agents/skills/`)

Load the relevant skill under `.agents/skills/` before making domain changes:

- `nioh3-martial-arts`: Designing, porting, fixing, or auditing player martial arts (see [`docs/MARTIAL_ARTS_DESIGN_AND_QA.md`](docs/MARTIAL_ARTS_DESIGN_AND_QA.md) and `tools/research/check_martial_art.py`).
- `nioh3-hijack-review`: Mandatory before/after modifying any SafetyHook inline/mid hook, register write, native game call, or archive table patch.
- `nioh3-re-knowledge`: Querying/updating `engine_db/` and working with unpacked runtime code captures in Ghidra.
- `nioh3-n2-port`: Porting Nioh 2 animations, TMG timelines, hitboxes, and skeleton mappings cleanly.
- `nioh3-live-triage`: Analyzing runtime plugin logs and turning playtest observations into verified metrics.

## 仁王 3 武技开发约定

设计、移植、修复或验收玩家武技时，请读取 `.agents/skills/nioh3-martial-arts/SKILL.md` 并按 [`docs/MARTIAL_ARTS_DESIGN_AND_QA.md`](docs/MARTIAL_ARTS_DESIGN_AND_QA.md) 核对适用项；涉及 01 武技状态机时，使用 `tools/research/check_martial_art.py` 对照同阶段原生动作并逐项解释差异。始终分开报告离线验证、实机加载与玩家实战结果。
