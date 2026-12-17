# 三代 G1E 单网格效果

只读解压后的 XF1G5200 直接层 33 和嵌套层 25。写入只接受 33 或已按同结构重绑的文件。模板需自行提取，原生 33 的资源键为 `7ADEF76E`，本地核对的 SHA-256 前缀为 `59d8cbcd1121`。工具按结构、更新程序和已知材质字段识别，不校验整个文件身份。

## 两种用法

从项目根运行。假定已有解压模板 `33.g1e`，第一个例子按自制 G1EM 中的顶点读取包围值，第二个例子手填一个平面网格的绝对值上限。所有输出都须使用新路径。

```powershell
$py = 'python'
$tool = 'tools/research/martial_assets.py'
& $py -B -I -X utf8 $tool emitter inspect 33.g1e
& $py -B -I -X utf8 $tool emitter bind 33.g1e edge.g1e --mesh mine.g1em --index 0
& $py -B -I -X utf8 $tool emitter bind 33.g1e glint.g1e --bounds 0.5 1 0 --index 1 --power 18 --color 0xFFFFFFFF
& $py -B -I -X utf8 $tool emitter inspect glint.g1e
```

优先用 `--mesh`。它会检查整份 G1EM 及所选序号。手填时按顶点存储单位取每轴 `max(abs(min), abs(max))`，不乘 100。手填只能查数值和序号范围，需另核网格是否存在。两种写法都只输出解压的 G1E。

```python
from nioh_assets import emitter, mesh

part = mesh.summary(model_bytes)
assert part["ok"]
result = emitter.bind(template_bytes, index=0, bounds=part["meshes"][0]["bounds"])
report = emitter.summary(result)
assert report["binding_required"] == 0x787ED9A2
```

**仍需配套主库。** 直接层写入 10530 材质状态，槽 0 要求私有 EC5647E9 对象十进制偏移 +300 的侧表引用为 `787ED9A2`。工具不写主库、不替换 G1EM、不注册实例、不修改动作挂点。返回的 `binding_required` 指示所需引用，无法确认主库已有该值。

## 如何读报告

| 项目 | 嵌套 25 | 原生 33 | 重绑 33 |
|---|---|---|---|
| 绘制层链 | 3 → 7 | 7 | 7 |
| 更新程序关键项 | (1,8) (2,0) | (1,9) (2,1) (4,27) | 同原生 33 |
| 视角位 0x400000 | 开 | 关 | 关 |
| 队列低 16 位 | 6 | 6 | 0 |
| 根位移 Z | 0 | 50 | 0 |
| 三轴尺寸 | 100 | 100 | 100 |

`parent_chain` 描述绘制层级，不含骨骼号。队列与 `packet_bit3` 分列，队列号本身无法证明减色混合。材质颜色按 AARRGGBB 填写，亮度编码 16 至 22，默认 17。重绑只写根位移、包围、网格序号和材质块，复读后返回。报告中的 `ok` 仅说明支持该结构，不能据此判定运行时亮度、跟随或可见性。

## 离线复核

```powershell
& $py -B -I -X utf8 tools/research/nioh_assets/emitter/tests.py -v
```

单元测试使用合成结构和相邻 mesh 示例，无需游戏文件。另用本地原生 33、D12 四个网格的实际包围值及编码 17、17、17、18 重建，四份 G1E 与成品逐字节相同。按序号 0 至 3 的 SHA-256 前缀为 `8b3ba4e5c447d996`、`2a6d0d5145731817`、`ec2ddfab751dfecb`、`998608c27d106495`。D11 四项均识别为嵌套 25。
