# 动画回封与实际动作库核对

`motion check` 分开核对动画、指定动作库、解压主库和既有日志。四项都通过也只说明文件可复读且请求链相符。动作是否在对的状态、时刻和骨架上播放仍需实机判断。

## 离线命令

在项目根目录执行。以下路径指向你自己的离线素材与编解码器。只需 Python 标准库和已有 DragonBlade PoC 的 `animation/g2a_codec.py`、`animation/g1a_codec.py`，无需导入骨架拟合或游戏插件。编解码器是会执行的 Python 代码，只指定可信目录。可用每条命令的 `--codec` 覆盖环境变量，也可传其中一个文件的完整路径。

```powershell
$py = 'python'
$env:NIOH3_ANIMATION_DIR = '<MODDING_TOOLS_DIR>\animation'
$tool = 'tools/research/martial_assets.py'
& $py -B -I -X utf8 $tool motion summary .\input\0x0000cafe.g1a
& $py -B -I -X utf8 $tool motion repack .\input\0x0000cafe.g1a --out .\out\0x0000cafe.g1a
& $py -B -I -X utf8 $tool motion check .\out\0x0000cafe.g1a --library .\input\0x2082ad97.kidsobjdb --bank 0x11 --key 23 --master .\input\0xd14d76ef.kidsobjdb --log .\input\LooseFileLoader.log
```

上例使用单测的合成编号。实际使用时替换动作键、库记录和文件路径。省略 `--bank` 默认太刀 `0x725A2849`。输入文件名如 `action.g1a` 无法提供资源号，用 `--ktid 0x0000CAFE` 显式指定。带资源号的文件名与显式编号必须吻合。

- `summary` 或 `inspect` 按文件头区分 G2A 0040 与 G1A 0042。每次完整解码，回封全部已知字段并保留未知字节，复读后比较结构和原始字节。G2A 的 `tracks` 统计向量轨道，G1A 统计标量分量。G1A 只存秒数，`frames` 和 `fps` 为 `null`。
- `repack` 仅在无损复读通过后新建输出，拒绝覆盖。CLI 不改曲线。
- `check` 的 `--key` 填 motionKey。若有散件覆盖，`--library` 要给实际加载的那一份解压 KIDS。可先在已有日志里按 `Loaded mod asset successfully: 0x2082AD97` 核对覆盖来源。工具不猜装载顺序。
- `mapped` 检查指定 `0xD186CEEB` 记录中属性 `0x7245DD82` 的唯一命中，检查 `0x9A025F22` 同长度并返回同位置的 `companion`。索引从零起。
- `--master` 接受已解压的主库。此时 `bound` 检查动作 `0x11A85121` 的 `0x9E1E3953` 属性指向的片段，再读片段 `0x34F2EC8B` 的 `0x1927F731` 资源号，要求与预期 ktid 相同。
- `--log` 只看给定日志中对应资源号的 `Loading asset` 且类型为 `G1AFile` 的请求。请传对应会话。已有请求不能证明加载了某个 SHA 的字节，不能证明这次动作执行成功。
- 成功返回 0，核对失败返回 1 并列出 `errors`，输入或解析错误返回 2。未提供主库和日志时 `bound` 和 `requested` 为 `null`，此时成功只覆盖动画与指定库。

## Python 接口与编辑

将 `tools/research` 加到本次进程的导入路径。动画输入可为 bytes 或文件路径。两份库可为解压 bytes、文件路径或重用的 `nioh_assets.kids.Kids` 对象。只查映射可用 `motion.bindings`，此时无需编解码器。参数与 `motion.check` 相同，去掉动画和 `codec`，若需要主库或日志校验，传入 `ktid`。

```python
from dataclasses import replace
from nioh_assets import motion
from nioh_assets.files import write_new

clip = motion.decode(source)
same = motion.repack(source)
report = motion.check(same, library, key=key, bank=bank, master=master, ktid=ktid)
```

编辑时把新目标交给 `repack(..., edit=函数)`。下面只改 G1A 0042 已选中分量的第一条三次曲线常数项，用于验证回封并非透传。实际操作先用 `decode` 查明所选分量及骨骼。目标值必须能由原格式精确表示。工具会拒绝复读后不相等的目标。

```python
def edit(clip):
    bone, *remaining = clip.bones
    component, *others = bone.components
    (a, b, c, _), *rest = component.coefficients
    changed = replace(component, coefficients=((a, b, c, 1.25), *rest))
    updated = replace(bone, components=(changed, *others))
    return replace(clip, bones=(updated, *remaining))

write_new(output, motion.repack(source, edit=edit))
```

G2A 0040 用 `clip.bones[].tracks` 定位 `clip.blocks` 中的系数。用 `motion.codec_for(source)` 取回同一个编解码器，避免在不同模块中创建同名但类型不同的样条块。下面用两帧平移轨测试新建与复读。它只生成合成动画，覆盖原有轨道的操作仅在内存中进行。

```python
codec = motion.codec_for(source)
samples = {0: {1: [(1., 0., 0.), (2., .5, 0.)]}}
new = motion.repack(source, edit=lambda c: codec.canonical_linear_clip(c.fps, samples))
clip = motion.decode(new)
assert codec.evaluate_track(clip, clip.bones[0].tracks[0], 1) == (2., .5, 0.)
```

若只修改一根骨骼，先按该轨的 `first_block` 和键数核对待换区域，保留其余压缩块。工具不改骨架、状态机和事件，也不自动校正根运动。

## 验证

```powershell
& $py -B -I -X utf8 tools/research/nioh_assets/motion/tests.py -v
```

单测自造两种动画、动作库、主库及日志，不依赖现场或历史包。设好上述环境变量执行全部 11 项。未指定时仅运行 7 项，另 4 项编解码器测试显示跳过。

2026-12-15 以离线原始封包、覆盖库及保存的日志交叉复核。SHA-256 以下取前 12 位。

| 输入 | 离线复核结果 |
| --- | --- |
| 原封包内九段动画 | 各自 SHA 与原构建清单一致，解码回封 9/9 逐字节相同 |
| 解压主库 `e84416e66334` 和封包内库 `43e66c1aebea` | 资源号链 9/9，封包内动作库命中 9/9 |
| 修正前实际覆盖库 `848c149fe133`，旧会话日志 `0c30fb230686` | 426 项中命中 0/9，历史请求 0/9，原生对照 6/6 |
| 修正后实际覆盖库 `3a9b9b2774c5`，新会话日志 `5e338fb2885d` | 435 项中命中 9/9，索引 426 至 434，历史请求 9/9，原生对照 6/6 |
| 后续 D4 九段动画和四个原生动画样本 | 13/13 逐字节一致，覆盖两个魔数 |

例如 `0x3FA70CC7 → 0x9344B3D3 → 0x3B75EF2B`。前后主库映射均存在，只有修正后的覆盖库在索引 426 找到此键。以上为离线复核和既有请求证据，本次没有启动游戏。
