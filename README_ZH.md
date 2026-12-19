# 《仁王 3》模块化战斗与底层性能优化 Mod 套件（`v2.1.0` · Steam DLC2 `v3.0.2.0`）

[English README](README.md) · [性能优化详解 (`Nioh3PerfOpt v1.5`)](docs/PERFORMANCE_OPTIMIZATION.md) · [AI 工程工作流详解](docs/AI_WORKFLOW.md) · [第三方组件许可与致谢](THIRD_PARTY_NOTICES.md) · [开源协议 (CC BY-NC-SA 4.0)](LICENSE)

> 本仓库为《仁王 3》全套模块化战斗整合、底层性能优化与双语图形管理器的**纯源码开源仓库**（适配 **Steam `v3.0.2.0` / DLC2**，支持从 `v3.0.1.0` 备份一键无痛迁移）。
>
> 仓库内**不包含**任何官方游戏二进制/档案/贴图/音频资产，**不包含**编译成品，亦**不二次分发**闭源或禁止搬运的第三方前置（如 `LooseFileLoader.dll`）。所有档案与数据库补丁均在玩家本地正版游戏上由原生 C++ 合成引擎（`Nioh3ModComposer.exe`）实时按需合成。

---

## 1. 核心特性一览（`v2.1.0` · Steam `v3.0.2.0`）

所有模块均可在双语 WPF 图形管理器（简体中文 / English）或命令行模式中独立勾选组合：

| 模块分类 | 模块与源码目录 | 核心内容 |
|---|---|---|
| **CPU + DX12 GPU 性能优化** | **`Nioh3PerfOpt v1.5`**（`plugins/Nioh3PerfOpt`） | **378 处 v3.0.2.0 CPU 热路径补丁** + **无损 DX12 屏障合批（-68.5%）** + **PSO 去重（26%）** + PSO 磁盘缓存 + 联机自动关闭的自适应帧 Pacing + **4 档预设**（`ExtremeHQ` 默认 / `BalancedHQ` / `PureArch` / `Performance`）。RTX 4060 1080p 实战均值 **104.1–107.2 FPS / 1% Low 69.0 FPS / 0 帧 ≥33ms 卡顿**。详见 [`docs/PERFORMANCE_OPTIMIZATION.md`](docs/PERFORMANCE_OPTIMIZATION.md)。 |
| **武技自由化** | **无限制武技槽位**（`plugins/UnrestrictedSkillSlots`） | 全 16 武器武技槽位自由装配、按槽位分发过滤与 11 处 SafetyHook 运行时钩子引擎。 |
| **机动与手感** | **冲 A 滑板鞋与追踪调节**（`builders/arch_01_02_06_v2`） | 完整/轻度滑板鞋档位 + 3 档冲刺追踪模式（`strong_heavy` / `low_all` / `vanilla_all`）。 |
| **战斗手感包** | **居合 / 弹刀 / 预输入 / 防御冲刺** | 4 项独立开关，面向 `archive_01` / `archive_02` 的精细二进制差分补丁。 |
| **视听反馈** | **经典残心音效与特效**（`builders/pkg_mods_v2`） | 直接从玩家本地正版 `package/*.fdata` 流实时重组残心视听参数，零官方音频二次分发。 |
| **敌人受击** | **仁王 2 风格人形 Boss 倒地**（`v5` / `v4` / 关闭） | 复刻仁王 2 人形 Boss 精力打空倒地与处决节奏，支持 `v5`/`v4` 切换。 |
| **妖怪技系统** | **妖怪技变身复活 + 超 60 帧修复 + DX12 HUD + 评分系统**（`plugins/YokaiMorphRevival`） | 还原妖怪技变身、妖反、守护灵技、**超 60 帧妖怪技提前消散修复**、神社魂核装配界面、84 魂核目录、DX12 战斗 HUD 与集成 **Style Meter 评分系统**（`src/style99/`，AhmxdNYC MIT）。 |
| **实验性扩展** | **太刀双招 + 先身 GP**（`plugins/SenshinGP`）与 **武士机关棍**（`builders/arch_03_08_17_v2`） | 跨架势新武技扩展、适配 `ActionFSM+0xEAE` 的原生 GP 判定插件，以及通过 Unicorn 模拟验证的启动预载池容量安全（`sum(list1) <= 65535`）。 |
| **实时合成与管理器** | **`Nioh3ModComposer.exe` + 双语 WPF 管理器**（`composer/`、`manager/`） | 原生 C++20 零外部运行库补丁合成器、`Nioh3.exe` SHA-256 更新保护锁、一键备份/无损回退原版、一键备份/校验存档、`Nioh3PerfOpt` 预设同步与实时诊断，以及友好双语报错引导（含一键 Steam 校验 `steam://validate/3681010`）。 |

