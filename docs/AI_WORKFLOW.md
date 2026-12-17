# AI-Assisted Reverse Engineering & Mod Engineering Workflow
# AI 辅助逆向与 Mod 工程化工作流

This document summarizes the engineering architecture that enabled a clean, reproducible port of the entire **Nioh 3 Combat Mod Suite** from Steam `v2.02.0` to **Steam DLC2 `v3.0.1.0`** (`v2.0.0-beta1`), zero-bloat local patch composition, and automated verification across 3 native plugins, 1 native patch composer, 1 bilingual WPF manager, and 10+ binary game container formats.

本文档总结了支撑本套件从 Steam `v2.02.0` 平滑升级至 **Steam DLC2 `v3.0.1.0`**（`v2.0.0-beta1`）的七大 AI 辅助工程支柱。

---

## 1. Single-Source `engine_db/` + `status: wrong` Discipline
## 1. 单一事实源 `engine_db/` 与 `status: wrong` 证伪纪律

- **Location**: `engine_db/functions.yaml`, `engine_db/hijacks.yaml`, `engine_db/ids.yaml`, plus machine-generated `engine_db/generated/{hijack_report.md,hijacks_index.json}`.
- **Why**: Large reverse-engineering projects fail when RVAs, struct offsets, and hook contracts scatter across ad-hoc comments and chat logs. Every hook site, owner module, native call boundary, and shared vanilla ID is registered once in schema-validated YAML.
- **`status: wrong` Rule**: Whenever a previously hypothesized RVA, struct field, or mechanism is disproven (for example, `ActionFSM+0xEAA` shifting to `+0xEAE` in v3.0.1.0, or an earlier hook hypothesis causing vanilla side effects), we **never silently delete the entry**. Instead, we mark it `status: wrong` with exact evidence so future sessions and AI agents immediately see why that path is invalid and never rediscover the same dead end.

---

## 2. Offline CI Harness (`tools/harness/run_checks.py`)
## 2. 离线 CI 校验套件

- **Single Command**: `python tools/harness/run_checks.py`
- Runs three automated gates in ~1.2 seconds without needing the game installed:
  1. `lint_repo.py`: Validates `engine_db/` YAML schemas, forbids YAML alias corruption, blocks leaked personal paths, and verifies guarded hooks against C++ source bodies.
  2. `check_hijacks.py`: Audits all registered hooks, context register writes, memory writes, native calls, and archive stacking order (`uss -> skates -> yokai`), failing immediately if an unapproved module crosses ownership boundaries.
  3. `unittest discover`: Executes 76 offline unit tests covering binary record layouts (`CharacterParam`, `Sec2HitboxTiming`, `TMG` hash table wraparound), log-funnel parsers, martial-art state-machine invariants, and KT mesh/emitter/timeline codecs.

---

## 3. Strictly Read-Only Runtime Capture & Automated AOB Scanner
## 3. 严格只读运行时代码提取与自动化 AOB 扫描

- **Problem**: Steam `Nioh3.exe` ships with SteamStub encryption on disk (`.text` Shannon entropy `~7.997`), making direct static disassembly of the disk executable impossible.
- **Solution (`tools/dlc2_re/capture_v301_code.py`)**:
  - Uses strictly read-only `OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION)` (`0x0410`) — zero writes, zero injections, zero native calls, zero save contact.
  - Verifies disk `Nioh3.exe` SHA-256, reads live PE headers from memory, dumps unpacked `.text`, `.rdata`, `.pdata` (optional `.data`), asserts unpacked entropy (`< 7.0`), and records a cryptographic `capture.json` receipt.
- **Automated AOB Migration (`tools/dlc2_re/scan_v301_aobs.py`)**:
  - Scans every plugin's AOB signatures against the captured v3.0.1.0 `.text` image, verifying **exact 1-of-1 uniqueness**, checking RIP-relative displacement targets, and flagging shifted struct offsets (catching the `ActionFSM+0xEAA -> +0xEAE` shift in `SenshinGP.dll` before the game was ever launched).

