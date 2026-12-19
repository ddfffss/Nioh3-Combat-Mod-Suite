# Nioh 3 Combat Mod Suite (`v2.1.0` · Steam DLC2 `v3.0.2.0`)

[简体中文说明 (README_ZH.md)](README_ZH.md) · [Performance Optimization (`Nioh3PerfOpt v1.5`)](docs/PERFORMANCE_OPTIMIZATION.md) · [AI Engineering Workflow](docs/AI_WORKFLOW.md) · [Third-Party Notices](THIRD_PARTY_NOTICES.md) · [License (CC BY-NC-SA 4.0)](LICENSE)

> **Pure-source open-source repository** for the **Nioh 3 Modular Combat & Performance Mod Suite + Bilingual Manager** targeting **Steam *Nioh 3* `v3.0.2.0` (DLC2)** (with automatic 1-click backup migration from `v3.0.1.0`).
>
> Contains **zero** official game files, **zero** compiled binaries, and **zero** redistributed third-party closed-source loaders. All archive/package patches are composed locally on the user's legitimate Steam copy at install time by our native C++ engine (`Nioh3ModComposer.exe`).

---

## 1. Feature Highlights (`v2.1.0` · Steam `v3.0.2.0`)

Every module is independently toggleable in the bilingual WPF manager (`zh-CN` / `en-US`) or headless CLI:

| Category | Module | Highlights |
|---|---|---|
| **CPU + DX12 GPU Optimizer** | **`Nioh3PerfOpt v1.5`** (`plugins/Nioh3PerfOpt`) | **378 verified v3.0.2.0 CPU hot-path patches** + **lossless DX12 Barrier Coalescing (-68.5%)** + **PSO Dedup (26%)** + PSO disk cache + online-safe Adaptive Pacing + **4 presets** (`ExtremeHQ` [default], `BalancedHQ`, `PureArch`, `Performance`). Live-proven **104.1–107.2 FPS avg / 69.0 FPS 1% low / 0 hitches >=33ms** on RTX 4060 1080p combat. See [`docs/PERFORMANCE_OPTIMIZATION.md`](docs/PERFORMANCE_OPTIMIZATION.md). |
| **Core Skill System** | **Unrestricted Skill Slots** (`plugins/UnrestrictedSkillSlots`) | Universal skill slot customization across all 16 weapons with slot-aware runtime dispatch filtering and 11-hook SafetyHook engine. |
| **Movement & Feel** | **Dash / Skates & Tracking** (`builders/arch_01_02_06_v2`) | Full / light skates modes + 3 dash-tracking presets (`strong_heavy`, `low_all`, `vanilla_all`). |
| **Combat Feel Pack** | **Iai / Recoil / Pre-Input / Guard-Dash** | Independently toggleable 4-bit combat responsiveness suite (archive_01 + archive_02 surgical deltas). |
| **Audio & Visuals** | **Ki Pulse SFX & VFX** (`builders/pkg_mods_v2`) | Restores classic Ki Pulse audio/visual feedback by patching the user's own local `package/*.fdata` streams (zero copyrighted game audio distributed). |
| **Enemy Physics** | **Nioh 2 Boss Human Down** (`v5` / `v4` / `off`) | Restores classic Nioh 2 human-boss knockdown / ground-finisher state flow via clean archive_01 state-machine transitions. |
| **Yokai Mechanics** | **Yokai Morph Revival + >60 FPS Fix + DX12 HUD + Style Meter** (`plugins/YokaiMorphRevival`) | Full Nioh 2-style Yokai Shift / Burst Counter / Guardian Spirit Skill revival, **>60 FPS Yokai Skill early-dissipation fix**, Shrine Attunement UI, 84-core catalog, DX12 overlay HUD, and integrated **Style Meter** (`src/style99/`, MIT by AhmxdNYC). |
| **Experimental Extensions** | **Katana Dual-Skill + SenshinGP** (`plugins/SenshinGP`) & **Samurai Splitstaff** (`builders/arch_03_08_17_v2`) | Cross-stance martial arts extensions with Guard-Point native plugin (`ActionFSM+0xEAE` verified) and Unicorn-verified preload pool budget (`sum(list1) <= 65535`). |
| **Zero-Bloat Composer & GUI** | **`Nioh3ModComposer.exe` + Bilingual WPF Manager** (`composer/`, `manager/`) | Real-time binary delta composer (`.n3lfmb`, `.n3rdb`, `.n3kids`), `Nioh3.exe` SHA-256 update-protection lock, 1-click vanilla backup & lossless rollback, 1-click Save Backup/Verify, `Nioh3PerfOpt` preset sync & live diagnostics, and friendly bilingual error guidance (`steam://validate/3681010`). |