---

## 2. 仓库目录结构

```text
Nioh3-Combat-Mod-Suite/
├── AGENTS.md                   # AI 协作宪章与分层证据规范
├── LICENSE                     # CC BY-NC-SA 4.0 原创许可协议
├── THIRD_PARTY_NOTICES.md      # 完整第三方许可原文与致谢清单
├── .agents/skills/             # 5 套仁王 3 领域 AI Skill（武技验收、钩子审查、逆向、二代移植、日志诊断）
├── docs/                       # 性能优化详解、AI 工程工作流、武技设计与验收规范、路线图、补丁格式
├── engine_db/                  # 单一事实源 YAML 数据库（函数 RVA/AOB、钩子所有权、ID 表）与自动索引
├── plugins/
│   ├── third_party/            # 共享 SafetyHook (BSL-1.0)、PluginAPI.h (MIT) 与 Zydis 获取说明
│   ├── Nioh3PerfOpt/           # 原生 C++23 CPU + DX12 GPU 性能优化插件 v1.5（4 档预设 + 143 项单元测试）
│   ├── YokaiMorphRevival/      # 妖怪技变身复活（含超 60 帧修复）+ DX12 HUD + Style Meter 源码与测试
│   ├── UnrestrictedSkillSlots/ # 无限制武技槽位源码与 8 套独立单元测试
│   └── SenshinGP/              # 先身 GP 原生判定插件（C++23 + MASM）与单元测试
├── composer/                   # 原生 C++20 补丁实时合成器（内置源码版 zlib 与 nlohmann/json）
├── manager/                    # PowerShell 5.1 双语 WPF 图形管理器、无界面 CLI 与自动化测试
├── builders/                   # 模块化补丁库生成脚本与发布打包/验收脚本（零二进制）
└── tools/
    ├── harness/                # 离线 CI 验证套件（仓库规范检查、钩子冲突审计、76 项单元测试）
    ├── dlc2_re/                # 只读运行时解包提取、AOB 扫描、字节补丁生成器、Unicorn 预载池仿真器
    └── research/               # 武技状态机对比器与 KT 素材离线分析工具集（nioh_assets）
```

---

## 3. AI 辅助逆向与工程化工作流

本项目完整展示了如何以严谨的证据驱动工程体系推进大型游戏 DLC 跨版本适配与模块化重构，详见 **[`docs/AI_WORKFLOW.md`](docs/AI_WORKFLOW.md)**：

1. **单一事实源（`engine_db/`）与 `status: wrong` 纠错纪律**：所有函数地址、钩子所有权与结构体偏移集中登记，证伪结论不删除而标注 `status: wrong`，避免重复踩坑。
2. **离线 CI 测试套件（`tools/harness/run_checks.py`）**：约 1.2 秒完成仓库规范、全局钩子防冲突审计与 76 项离线单元测试。
3. **严格只读运行时代码提取与 AOB 扫描（`tools/dlc2_re/`）**：针对 SteamStub 磁盘加壳，采用只读 `PROCESS_VM_READ` 提取解包代码段并进行全量唯一性 AOB 验证。
4. **Unicorn CPU 预载池仿真（`tools/dlc2_re/check_update03.py`）**：不启动游戏即可在离线 CPU 模拟中证明启动预载表不越过引擎 65535 上限。
5. **多智能体并行 Swarm + 双独立只读审查员**：实现者永不自审，所有二进制、清单、哈希和边界条件由独立只读 Verifier 复核。
6. **`/Brepro` 可复现双构建验证**：全部 4 个原生二进制均在双独立目录（`buildA` / `buildB`）编译并验证 SHA-256 逐字节一致。

---

## 4. 从源码构建

