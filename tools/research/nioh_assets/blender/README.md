# Blender 模型与特效制作

**先选要保留的东西。** 原件有固定的骨架、顶点编号或条带时，用 `export → import`。要从零设计一层特效、改变拓扑或重新拆 UV 时，用 `new`。两条路生成散件后都可以用 `render` 看回编成品。`review` 专门用来比对特效贴图。

| 手头的素材 | 可编辑内容 | 可直接打开的离线示例 |
| --- | --- | --- |
| 普通 G1M | 原有刚性网格的位置。重算 GM1G 包围盒 | [模型工程](../../../../Wave11_next/素材工坊回归/Blender/models/ordinary.blend) · [单贴图参照](../../../../Wave11_next/素材工坊回归/Blender/models/ordinary.png) |
| 独立流式 G1MS | 原量化范围内的顶点位置。保留 meshlet、原始索引和可见性数据 | [流式工程](../../../../Wave11_next/素材工坊回归/Blender/models/streamed.blend) · [几何参照](../../../../Wave11_next/素材工坊回归/Blender/models/streamed.png) |
| 已有单流 G1EM | 位置、逐点 UV 与顶点 RGBA。保留层号、条带、法线和切线 | [D12 四层工程](../../../../Wave11_next/素材工坊回归/Blender/D12/0x5D1A12A7.blend) · [配套原件](../../../../Wave11_next/素材工坊回归/Blender/D12/0x5D1A12A7.g1em) · [逐层材质对照](../../../../Wave11_next/素材工坊回归/Blender/D12/review.html) |
| 自己做的 Blender 网格 | 按对象顺序生成新的 G1EM。支持 UV 缝、逐面角颜色、修改器和镜像变换 | [原创星环工程](../../../../Wave11_next/素材工坊回归/Blender/orbit/orbit.blend) · [成品轮廓](../../../../Wave11_next/素材工坊回归/Blender/orbit/color.png) · [贴图对照](../../../../Wave11_next/素材工坊回归/Blender/orbit/review.html) |

## 先试一个小样

在项目根目录执行 PowerShell。便携版位于 `_reference/blender-4.5.9-windows-x64/blender.exe`，从 Blender 的「文件 → 打开」选择工程，另存副本后编辑。工作文件中的颜色与材质只供查看。工具不装插件、不写游戏目录、不修改输入或既有结果。

```powershell
$py = 'python'
$tool = 'tools/research/martial_assets.py'
$kit = 'tools/research/nioh_assets'
$sample = 'Wave11_next/素材工坊回归/Blender'
$out = "out/美术-$([guid]::NewGuid().ToString('N'))"
$env:NIOH3_ANIMATION_DIR = '<MODDING_TOOLS_DIR>/animation'
$env:NIOH3_MAPPING_DIR = '<MODDING_TOOLS_DIR>/tools/mapping-database'
$package = '<NIOH3_GAME_DIR>/package'
& $py -B -I -X utf8 $tool blender new "$sample/orbit/orbit.blend" --object Star --object Halo --object Petals --object Rays --out "$out/orbit.g1em"
& $py -B -I -X utf8 $tool blender render "$out/orbit.g1em" --out "$out/orbit.png"
& $py -B -I -X utf8 $tool preview --mesh "$out/orbit.g1em" --out "$out/viewer.png"
```

`new` 按给出的对象顺序固定层号。星环前三条命令依次验证生成、Blender 从散件复读、G1 Viewer 独立解码。原样重放应得到 `5e0aae9a3152` 开头的 SHA-256，四层共 210 点、144 面。作者工程重命名后，同步更新 `--object`。新建时要有 UV，详细设置见[新网格说明](../fx_new/README.md)。

## 修现有网格

```powershell
$base = "$sample/D12/0x5D1A12A7.g1em"
& $py -B -I -X utf8 $tool extract $package --id 0xA6B6095D --out "$out/0xA6B6095D.g1t"
$tex = "$out/0xA6B6095D.g1t"
& $py -B -I -X utf8 $tool blender export $base --layer 0 --texture $tex --out "$out/edit.blend"
& $py -B -I -X utf8 $tool blender import $base "$out/edit.blend" --out "$out/unchanged.g1em"
```

1. **先空跑一次。** 比较 `source_sha256` 与 `output_sha256`。未改动的回编件应与原件逐字节相同。工作文件 `.blend` 是中间产物，和原件的哈希不同。
2. **再做一处看得见的修改。** 打开 `edit.blend`。初始只显示第 0 层，其他层可在大纲里点眼睛恢复，或在物体模式按 Alt+H。按 Tab 在编辑模式移点，编辑完切回物体模式，另存 `edited.blend`。带 `--texture` 的工程会内嵌 DDS 并重开核对，材质预览能查看那张图。单纯移点不需要贴图。
3. **保留原始编号。** 不要合并重合点、删面、改绕序或留下物体变换。顶点色、UV 和半精度的处理见[已有特效网格说明](../fx_edit/README.md)。游戏坐标 `(x, y, z)` 对应 Blender `(x, -z, y)`，不额外缩放。
4. **回看成品。** 根据 `changed` 核对位置、UV、颜色数量。小于半精度分辨率的修改可在 `rounded_away_components` 中看到。`bounds_changed` 指出哪些层的发射器包围值要同步，原有 `build` 会从回编后的网格重新计算。

