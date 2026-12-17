# 仁王 3 武技素材工具

新武技从[设计与验收](../../../docs/武技设计与验收.md)开始。做素材时用同一条[命令行入口](../martial_assets.py)。查清单、读散件、制作和离线预览分开运行。**游戏启动、安装、存档、打包发布都不在这里执行。**

| 现在要做的事 | 先用什么 | 可以得到什么 |
| --- | --- | --- |
| 看动作、改曲线 | [motion](motion/README.md) | 按魔数识别 G1A 0042 和 G2A 0040，解码、逐字节回封、Python 曲线编辑、指定动作库与主库核对 |
| 查空手、手抖、断光、空判定 | `audit` 和[太刀清单](examples/katana.json) | 按实际输入组合核对 01、02、03、KIDS、RDB、散件、判定和贴图来源 |
| 做自制特效 | [mesh](mesh/README.md)、[emitter](emitter/README.md)、`build` | 网格 JSON 往返、条带及包围检查、原生直接层重绑、一次生成同一网格的多层散件 |
| 从零做特效、修改现有形状 | [Blender 工具](blender/README.md) | [自制网格](fx_new/README.md)从任意指定对象生成，或[保留原条带](fx_edit/README.md)改位置、顶点色和 UV |
| 调整普通模型或流式模型 | [blender export / import](blender/README.md) | 已核布局的刚性 G1M、G1MS 移点，保留顶点编号、骨架与原始索引。需同一份原件 |
| 判断贴图有没有提供细节 | [blender review](blender/README.md)、`texture inspect --mesh` | 分层对照顶点色与贴图合成，查看 UV 范围和颜色。可直接打开 [D12](../../../Wave11_next/素材工坊回归/Blender/D12/review.html) 和[星环](../../../Wave11_next/素材工坊回归/Blender/orbit/review.html) |
| 找普通模型与贴图 | `preview --model`、`texture lookup`、`extract` | G1M 结构与几何预览，按模型查映射，按资源号只读单件 |
| 修改贴图 | `texture inspect / export / import` | 调用已有的 kassent 工具处理 G1T 与同规格 DDS，复读全部图像 |
| 看画面 | `preview` | 断网运行 G1 Viewer，对照网格数、三角形、选层及贴图，保存独立预览 PNG |

先看[GitHub 工具复用清单](上游工具.md)。动画沿用本机 DragonBlade 编解码器。普通模型复用 vlyro 的解析和量化，素材制作与材质对照用 Blender，独立复核用 G1 Viewer。两个查看器都不能替代游戏实际渲染。

## 直接跑一遍

在项目根目录执行 PowerShell。以下变量只在当前进程生效。输出文件或构建目录须为新路径。命令换一轮时重新生成 `$out`。

```powershell
$py = 'python'
$tool = 'tools/research/martial_assets.py'
$kit = 'tools/research/nioh_assets'
$spec = "$kit/examples/katana.json"
$env:NIOH3_ANIMATION_DIR = '<MODDING_TOOLS_DIR>/animation'
$env:NIOH3_MAPPING_DIR = '<MODDING_TOOLS_DIR>/tools/mapping-database'
$out = "out/武技素材-$([guid]::NewGuid().ToString('N'))"
& $py -B -I -X utf8 $tool audit $spec --out "$out/audit.json"
if ($LASTEXITCODE -ne 0) { throw '先核对报告里的 errors 和输入路径' }
& $py -B -I -X utf8 $tool build $spec --out "$out/layers"
& $py -B -I -X utf8 $tool preview --spec $spec --raw 401145 --out "$out/blade.png"
& $py -B -I -X utf8 $tool preview --spec $spec --reference --out "$out/reference.png"
```

- **不依赖游戏的小样**可直接跑 `& $py -B -I -X utf8 $tool mesh import "$kit/mesh/example.json" "$out/sample.g1em"`。再用 `preview --mesh "$out/sample.g1em" --out "$out/sample.png"` 看渐变面。
- **本地依赖**　网格和发射器只用标准库。解包及动画依赖可信的本地 Python 模块。太刀握持样本另需 NumPy、SciPy 和指定的绑定文件。预览另需本机 Playwright Python、Chromium 和固定版本的[查看器 ZIP](上游工具.md)。其它命令无需浏览器。程序不会联网下载依赖。
- 返回 **0** 表示本次请求的项目通过，**1** 表示已查到不一致或没有映射，**2** 表示参数、输入、解析或写入失败。先看 `summary.errors`，再查同名 `errors[].code` 的动作、槽、帧和编号。`warnings` 保留需要人工判断的差异。
- 清单里的相对路径从清单所在文件夹起算，命令行参数从当前目录起算。编号使用十进制或 `0x` 前缀。只把可信目录交给 `--codec` 和 `--mapping`，这两处会加载 Python 代码。

