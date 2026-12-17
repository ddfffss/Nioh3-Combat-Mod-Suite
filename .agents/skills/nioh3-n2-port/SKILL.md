---
name: nioh3-n2-port
description: >-
  Use whenever porting Nioh 2 animations, yokai skills (妖怪技), burst counters (妖反), guardian spirit
  skills (守护灵技), 3D models, textures, or ActionFSM/TMG data into Nioh 3 — or diagnosing why a ported
  skill/animation feels wrong, lacks VFX/SFX/hitboxes, desyncs, or breaks vanilla content.
---

# Nioh 3 ← Nioh 2 资产与动作移植规范

核心原则（来自大锤 Track 2A/2B 成功案例与忍龙 4 Finisher Mod）：
**动画曲线（G1A/G2A）+ 事件时间轴（TMG / `a02` + `sec1` 子事件）+ 判定框（`sec2`）+ 骨骼映射是一个整体，缺一不可。**

## 1. 动手前：先选对载体，不再占用原版共享数据
1. **检查目标是否被原版共用**（查 `engine_db/hijacks.yaml` 的 `shared_tables` 与 `id_reuse`）：
   - 原版魂核召唤 `a01` 与原版使役符（`0x0C52`）共用 → **不要原地删状态、跳前摇或清淡出事件**。
   - 玩家动作槽（`a02[971]` 内现有 `mot_id`）即使在 `a01` 未出现，也可能被 EXE/过场引用或自带不匹配的 TMG。
   - 独立宿主角色（如 `0x00065136` 凰）被全局替换模型后，原版出现该角色也会变样。
2. **优先顺序**：
   - **路线 A（新增，首选）**：新分配 KTID（参考 `_reference/community/Nioh3-Plugins/plugins/LooseFileLoader/include/RdbTool.h` 的 `RdbTool::Insert`）+ 在玩家/模组专属 FSM 里**追加新状态与新 TMG 条目**（或运行时注入，见 `docs/research/native_player_injection_route.md`）。
   - **路线 B（独立隔离宿主，大锤模式）**：仅当目标表确实只服务单一用途且不与原版冲突（如独立召唤表 `a01[515]`、独立行 `a03[0970].row[805]`）时才直接调参；若需换动画，让动画帧率/关键帧去贴合原生 TMG 事件帧（Track 2B 模式），绝不把曲线硬塞进空壳事件表。

## 2. 完整移植四件套清单
每移植一个招式，四项全部核对完才算完成：

| 维度 | 必须完成 | 禁止做法 |
|---|---|---|
| **骨骼与动画（`.g1a`）** | `_A2G0500 → _A2G0400` 经 `g2a_codec` 无损往返校验；核对源/目标骨骼数（玩家 `0x95D8AA8C` 579 关节 vs N2 56/60/131 骨），明确处理未映射的次级骨/武器骨；**先用 Noesis + `_reference/community/Project-G1M` 在 N3 骨架上离线预览**再进游戏 | 不看骨骼预览直接丢进游戏试；忽略 N3 多出来的骨骼导致上半身/武器僵直 |
| **事件时间轴（`a02` TMG + `sec1` ev）** | 从 N2 `TMG_PACK`（已提取的 Top-10 样本在 `仁王3妖怪技变身复活/re_sd_v41/extracted/n2_targets/top10_soul_cores/`）解析关键事件帧（命中音效、特效、震屏、无敌/霸体、可取消点、根运动开关），映射到 N3 `a02` TMG 或 `sec1` 16 个事件槽（`+0x40`） | 故意挑 `nev=0..3` 空槽然后裸播曲线；用 C++ 自增帧计数器去模拟动画窗口 |
| **判定框与数值（`sec2` 192B）** | 对照 N2 动作帧区间配置 `sec2`（`+0x08/+0x0C/+0x0E` 生效帧/持续/多段间隔、`+0x00 bit5` 破紫精强硬直、`+0x10/+0x12/+0x1C/+0x1E` 伤精、`+0x22/+0x24` 顿帧、`+0x88` 精力上限伤害比） | 在 C++ 里拼凑合成 `SubmitHit` 去冒充招式判定框 |
| **状态流转与取消（`sec3` 128B）** | 取消窗口（残心、闪避、妖反、派生）写在 `sec3` 转移条件或读引擎真实 `Motion_GetFrame_481414` + 当前 FSM 状态号；根运动由 `sec1` `spd_A0` / `slide_BE` 控制 | 在根运动之上每帧调用 `Char_SetPos` 强写坐标；不检查当前 FSM 动作号就凭计时器切动作 |

## 3. 已知二进制坑（踩过，不要再踩）
- **`a03[0970]`（`CharacterParam`）步长陷阱**：文件头 8B + `1022 × 0x398 (920 B)` + `3066 B` 尾部数组。`a01_a03_codec.FixedTable03` 会误算成 `923 B` 步长；必须按 `8 + row * 0x398 + offset` 读写并原样保留尾部 3066 字节。
- **`CharacterParam` 寻址链**：`+0x21C` → `archive_08.bin[0]` → `lfm_order_01.bin` → `a01`（ActionFSM）；`+0x218` → `archive_08.bin[0]` → `lfm_order_02.bin` → `a02`（`TMG_PACK`）。不要把 `+0x1D0`（AI ID）当成 `a01` 索引（`a01[44]` 是由井正雪，不是独脚踏鞴）。
- **G1M 网格布料**：跨代移植 N2 G1M 到 N3 需清理 `FM1G 2400` 内不兼容的布料段（`ONUN`），并用 `verify_n2_port.py` 校验 `INDICES * 3`、权重和 `[0.95, 1.05]`、零 NaN/OOB。
- **G1TS 贴图**：以 `verify_n2_port.py` Gate 4 为准，核对 sRGB/linear `cflag` 与法线标志。
- **档案叠加顺序**：所有 `archive_01/03.bin` 构建必须严格叠加在 `uss → skates → yokai` 基线上，并保留 17/17 滑板鞋 `a01` 与 2/2 武技槽 `a03[294, 917]` 逐字节不变。

## 4. 打包与验收门禁（全部 PASS 才能上实机）
```powershell
$py = 'python'
& $py tools\harness\check_hijacks.py
& $py '仁王3妖怪技变身复活\re_sd_v41\verify_n2_port.py'
& $py '仁王3冲A滑板鞋优化\verify\verify_dash_skates.py' --stages 1,2,3
```
- 修改 `a01` 后必须用 `DashWeaponAction01` 做解析与往返校验，确认 16 个 section 与 `sum(list1) < 65535` 裕度安全。
- 上实机测试后，检查 `LooseFileLoader.log` 确认新增/覆盖的 KTID **不仅被索引，而且在施放对应动作时确实被加载命中**；再用 `nioh3-live-triage` 统计实机日志。