---

## 2. Repository Architecture

```text
Nioh3-Combat-Mod-Suite/
├── AGENTS.md                   # AI agent constitution & verification discipline
├── LICENSE                     # CC BY-NC-SA 4.0 (original code & docs)
├── THIRD_PARTY_NOTICES.md      # Complete third-party licenses & credits
├── .agents/skills/             # 5 domain-specialized AI skills (martial arts, RE, hijacks, N2 port, triage)
├── docs/                       # Performance optimization doc, AI workflow, martial arts QA, roadmap, patch format
├── engine_db/                  # Single-source-of-truth YAML DB (functions, hijacks, IDs) + generated index
├── plugins/
│   ├── third_party/            # Shared SafetyHook (BSL-1.0), PluginAPI.h (MIT), Zydis fetch guide
│   ├── Nioh3PerfOpt/           # Native C++23 CPU + DX12 GPU optimizer v1.5 (4 presets + 143 unit tests)
│   ├── YokaiMorphRevival/      # C++23 DX12 + SafetyHook plugin (incl. >60 FPS fix & AhmxdNYC Style Meter)
│   ├── UnrestrictedSkillSlots/ # C++23 skill-slot & menu filter plugin + 8 unit-test suites
│   └── SenshinGP/              # C++23 + MASM Guard-Point plugin + standalone unit tests
├── composer/                   # Native C++20 zero-dependency binary patch composer (zlib + nlohmann/json)
├── manager/                    # Bilingual WPF PowerShell 5.1 GUI + headless CLI + automated tests
├── builders/                   # Modular patch-bank generators & release packager/verifier (zero binaries)
└── tools/
    ├── harness/                # Offline CI harness (lint_repo, check_hijacks, 76 unit tests)
    ├── dlc2_re/                # Read-only SteamStub runtime capture, AOB scanner, byte-patch gen, Unicorn checker
    └── research/               # Martial-art comparator & KT asset inspection toolkit (nioh_assets)
```

---

## 3. AI-Assisted Reverse Engineering & Engineering Workflow

This entire DLC2 (`v2.02.0 -> v3.0.1.0`) port and modular `v2.0.0-beta1` redesign was engineered using a strict, evidence-first AI workflow documented in **[`docs/AI_WORKFLOW.md`](docs/AI_WORKFLOW.md)**:

- **Single-Source Knowledge Base (`engine_db/`)**: Every discovered RVA, AOB, hook ownership rule, and struct offset lives in schema-validated YAML. Disproven facts are marked `status: wrong` instead of deleted so neither humans nor agents repeat past mistakes.
- **Offline CI Harness (`tools/harness/run_checks.py`)**: Enforces hook scope/owner ratchets, archive layer ordering, YAML schema hygiene, and 76 offline unit tests in ~1.2 seconds.
- **Read-Only Runtime Capture & AOB Auditing (`tools/dlc2_re/`)**: Strictly read-only `PROCESS_VM_READ` extraction of SteamStub-unpacked `.text`/`.rdata`/`.pdata` plus automated AOB uniqueness & struct-offset verification.
- **Unicorn CPU Preload Pool Emulation (`tools/dlc2_re/check_update03.py`)**: Proves `archive_03` / `archive_17` startup preload memory budgets stay under the engine's 16-bit limit (`sum(list1) <= 65535`) before ever launching the game.
- **Parallel Multi-Agent Swarm + Dual Independent Read-Only Verifiers**: Implementation agents never self-certify; independent read-only verifier agents audit every binary, manifest, hash, and test from scratch.
- **`/Brepro` Deterministic Double-Builds**: Every native `.dll` and `.exe` is compiled twice in clean directories (`buildA` vs `buildB`) and asserted SHA-256 bit-identical.