## 换成自己的武技

复制[示例清单](examples/katana.json)到新工作目录，重算相对路径。把目标记录、实际生效库和动作来源写清楚。合成检查只覆盖清单里列出的内容。

| 字段 | 取值和作用 |
|---|---|
| `payload`、`entry01`、`entry02` | 指定含 `package` 和 `archive` 的离线候选根及武器条目。01、02 与 03[690] 分别校验配套索引。缺省在候选的 `archive` 读取。 |
| `archive01`、`archive03` | 增量包可显式引用沿用的档案目录。太刀例用 D8 的 01、D 的 03、D12 的 02 与 package。换成自带整包时删去两个借用字段。 |
| `base_package`、`base_streams` | 仅借读列明且候选缺少的原版分卷。要求 root.rdx 一致，使用候选 root.rdb 的位置和资源身份。已经存在但损坏的候选分卷会报错。示例不借 D 自有 158 卷。来源及 SHA-256 见 `resources`。 |
| `library`、`bank`、`motions` | 指定真正被选中的解压动作库、动作库对象号，以及 motion 号到预期动画资源号的表。工具要求同一个 motion 的所有动作行共用一个 motionKey，再查库、片段和资源号。 |
| `animations`、`bones` | 指向实际散件目录，文件名采用 `0xXXXXXXXX.g1a`。省略目录或传 `--packed-animations` 会查包内版本。可列出必须存在的骨号。不会猜散件优先级。 |
| `mount`、`mount_library`、`database` | 可要求每段第 0 帧都有指定挂接对象。再给实际模型库可追到 G1M、材质、KTID、各槽的贴图对象与 G1T。外部映射库只作对照，新物件未收录会提示。 |
| `controls` | 直接复用[原有取消检查](../check_martial_art.py)。`base` 指向原生对照所在的 01 目录，`owners` 是技能号，`like` 沿用旧脚本的十六进制动作号对照写法。覆盖技能所属的全部有动作状态，包含借用原生动作的状态。详见 `controls.lines`。 |
| `hits` | 可按 motion 指定物理判定窗，使用左闭右开区间，如 `[[9,14]]` 对应帧 9 至 13。工具按整表行序累计判定数，检查引用差异和越界，另对照每个派生动作的窗口。 |
| `katana_grip` | 限用双手固定握刀的目标动作。沿用 D3 的三代候选前 25 关节与原生 2000 第 0 帧，比较轨道集合、21/22 挂点、局部握持偏差及端点速度峰。D3 误差限 0.03，参考端点沿 22 的 +Z 延伸 112.532。单手、换手和其它骨架请移除此项，另选对照。 |
| `follow`、`template` | 用 03 原始效果号指定 `bone` 和从 0 起的子网格 `index`，可另填 `power` 和 `color`，默认 17 与 `0xFFFFFFFF`。指定原生模板资源号时还要验证重建结果逐字节相同。仅对声明为跟随的效果检查这套约束。 |
| `carry` | 可按效果号指定目标 motion 及允许继承的来源 motion。同步核对 02 的继承号和主库的来源事件 ID，检查同帧开新关旧是否误关。太刀满蓄松手可从起蓄或保持接入。 |

## 改一个网格再看效果

下面继续使用前面的变量和 `build` 输出。所有生成的散件只放在离线工作目录。

```powershell
& $py -B -I -X utf8 $tool mesh export "$out/layers/0x5D1A12A7.g1em" "$out/edit.json"
# 在 edit.json 里编辑自制顶点、UV、颜色或条带，保持清单引用的子网格序号。
& $py -B -I -X utf8 $tool build $spec --mesh "$out/edit.json" --out "$out/variant"
$base = (Get-Content $spec -Raw -Encoding UTF8 | ConvertFrom-Json).base_package
& $py -B -I -X utf8 $tool extract $base --id 0xA6B6095D --out "$out/detail.g1t"
& $py -B -I -X utf8 $tool preview --mesh "$out/variant/0x5D1A12A7.g1em" --emitter "$out/variant/0xCB2AFDB4.g1e" --texture "$out/detail.g1t" --out "$out/cut.png"
```

