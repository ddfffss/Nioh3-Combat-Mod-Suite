---
name: nioh3-re-knowledge
description: >-
  Use whenever reverse-engineering Nioh3.exe, querying or updating engine function RVAs/AOBs,
  struct offsets, or IDs, using Ghidra / GhidraMCP to inspect decompiled game code, or resolving
  discrepancies between comments/docs and actual engine behaviour.
---

# Nioh 3 逆向知识库与 GhidraMCP 工作流

目标：**把逆向成果沉淀进单一事实源 `engine_db/`，用 Ghidra 直接读反编译代码，告别一次性脚本盲猜。**

## 1. 先查已有事实，不重复逆向
按以下顺序查资料，确认缺口后再进 Ghidra：
1. **`engine_db/functions.yaml`**：130+ 已登记函数/钩子站点的 RVA、AOB 掩码、`status`（`verified` / `inferred` / `imported_unreviewed` / `wrong` / `wrong_name` / `duplicate_entry`）与 `evidence`。
2. **`engine_db/ids.yaml`**：全局单例 RVA、动作 ID、动作槽、特效/音效 ID、结构体偏移与 `shared_with_vanilla` 标记。
3. **`engine_db/hijacks.yaml`** + `engine_db/generated/hijack_report.md`：当前所有钩子、内存写入、原生调用方。
4. **社区已验证源码与反编译笔记（`_reference/community/`）**：
   - `Nioh3-Plugins/common/include/GameType.h`：已逆向好的 `SoulCoreData`、`SpiritGuardData`、`GuardianSpiritProgressContext`、`PlayerData`、`AssetManager`、`ArchiveManager`、`ResourceManager`。
   - `Nioh3-Plugins/plugins/LooseFileLoader/analysis/` 与 `decompile/`：2.0.2.0 版本的 `VFS_MountResource (0x14038B5F0)`、`RDB_StartupBootstrap (0x140A96460)`、`GameManager` 偏移、`StreamFileReader` 虚表分析。
   - `Nioh3-Plugins/plugins/LooseFileLoader/include/RdbTool.h`：RDB/RDX/FDATA 解析与 `Insert` 新建 KTID 机制。
   - `RDBExplorer/`：`archive_xx.bin` ↔ `manifest.json` 完整编解码实现。
   - `Cethleann/`：KT 容器、Nioh 1/2 `.lnk` 与 KTID 哈希算法参考。
5. **项目已有逆向报告**：
   - `仁王3妖怪技变身复活/re_ippon_2a/IPPON_2A_RE_REPORT.md`（`CharacterParam`、`a01`/`a02`/`a03`、`sec2` 判定框字段）
   - `仁王3妖怪技变身复活/re_v41_fixes/V41_BUG_RE_REPORT.md`、`re_v4_engine/V4_ENGINE_RE_REPORT.md`
   - `<MODDING_TOOLS_DIR>\`（冷登记、独立资产注册、`g2a_codec.py`）

## 2. 使用 Ghidra + GhidraMCP 反编译 `Nioh3.exe`
> [!WARNING]
> **切勿直接把磁盘原版 `<NIOH3_GAME_DIR>\Nioh3.exe` 导入 Ghidra！**
> 磁盘原版的 `.text` 与 `.rdata` 经过加密/加壳（0/14,560 页与运行时一致），直接反编译全是乱码。

- **已重构的解包镜像**：`<MODDING_TOOLS_DIR>\tools\ghidra_projects\Nioh3_2.0.2.0_unpacked.exe`（由 `<MODDING_TOOLS_DIR>\evidence\runtime-code\{text,rdata,pdata}.bin` 贴回原 PE 对应节生成，SHA-256 `83095CC631E213DD917A45C0465A2E5B8CD9D6B67C50E81BA053FBE7D7E26D75`）。
- **地址换算**：标准 x64 PE 默认基址 `0x140000000`，因此 **`Ghidra VA = 0x140000000 + RVA`**（例如 `ActionFSM_ForceChangeAction` RVA `0x0066C4A8` → Ghidra `0x14066C4A8`）。
- **通过 GhidraMCP 查询**（前提：Ghidra GUI 打开该项目且启用了 `GhidraMCPPlugin`，或以 headless 模式运行 `ghidra-mcp`）：
  1. 先查 `decompile_function`（按 VA）直接阅读伪 C 代码，核实参数寄存器（Windows x64 ABI: `rcx, rdx, r8, r9`）、返回值和结构体偏移。
  2. 用 `get_xrefs_to` / `get_xrefs_from` 查所有调用方与被调用方，**特别用来验证某个原生函数是否还被原版流程调用**。
  3. 确认语义后用 `rename_function` / `set_decompiler_comment` 把符号沉淀在 Ghidra 项目里，避免下次重看 `FUN_140xxxxxx`。
  4. **高优先级待核查清单**（来自 2026-12-08 审计）：
     - `0x1402B7F30`（`SpawnActorHitbox`）与 `0x1405CA5D8`（`ShapeHitboxCreate`）：代码注释写判空 `rbx`，但钩子清零了 `ctx.r8`，核实真正被判空的寄存器。
     - `0x1409AC2EC`（`SummonMgr_CancelIfUnused`）与 `0x14074CBB8`（`ItemUse_ClearPending`）：核实 `player+0xA9A0` 状态机与 `fsm+0x9B0` 字段，解释 6063 次看门狗死循环。
     - `0x14009CCB4`（`CharacterAssetLoader::vtable+0x20`）与 `archive_01/02/03` 加载入口：评估运行时内存表补丁挂点。
     - `ActionFSM` 动作播放与 `G1A`/`TMG` 查表链：支撑玩家侧原生注入路线。

## 3. 知识回写规范（严禁只留在聊天记录里）
- 每次通过 Ghidra 或实机日志确认了一个函数/偏移/ID：
  1. 更新 `engine_db/functions.yaml` 或 `engine_db/ids.yaml`：
     - `status`: `verified`（反编译或实机双证） / `inferred`（合理推断，需注明缺口） / `wrong`（原结论被推翻，保留条目并写明原因，**绝不静默删除**）。
     - `evidence`: 写清具体证据，如 `"Ghidra 0x14066C4A8 decompile 2026-12-08: rcx=fsm, edx=action_code, r8d=mode, xmm3=blend"` 或 `"logs/live_v41_playtest/YokaiMorphRevival.log:123"`。
  2. 若更新了 C++ 侧新增的常量/AOB，重新跑 `import_engine_db.py`（它不会覆盖已整理的 `status`/`evidence`/`notes`）并跑 `check_hijacks.py`。
  3. 若是成体系的设计/架构调研，写到 `docs/research/<topic>.md`，不要新建 `re_v42_xxx/` 临时散落目录。