---

## 4. Build From Source

### Prerequisites
- **Windows x64** with **Visual Studio 2022 (MSVC v143+)**, **CMake >= 3.21**, and **Ninja**
- **Python >= 3.10** (with `pyyaml`; `capstone` / `unicorn` optional for RE scripts)
- **Windows PowerShell 5.1** (for WPF GUI manager & release verifier)
- **Zydis v4.x single-file amalgamation** (`Zydis.c` + `Zydis.h`): download from official [zyantific/zydis releases](https://github.com/zyantific/zydis/releases) and place into `plugins/third_party/` (see [`plugins/third_party/README.md`](plugins/third_party/README.md))

### Quick Verification (Zero Game Files Needed)
```powershell
# Run offline repository linter, hijack audit, and unit tests
python tools/harness/run_checks.py

# Build native C++ patch composer (zero external deps beyond vendored zlib & nlohmann/json)
python composer/build_composer.py

# Run bilingual GUI i18n & XAML offline checks
python manager/test_gui_v2.py
```

### Building Native Plugins (MSVC x64 Developer Prompt)
```powershell
# 1. SenshinGP.dll (pure MSVC + MASM, no Zydis required)
python plugins/SenshinGP/build_senshin_v301.py

# 2. UnrestrictedSkillSlots.dll (requires plugins/third_party/Zydis.{c,h})
cmake -S plugins/UnrestrictedSkillSlots -B build/uss -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/uss

# 3. YokaiMorphRevival.dll (requires plugins/third_party/Zydis.{c,h})
cmake -S plugins/YokaiMorphRevival -B build/ymr -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/ymr

# 4. Nioh3PerfOpt.dll (requires SafetyHook + local v3.0.2.0 unpacked .text pin capture)
python plugins/Nioh3PerfOpt/build_perf_opt.py
```

---

## 5. Credits & Third-Party Licenses

Full license texts are provided in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md):

- **Martial Arts Base Mod**: Built with explicit permission upon the work of **[暮色何其深](https://space.bilibili.com/3706924560288576)** (Bilibili).
- **Style Meter (`src/style99/`) & Engine Performance Research**: **AhmxdNYC** — MIT License (`Copyright (c) 2026 AhmxdNYC`, [Nioh-3-Engine](https://github.com/AhmxdNYC/Nioh-3-Engine)).
- **Adaptive Pacing & Render-Pass Research**: **yogesh1239** — MIT License ([nioh3fps](https://github.com/yogesh1239/nioh3fps)).
- **Plugin & Loose File Loaders**: **kassent** — [NIOH3-Plugin-Loader](https://github.com/kassent/NIOH3-Plugin-Loader) (MIT License) & [Loose File Loader](https://www.nexusmods.com/nioh3/mods/90) (download directly from NexusMods; never redistributed here).
- **Core C/C++ Libraries**: **SafetyHook** (BSL-1.0), **Zydis** (MIT), **zlib** (zlib License), **nlohmann/json** (MIT).
- **Upstream RE Tool References**: [hearhellacopters/G1Viewer](https://github.com/hearhellacopters/G1Viewer), [kassent/Nioh3-Model-Texture-Mapping-Database](https://github.com/kassent/Nioh3-Model-Texture-Mapping-Database), [Joschuka/Project-G1M](https://github.com/Joschuka/Project-G1M), [eArmada8/yumia_fdata_tools](https://github.com/eArmada8/yumia_fdata_tools), [vlyro/Nioh3-G1MS](https://github.com/vlyro/Nioh3-G1MS), and [Blender 4.5 LTS](https://www.blender.org/).

---

## 6. Copyright, License & Single-Player Disclaimer

- *Nioh 2* and *Nioh 3* belong solely to **Koei Tecmo Games Co., Ltd. / Team NINJA**. This is an unofficial fan engineering project. Please support the official game.
- Original code, tools, skills, and documentation in this repository are licensed under **[CC BY-NC-SA 4.0](LICENSE)** (**100% free, strictly non-commercial**). Selling, paywalling, or reselling any build derived from this project is prohibited.
- **Single-Player Offline Only**: Always back up your saves before enabling experimental martial-arts extensions, and restore vanilla files before online co-op/multiplayer.