`build` 读取普通播放库对应的 03 行、主库 EC 和模板，按存入半精度后的实际顶点计算每层包围值，复读后写 `manifest.json`。输出仅包含一份共用 G1EM、对应 G1E 和报告。制作新编号、注册播放库、写 01/02/03、实装与发布需要各自的项目流程。没登记的新效果可先用 `mesh import` 和 `emitter bind` 做单件。

| D12 层 | 03 原始号 | 发射器 | 子网格 | 挂点 | 独立离线画面 |
|---|---:|---|---:|---:|---|
| 银蓝剑身 | 401145 | `0x9E1204EB` | 0 | 22 | [剑身](../../../Wave11_next/工具回归/离线复核/blade.png) |
| 横斩弧光 | 402535 | `0xCB2AFDB4` | 1 | 1 | [弧光](../../../Wave11_next/工具回归/离线复核/cut.png) |
| 起蓄 | 80206 | `0x2C113092` | 2 | 22 | [起蓄](../../../Wave11_next/工具回归/离线复核/summon.png) |
| 满蓄提示 | 402920 | `0x549FB951` | 3 | 22 | [亮点](../../../Wave11_next/工具回归/离线复核/focus.png) |

**预览的限度。** 查看器用自己的渲染环境。程序比对界面里的子网格、三角形和所选图层，传入贴图时另查纹理页的格式与尺寸。v1.4.0 的状态行有时会停在 `decoding textures 1/1`，以纹理页和模型实际显示为准。它没有模拟三代动作切换、实际装备、原机混合、发光、残影寿命或最终相机。

## 查贴图和普通模型

```powershell
& $py -B -I -X utf8 $tool texture lookup 0x52453B9E
& $py -B -I -X utf8 $tool texture inspect "$out/detail.g1t"
& $py -B -I -X utf8 $tool texture export "$out/detail.g1t" --index 0 --out "$out/edit.dds"
& $py -B -I -X utf8 $tool texture import "$out/detail.g1t" "$out/edit.dds" --index 0 --out "$out/new.g1t"
```

`lookup` 查普通 G1M。太刀样本从挂接对象 `933D4878` 经模型库找到[参考模型](../../../Wave11_next/工具回归/离线复核/reference.png) `52453B9E` 和绑定表 `43ECC69D`。表里的 5 个值须再经 TextureObject 解析，核对最终 G1T。参考模型预览只查看几何和骨架信息，玩家当前造型仍由实机确认。单独看其它模型用 `preview --model 文件.g1m --out 新文件.png`。

自制 G1EM 的贴图另走 `03 原始号 → 播放库 / 预载 → EC → 材质 → 槽表 → 贴图对象 → G1T`。D12 的 10530 材质组是 `787ED9A2`，第 0 槽最终为 `A6B6095D`。G1T 导入要求同规格、同格式、同 mip 数和图像字节数。复读检查每张图像的元数据和像素摘要。修改共享原生贴图前应单独规划私有引用，避免牵连其它效果。

## 如何复测

```powershell
& $py -B -I -X utf8 tools/harness/test_martial_assets.py -v
& $py -B -I -X utf8 tools/harness/test_blender_assets.py -v
& $py -B -I -X utf8 "$kit/examples/check_blender.py" --out "$out/blender" --preview
& $py -B -I -X utf8 "$kit/examples/check_katana.py" --out "$out/regression" --preview
& $py tools/harness/run_checks.py
```

[回归脚本](examples/check_katana.py)调用正式 CLI 对照 D12 回执、早期覆盖库、包内旧曲线、D7 的 01 和 D10、D11 的 02 与 package。另用相同的取消检查函数跑 D5、D6 的十二态对照。它只替换指定的环节，结果属于离线对照。省略 `--preview` 可跳过 UI。见[本次报告](../../../Wave11_next/工具回归/离线复核/results.json)和[D12 完整追踪](../../../Wave11_next/工具回归/离线复核/D12.json)。

素材检查通过后，仍要按[武技验收文档](../../../docs/武技设计与验收.md)单独检查取消、残心、技能学习、换格、连段、伤害及削精。在同一场的日志和录像里区分资源被请求、转场时实例是否继承、玩家是否看得见及实际命中。