---

## 4. Unicorn CPU Startup Preload Pool Emulation (`tools/dlc2_re/check_update03.py`)
## 4. Unicorn CPU 启动预载池容量仿真

- **Problem**: Adding cross-weapon martial arts (Katana Dual-Skill + Samurai Splitstaff) grows `archive_03` / `archive_17` startup preload tables. Exceeding the engine's internal 16-bit table budget (`sum(list1) > 65535`) causes silent startup crashes or broken animations.
- **Solution**: `tools/dlc2_re/check_update03.py` uses **Unicorn Engine** (x86-64 CPU emulation) to execute the game's actual preload-count routine offline against candidate archives, mathematically proving `max_sum_list1 = 64541 <= 65535` across all 4 `(katana, splitstaff)` combinations before a single live test.

---

## 5. Parallel Multi-Agent Swarm + Dual Independent Read-Only Verifiers
## 5. 多智能体并行协作与双独立只读审查机制

- **Clean Ownership Partitioning**: Work is partitioned into disjoint file trees (e.g., `baseline`/packager, `arch_01_02_06`, `arch_03_08_17`, `ymr_v2`, `uss_v2`, `composer_v2`, `gui_bilingual`) so parallel agents never contend on the same files.
- **Independent Read-Only Verification**: Authors never self-approve deliverables. Dedicated read-only `verifier` agents independently re-hash every binary, re-run builds/tests in isolated sandboxes, inspect PowerShell ASTs for reserved-variable collisions, verify bilingual i18n placeholder parity, and check negative security/rollback cases before any milestone is marked verified.
- **Domain Skills (`.agents/skills/`)**: Reusable operational checklists (`nioh3-martial-arts`, `nioh3-hijack-review`, `nioh3-re-knowledge`, `nioh3-n2-port`, `nioh3-live-triage`) encode hard-won game-engine pitfalls so every agent starts with institutional memory.

---

## 6. `/Brepro` Deterministic Double-Builds
## 6. `/Brepro` 可复现双构建校验

- Every native binary (`Nioh3ModComposer.exe`, `YokaiMorphRevival.dll`, `UnrestrictedSkillSlots.dll`, `SenshinGP.dll`) is compiled with MSVC `/Brepro` + `/INCREMENTAL:NO` + static `/MT` CRT in two fresh directories (`buildA` and `buildB`).
- Build scripts assert `SHA256(buildA) == SHA256(buildB)` byte-for-byte and pin exact verified SHA-256 digests in the release packager (`builders/packager/Build-ReleasePackageV2.ps1`).

---

## 7. Martial Arts Design, Verification & Layered Reporting
## 7. 武技设计与验收规范及分层汇报

- Guided by [`docs/MARTIAL_ARTS_DESIGN_AND_QA.md`](MARTIAL_ARTS_DESIGN_AND_QA.md) and `.agents/skills/nioh3-martial-arts/SKILL.md`:
  - Compare every edited/ported move side-by-side against same-tier native moves using `tools/research/check_martial_art.py` (state transitions, cancel windows, pre-input buffers, held-input routing, contact intervals).
  - End-to-end release verification (`builders/packager/Verify-ReleaseV2.ps1`) exercises **11 isolated sandbox phases** on the actual packaged ZIP: hygiene & bank integrity, bilingual i18n + WPF XAML parse, real `-STA` WPF `-GuiSmokeTest` (`ShowDialog`), prerequisite import, all 4 presets, individual feature toggles + dependency refusal, bilingual headless CLI, save backup/tamper detection, runtime mutation lossless rollback, update-protection refusal (`exit 11`), and legacy `v1.0.0-rc2 -> v2.0.0-beta1` painless upgrade.
  - Every report strictly separates: **(A) Offline / Sandbox Verification**, **(B) Live Game Dir State**, and **(C) In-Game Player Playtest** — never claiming live verification until actually observed in-game.
