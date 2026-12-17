# v2.02 战斗与残心对照

本目录用于开发端复核。[玩家说明](../../release/combat/README.md)介绍安装、关闭及游戏内对比方法。这里的「帧」都指动作表帧号，不能直接当作显示帧或毫秒。

## 结论与边界

| 反馈 | 本地对照结果 | 发布选项 |
| --- | --- | --- |
| 轻重派生 | 按武器、动作链顺序、命中起止帧和反向按键配对，95 组可比。66 组起点一样，6 组三代已更早，23 组二代更早。 | 只给最后 23 组增加较低优先级的预输入，提前 3 到 20 帧。包含 19 组轻接重、4 组重接轻。原本直接出招的窗口、其他武技和命中不变。 |
| 弹刀恢复 | 1072、1073 相关的二代 25 个状态与三代 31 个状态均在第 20 帧允许闪避和防御。44 组可配对的后续动作开放时点也相同。 | 无此开关，保留原版恢复。 |
| 切段弹刀 | 两代长枪下段普攻都有撞防入口。飞猿 5040 本身未找到对应入口。三代的 2DA 至 2DC 条件会读当前段位。二代样本不足以证明运行中读取段位的具体时点。 | 366 个武士动作按出招段位保留该击原有属性。244 个继承段位的动作用 554 至 556 读取起手快照。122 个固定段位动作按自身段位判断。复用同一条规则的专属技能保留原引用。 |
| 防御中闪攻 | 二代太刀 S51、178、118 与三代 S52、181、120 的闪轻、闪重窗口分别相同。三代在这些攻击前先查防御武技，二代的站定防御组合没有排在这几处闪攻前。 | 在三代原窗口优先检查按住防御的闪攻。含武技的三个档位各覆盖 448 个持武器状态，纯冲 A 档位覆盖 420 个。另有 22 个收刀状态和 36 个会再次选择武技的闪重入口。原有处决和拔刀条件保留。 |
| 残心与流转声音 | 两份三代音库均可由本机采样重排出二代残心组合。太刀两份动作时间表中，流转段出现的声音也用于其他动作。 | 校验两份音库各 12 个通道及其选择关系。保留独立切段音和流转贰逻辑。不能断言所有流转都会发出同一声。 |
| 白影和无间 | 二代 3506、3507、3510 与三代 10500、10510、10530 有可配对的材质或发射源。无间 12 个动作状态的关键提示时点与时长一致。三代的 99214、99216、99217 单独指向 100102。 | 只改三份残心资源中的 15 个数值。两处主色按二代同色调近似。保留无间独立提示和两代共有的暗色层。部分 NPC 也复用残心资源。缺少同场景录屏，尚不能确定玩家所说的黑影源于哪一层。 |

## 复核步骤

从仓库根目录执行。动作部分依赖四个已生成的基线档位、三代原版备份与二代 archive_00。音画部分还需要项目已有的二代 archive_04、archive_16、玩家动作样本、三代本机资源及本地解析工具。工具路径沿用本工作区的 Nioh3DragonBladePoC，离线代码检查使用已有的 text.bin。特效对照使用 Pillow 和 NumPy。玩家无需准备以上开发素材。

```powershell
$py = 'python'
$env:PYTHONUTF8 = '1'
$research = 'tools/research/v202_combat'
$combat = 'tools/release/combat'
$game = '<NIOH3_GAME_DIR>'
$archive16 = '仁王3妖怪技变身复活/re_sd_v4/deck_pull/archive/archive_16.lnk'
& $py -B "$research/compare_combo_windows.py"
& $py -B "$research/guard_sources.py" --verify-engine --write
& $py -B "$research/audit_flux.py" --game $game --text '<MODDING_TOOLS_DIR>\evidence\runtime-code\text.bin'
& $py -B "$research/pulse_evidence.py" --package "$game/package"
& $py -B "$research/effect_resources.py" --write
& $py -B "$research/verify_sources.py"
& $py -B "$combat/audio/test_audio.py" --game $game --reference $archive16 --pwsh
& $py -B "$combat/visual/test_visual.py" --game $game --pwsh
```

生成的报告仅存于 dist/diagnostics。再次检查时，compare_combo_windows.py 和 effect_resources.py 可用 --check 对照上次生成的报告。verify_sources.py 从报告独立重算预输入、切段和特效参数，与发布配方核对。音效和特效测试在临时目录中运行，--pwsh 额外覆盖 PowerShell 7。玩家包只需要 Windows PowerShell 5.1。

复核动作表能确认分支顺序、按键条件和帧数。未实测的部分包括游戏对同帧输入的处理、连续攻击的体感、音库实际播放、特效遮挡程度和其他 Mod 的实际加载顺序。