```powershell
& $py -B -I -X utf8 $tool blender import $base "$out/edited.blend" --out "$out/edited.g1em"
& $py -B -I -X utf8 $tool texture inspect $tex --mesh "$out/edited.g1em"
& $py -B -I -X utf8 $tool blender review "$out/edited.g1em" --texture $tex --out "$out/review.html"
& $py -B -I -X utf8 $tool build "$kit/examples/katana.json" --mesh "$out/edited.g1em" --out "$out/layers"
```

最后一步只适合该清单对应的四层结构。其他项目需先匹配自己的资源、子网格序号和父节点。`build` 只出散件和清单，不会改变游戏里的绑定。

## 看清 UV 和贴图的作用

`blender review` 生成一个可独立打开的本地 HTML。点层号、拖动分界或用方向键切换。左右是同一层、同一机位和同一背景。左侧是顶点色和透明度，右侧额外乘入一张贴图的颜色和透明度。`--layer 1` 可以只看第二层。静态图使用 `blender render`，可用 `--view xz` 固定游戏坐标平面。不同层自动适配取景，不能只按画面大小比较游戏中的尺度。

- `span_texels` 用原始 UV 的最大值减最小值，再乘贴图宽高。它表示跨度。`unique_addresses` 才是所有顶点按最近点、重复寻址落在第 0 级的不同地址数。端点可能落在相邻格，两个数不用相等。
- `unique_values` 统计这些位置读到的颜色，不能反映三角形内部所有像素。`max_channel_delta` 是两张 Blender 输出图在相同像素上最大的 RGB 通道差，范围 0～255。两种指标应一起看。
- [D12 的来源](../../../../Wave11_next/D12/art12.py)沿用[原始条带生成](../../../../Wave11_next/D10/mesh10.py)的 `0.484375～0.515625`。四层在 `0xA6B6095D` 上各跨 4×2 纹素，取到 10 个地址，RGB 都是 255，Alpha 为 254 或 255。两张渲染图的最大通道差均为 1。同贴图下星环各层为 192、204、180、223。若希望贴图画出可辨花纹，应让相应面展开到纹理细节区域。
- `--texture` 可接单图 G1T 或 DDS。多图 G1T 先用 `texture export --index`。材质节点为了对照 DDS 原点会翻转 V，回写 UV 不翻转。这里使用 Blender 的材质、插值、混合和相机，未复现游戏的着色器、其他贴图槽、动态 UV、曝光、发射器、挂点或寿命。最终效果仍需实机录像。

## 普通模型与流式模型

```powershell
& $py -B -I -X utf8 $tool extract $package --id 0x52453B9E --out "$out/ordinary.g1m"
& $py -B -I -X utf8 $tool extract $package --id 0x00B5DFDC --out "$out/streamed.g1ms"
& $py -B -I -X utf8 $tool blender export "$out/ordinary.g1m" --out "$out/ordinary.blend"
& $py -B -I -X utf8 $tool blender import "$out/ordinary.g1m" "$out/ordinary.blend" --out "$out/ordinary-copy.g1m"
& $py -B -I -X utf8 $tool blender import "$out/streamed.g1ms" "$sample/models/streamed.blend" --out "$out/streamed-copy.g1ms"
```

两类文件都有 `_M1G9300` 与 `SM1G` 骨架块。本机验证了 DX11 `GM1G5400`、单绘制独占 32 字节刚性顶点流、三角形列表。普通样本有 9 个几何分段，位置为 float32。流式样本有 22 个分段，位置前三项为量化 uint16，W 保持原值。只支持已核验的单组量化中心和半径。多组量化、骨骼权重、布料、新增普通模型拓扑和流式可见性重建未接入。

- 模型工程的骨骼号和材质号方便辨认分组。骨架、材质、索引、法线、切线和 UV 由原件保留。预览材质不回写。大幅变形可能令静态法线不再合适。
- 相同顶点组成的重复流式面在 Blender 只显示一次。`triangle_references` 记录原始三角引用数，`triangle_count` 为视图面数。工具保留原始 meshlet 数据，避免依次重建。流式修改仍需在实机多距离、多视角检查剔除。
- 原件错配、UV 变化、顶点编号或面连接改变、物体变换、量化越界会拒绝生成。请回到对应工程修改。要从任意几何新建效果时走 `blender new`。

## 依赖和复测

本机工具与校验值见[上游工具](../上游工具.md)。命令默认使用项目的便携版 Blender 4.5.9，亦可传 `--blender` 或设置 `NIOH3_BLENDER`。命令以独立后台进程运行，使用临时用户目录、离线模式和禁用自动执行。只打开可信的工作文件。模型解析需要固定的 vlyro ZIP、NumPy 和 pyquaternion，贴图取样和交互页还需 Pillow。`preview` 和交互页自动测试另用现有 Playwright 与 Chromium。查看生成好的 HTML 只需浏览器。

```powershell
& $py -B -I -X utf8 tools/harness/test_blender_assets.py -v
& $py -B -I -X utf8 "$kit/examples/check_blender.py" --out "$out/regression" --preview
& $py tools/harness/run_checks.py
```

[工作流复测脚本](../examples/check_blender.py)调用正式 CLI。省略 `--preview` 会跳过渲染、G1 Viewer 和页面交互测试。见[本机完整结果](../../../../Wave11_next/素材工坊回归/Blender/results.json)、[既有网格测试](../../../../Wave11_next/素材工坊回归/Blender/fx-edit.log)、[新建网格测试](../../../../Wave11_next/素材工坊回归/Blender/fx-new.log)和[原有武技回归](../../../../Wave11_next/素材工坊回归/太刀回归/results.json)。
