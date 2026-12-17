# 从 Blender 新建特效网格

在 Blender 4.5 中制作静态特效。每个指定的网格对象导出为一个 G1EM 子网格，按命令行的对象顺序从 0 编号。导出使用当前帧的世界坐标及修改器计算结果。源场景保持不变。

## 美术准备

1. 在当前视图层中创建网格对象并命名。原点放在预期挂点，调整整个造型相对世界原点的位置。建议先用极小样本核对单位。Blender 的 `(x,y,z)` 对应游戏的 `(x,z,-y)`，比例为 1，场景单位显示设置不参与换算。
2. 展开 UV。优先读取 `UVMap`，找不到时读取活动 UV。U 和 V 都保持原方向。各三角形的 UV 在半精度存储后仍须有面积。镜像 UV 可用。
3. 按需绘制颜色属性 `Color`，也可使用活动颜色属性。支持点域和面角域的字节色、浮点色。按 Blender 的 `color_srgb` 读取 RGB 和线性 Alpha，各通道截到 0..1 后量化为 8 位。没有颜色时使用不透明白色。节点着色器和图片不会烘入顶点色。
4. 核对面朝向和法线。Blender 提供三角化、面角法线及 UV 切线。五边及以上的面会先在临时副本上三角化。导出会沿不同 UV、颜色、法线和切线拆点。负行列式的世界变换会同时反转三角绕序、切线手性，报告中显示 `mirrored=true`。零缩放无法求逆。面积极小或离原点太远时，半精度位置可能合并，复读会拒绝退化面。

动画、蒙皮和实例引用不会保存到此静态格式。使用几何节点时先将实例实现为网格。多个材质槽仍算一个子网格，需独立绑定时请分对象。

## 生成四层原创星环并复核

在项目根目录执行下列 PowerShell。测试只在后台空场景运行，输出使用一个从未创建的新目录。第二次执行请改目录名。

```powershell
$blender = '_reference/blender-4.5.9-windows-x64/blender.exe'
$py = 'python'
$tool = 'tools/research/martial_assets.py'
$out = 'out/orbit_demo'
& $blender --background --factory-startup --offline-mode --disable-autoexec --python-exit-code 1 --python tools/research/nioh_assets/fx_new/tests.py -- $out
& $py -B -I -X utf8 $tool blender new "$out/orbit.blend" --object Star --object Halo --object Petals --object Rays --out "$out/replay.g1em"
& $py -B -I -X utf8 $tool mesh inspect "$out/replay.g1em"
Get-FileHash "$out/orbit.g1em","$out/replay.g1em" -Algorithm SHA256
```

样本包含中央八芒星 Star、起伏光带 Halo、旋转排列的花瓣 Petals 和外围菱光 Rays。四层分别有 16、96、16、16 个有效三角形。按文件自带界面打开时，Layout 工作区默认使用顶视图、实体着色和顶点色。按 F12 可用工作台相机复核彩色构图。若关闭了加载文件界面的选项，可手动切换顶视图和实体着色中的属性颜色。两次导出的对象顺序、帧和内容一致时，比较两份 G1EM 的哈希。Blender 4.5.9 本地复核的 210 个顶点、144 个三角形共 10,300 字节，SHA-256 前缀为 `5e0aae9a3152`。后续可用 `emitter bind --mesh` 读取包围值，索引跟随导出顺序。

## 在 Blender 脚本中调用

将项目的 `tools/research` 加入 Python 搜索路径后调用。

```python
from nioh_assets import fx_new
blob, report = fx_new.build(["Star", "Halo"])
print(report["triangle_count"], report["meshes"][1]["bounds"])
```

函数只返回二进制和可序列化的统计结果。它使用已有的 `mesh.join_strips`、`mesh.encode` 和 `mesh.summary`，校验半精度网格的绕序、法切线与字节往返。独立测试覆盖反序导出、光带首尾 UV 缝、点色与面角颜色、多边形及自定义法线、负缩放、修改器、缺 UV、半精度退化等。以上均为离线检查，不能判定游戏中的挂点、材质和显示效果。