### 环境依赖
- **Windows x64**、**Visual Studio 2022（MSVC v143+）**、**CMake >= 3.21**、**Ninja**
- **Python >= 3.10**（需 `pyyaml`；运行逆向分析脚本可选装 `capstone`、`unicorn`）
- **Windows PowerShell 5.1**（运行图形管理器与 11 阶段端到端沙盒验收）
- **Zydis v4.x 单文件合并版**（`Zydis.c` 与 `Zydis.h`）：请从 [zyantific/zydis 官方发布页](https://github.com/zyantific/zydis/releases) 获取并放入 `plugins/third_party/`（详见 [`plugins/third_party/README.md`](plugins/third_party/README.md)）

### 离线快速自检（无需游戏本体）
```powershell
# 运行仓库规范、钩子冲突审计与 76 项单元测试
python tools/harness/run_checks.py

# 编译原生 C++ 实时合成器（自带源码版 zlib 与 nlohmann/json）
python composer/build_composer.py

# 运行双语管理器 i18n 键对齐与 XAML 语法测试
python manager/test_gui_v2.py
```

### 编译原生插件（x64 Native Tools Command Prompt）
```powershell
# 1. SenshinGP.dll（纯 MSVC + MASM，无需 Zydis）
python plugins/SenshinGP/build_senshin_v301.py

# 2. UnrestrictedSkillSlots.dll（需 plugins/third_party/Zydis.{c,h}）
cmake -S plugins/UnrestrictedSkillSlots -B build/uss -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/uss

# 3. YokaiMorphRevival.dll（需 plugins/third_party/Zydis.{c,h}）
cmake -S plugins/YokaiMorphRevival -B build/ymr -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/ymr

# 4. Nioh3PerfOpt.dll（需 SafetyHook 与本机 v3.0.2.0 运行时解包 .text 校验）
python plugins/Nioh3PerfOpt/build_perf_opt.py
```

---

## 5. 鸣谢与第三方许可

完整许可原文见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)：

- **武技调整基础 Mod**：基于 B 站 UP 主 **[暮色何其深](https://space.bilibili.com/3706924560288576)** 的作品修改，**已获原作者授权**。
- **评分系统 Style Meter（`src/style99/`）与引擎性能优化研究**：**AhmxdNYC** — MIT License（`Copyright (c) 2026 AhmxdNYC`，[Nioh-3-Engine](https://github.com/AhmxdNYC/Nioh-3-Engine)）。
- **自适应帧 Pacing 与渲染 Pass 研究**：**yogesh1239** — MIT License（[nioh3fps](https://github.com/yogesh1239/nioh3fps)）。
- **插件与散文件加载前置**：**kassent** — [NIOH3-Plugin-Loader](https://github.com/kassent/NIOH3-Plugin-Loader)（MIT）与 [Loose File Loader](https://www.nexusmods.com/nioh3/mods/90)（遵守原作者禁搬运约定，请从 NexusMods 原页获取）。
- **核心开源库**：**SafetyHook**（BSL-1.0）、**Zydis**（MIT）、**zlib**（zlib License）、**nlohmann/json**（MIT）。
- **上游逆向与素材研究参考工具**：[hearhellacopters/G1Viewer](https://github.com/hearhellacopters/G1Viewer)、[kassent/Nioh3-Model-Texture-Mapping-Database](https://github.com/kassent/Nioh3-Model-Texture-Mapping-Database)、[Joschuka/Project-G1M](https://github.com/Joschuka/Project-G1M)、[eArmada8/yumia_fdata_tools](https://github.com/eArmada8/yumia_fdata_tools)、[vlyro/Nioh3-G1MS](https://github.com/vlyro/Nioh3-G1MS)、[Blender 4.5 LTS](https://www.blender.org/)。

---

## 6. 版权、协议与单人游玩免责声明

- 《仁王 2》与《仁王 3》游戏本体及全部官方资产著作权归 **Koei Tecmo Games Co., Ltd. / Team NINJA** 所有。请支持正版游戏。
- 本仓库原创源码、工具、AI Skill 与文档采用 **[CC BY-NC-SA 4.0](LICENSE)** 协议免费开放，**严禁任何形式的商用倒卖、收费打包或付费解锁**。
- **单人离线游玩原则**：启用实验性武技扩展前请务必使用管理器备份存档；联机前请一键还原纯净原版。
