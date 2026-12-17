# Blender 修订现有 G1EM

用于保留条带和子网格编号的局部修订。支持 [mesh](../mesh/README.md) 的小端单流 `ME1G1000`。输入为自制网格的原始解包字节。每次回编均需要同一份原件。

## 操作

在项目根运行下列 PowerShell 命令。工作目录示例指向新的离线位置，Blender 使用主工具配置的便携版。

```powershell
$py = 'python'
$tool = 'tools/research/martial_assets.py'
& $py -B -I -X utf8 $tool mesh import tools/research/nioh_assets/mesh/example.json out/fx_demo/input.g1em
& $py -B -I -X utf8 $tool blender export out/fx_demo/input.g1em --out out/fx_demo/edit.blend
```

1. 打开 `edit.blend`。大纲视图里每个 `FX 000` 这类分层对应一个子网格，按小键盘斜杠可单独查看选中对象。实体视图显示顶点颜色，材质预览另外显示透明度。此材质仅作参考。
2. 选网格，按 Tab 进入编辑模式移动点。坐标由游戏的 `(x,y,z)` 转为 Blender 的 `(x,-z,y)`，比例为 1。勿在物体模式留下位移、旋转、缩放，也不要合并重合点。
3. UV 编辑器修改 `UVMap`，纵轴原样。一个顶点的所有面角须用相同的 UV。顶点绘制使用活动的 `Color` 层，RGB 按 sRGB 读写，Alpha 按线性值读写。默认是逐点字节色。
4. 保留 `nioh_vertex` 原始点号、`nioh_part` 子网格号和 `nioh_source` 哈希。返回物体模式并保存。用原件和编辑后的文件生成新的 G1EM。

```powershell
& $py -B -I -X utf8 $tool blender import out/fx_demo/input.g1em out/fx_demo/edit.blend --out out/fx_demo/rebuilt.g1em
& $py -B -I -X utf8 $tool mesh inspect out/fx_demo/rebuilt.g1em
```

`changed` 统计位置、UV、颜色实际变化的顶点数。`rounded_away_components` 记录舍入后回到原值的分量数。若 `bounds_changed` 非空，请按这些序号同步更新 G1E 的网格包围值。回编不会写 G1E 或安装文件。

## 边界

法线、切线、符号位、子网格顺序、连接索引和未动分量沿用原件。只使用一个活动 UV 层和一个活动色层。拒绝原件不符、丢失编号、增删对象、改变面连接或绕序、孤立边、拆 UV、修改器和未应用的物体变换等情况。材料节点、集合颜色及视图隐藏状态只用于工作区。需要增删点、拆面或重算法线时请使用新建网格流程。

## 离线回归

测试脚本自身清空工作场景。请通过下面的独立后台进程运行，输出请用游戏目录外的全新目录。脚本自行生成包含 256 档颜色、负零和跨条带连接的三层小样。已有项目自制 D12 网格时可在最后追加 `--d12 路径`，按原 SHA-256 校验并执行同一组保存和重开试验。

```powershell
$blender = '_reference/blender-4.5.9-windows-x64/blender.exe'
& $blender --background --factory-startup --offline-mode --disable-autoexec --python-exit-code 1 --python tools/research/nioh_assets/fx_edit/tests.py -- --out out/检验-特效编辑
```

测试会重开生成的 .blend，要求未修改时完整字节相同。第二次只改第 0 层第 1 点的 Z、RGBA、UV，逐字节比对预期位置，并测试异常拓扑、标识和变换。不会启动游戏。
