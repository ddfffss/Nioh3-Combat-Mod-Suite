# 自制 G1EM 特效网格

支持已验证的 `ME1G1000` 单流特效网格。一个文件可含 1 到 65,535 个独立三角条带子网格。编解码只用 Python 标准库，无须游戏、旧候选或第三方模型软件。输入须是解包后的 G1EM 或下面的 JSON。角色骨骼、蒙皮、其他顶点布局及整包安装不在该工具范围。

## 最小例子

在项目根运行下列 PowerShell 命令。[example.json](example.json) 是手写的渐变四边形，共四个顶点、两个三角形。命令只创建新文件，重跑时换一个空目录。

```powershell
$py = 'python'
$tool = 'tools/research/martial_assets.py'
$dir = 'tools/research/nioh_assets/mesh'
$out = "$dir/example-out"
& $py -B -I -X utf8 $tool mesh import "$dir/example.json" "$out/sample.g1em"
& $py -B -I -X utf8 $tool mesh inspect "$out/sample.g1em"
& $py -B -I -X utf8 $tool mesh export "$out/sample.g1em" "$out/edit.json"
& $py -B -I -X utf8 $tool mesh import "$out/edit.json" "$out/again.g1em"
Get-FileHash "$out/sample.g1em","$out/again.g1em" -Algorithm SHA256
```

两份结果都应为 244 字节，SHA-256 前缀 `503b207a7d65`。改形状时编辑 `edit.json` 中的 `position`，再导入到新路径。模型增加子网格时，在 `meshes` 里追加完整对象，每个对象的索引重新从 0 开始。工具按列表顺序生成网格序号，重排后需要同步调整发射器绑定。

## 字段与检查

每个子网格有 `vertices` 和 `indices`。想手写多个独立条带时，把 `indices` 换为 `"strips": [[0,1,2], [2,1,3]]` 即可。编码时会插入重复索引，按前一条的奇偶长度修正下一条的首面方向。导出统一保留完整 `indices`，包括原有连接项。索引是条带顺序，连续三项形成一面，奇数起点的三项反排。

|顶点字段|存储|含义|
|---|---|---|
|`position`|4 个半精度数|局部 X、Y、Z、1|
|`normal`|4 个半精度数|单位法线 X、Y、Z、0|
|`color`|4 个无符号字节|R、G、B、A，各为 0 到 255 的整数|
|`uv`|2 个半精度数|U、V，允许超出 0 到 1|
|`tangent`|4 个半精度数|与法线正交的单位切线，末项为 1 或 -1|

- `summary` 对实际存储的半精度数复测。源 JSON 首次导入可能发生舍入。对支持的二进制，`encode(read(blob))` 应逐字节相同，包括负零、原始连接项和顶点顺序。
- `meshes[i].bounds` 为从局部原点量起的各轴最大绝对值，可交给 `emitter bind --mesh 文件 --index i`。另有 `xyz_min/max`、`uv_min/max`、`color_min/max`。
- `stitches` 按包含重复索引的三项窗口计数。`triangle_count` 统计三个索引互异的面，其中非连接的零面积面记为 `degenerate`，阈值为叉积长度小于 1e-10。`winding_issues` 表示非退化面的叉积与平均法线点积不为正。`unused_vertices` 表示完全未被索引的顶点数。
- 每个子网格须有有效面、无未用顶点、无退化面和反向面，法线与切线的长度误差、点积绝对值均小于 0.001。结构可读而几何不合格时，`inspect` 和 `import` 返回 1，后者不写文件。`export` 可导出结构正确的模型供修复，同样返回 1 提示问题。

## Python 与测试

项目库路径为 `tools/research`。调用 `from nioh_assets import mesh` 后，`mesh.read(blob)` 读取 JSON 对应的字典，`mesh.encode(model)` 做结构检查并返回字节，`mesh.summary(blob)` 给出可序列化报告。程序化建模可用 `mesh.join_strips(strips)` 和 `mesh.triangles(indices)`。写出前请检查 `summary(blob)["ok"]`。命令行 `import` 已包含这一步。

独立测试在本目录中临时创建小样，运行后自动清理。

```powershell
& $py -B -I -X utf8 "$dir/tests.py" -v
```

## 离线实物对照

单独只读 D12 离线包的自制资源 `5D1A12A7`，通过 JSON 序列化、反序列化和重编，176,092 字节全部一致。原始 SHA-256 为 `c59dca80347963a156c5f88e0a8518c5d98e239241b0c8541450a3c879f3078a`。对照原检查器的全部位置、RGBA、带方向的三角形及包围值，结果一致。四项均无未用顶点、退化面或绕序错误。独立测试不加载这份资源。

|序号|顶点|索引|三角形|重复索引窗口|
|---:|---:|---:|---:|---:|
|0|1464|1534|1392|140|
|1|1764|1798|1728|68|
|2|1064|1194|932|260|
|3|560|638|480|156|
|合计|4852|5164|4532|624|

在内存中取第一份 D12 发射器作为模板，将各子网格的 `bounds` 依次交给 `emitter.bind`，索引为 0 至 3，亮度编码为 17、17、17、18，四份 G1E 与原文件逐字节一致。工具不保存这些游戏资源。上述结果只核对数据结构、几何和二进制往返，新作的挂点、材质和屏幕效果仍需实际验证。

### 与公开读取器的差异

只读对照了 [Project-G1M 的 G1EM.h](https://github.com/hearhellacopters/Project-G1M/blob/main/Source/Public/G1EM.h#L205-L310)，没有引入代码或运行该工具。该头文件包含两种字节序的处理与多缓冲记录循环。16 字节文件头、8 字节顶点声明项和 24 字节子网格记录与本例相合，索引段却按每项 2 字节前进。本工具只处理实测的小端单流布局，索引每项 4 字节。

D12 的 5,164 项索引从 `0x25ECC` 起。按每项 2 字节会在 `0x28724` 把 2492 至 2497 六个连续索引当作首条记录，读完四条还剩 10,328 字节。按每项 4 字节在 `0x2AF7C` 读出首条 `(0, 4, 0, 1464, 0, 1534)`，四条恰好到文件末尾。此结论只适用于该头文件的偏移算法与本项目样本。
