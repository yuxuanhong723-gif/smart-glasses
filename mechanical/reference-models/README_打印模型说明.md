# 智能眼镜三维模型抓取与打印检查

检查日期：2026-07-27

## 结论

已抓取两套公开项目中的模型文件，但经过网格检查后，不能把所有文件都称为“可直接打印”。

### 已通过基础网格检查

目录：`Gemini-Sight/verified-print-ready/`

| 文件 | 外形包围尺寸（按 STL 的 mm 单位解释） | 网格结论 |
|---|---:|---|
| `Left.stl` | 162.4451 × 63.0 × 16.0 mm | 封闭、水密；无开放边和非流形边 |
| `Right.stl` | 152.4451 × 93.0 × 16.0 mm | 封闭、水密；无开放边和非流形边 |

“通过基础检查”表示文件可以直接导入切片软件并生成切片；它不代表已经验证了佩戴尺寸、装配间隙、强度或与现有元器件完全适配。

### 可导入切片软件，但建议先修复

目录：`Gemini-Sight/reference-needs-repair/`

| 文件 | 问题 |
|---|---|
| `Main_Frame.stl` | 无开放边，但存在 8 条非流形边 |
| `Glasses.stl` | 无开放边，但存在 8 条非流形边；这是整套展开/总装模型，不适合直接作为单个打印件 |

这两个文件适合观察结构和装配关系。若要打印，应先使用 OrcaSlicer、Bambu Studio、PrusaSlicer、Microsoft 3D Builder、Meshmixer 或 Netfabb 的网格修复功能，再重新检查。

### ModelScope 原始模型

目录：`AIGlasses_for_navigation/`

原始文件 `3dmodel_original.obj` 已完整保存。它包含 11 个几何体、约 50.3 万个顶点和 89.0 万个三角面，整体包围尺寸约为 478.7793 × 47.1923 × 216.7150 个 OBJ 单位。

检查结果：

- 11 个几何体均不水密；
- 多个零件包含大量开放边；
- 最大几何体还有 1,204 条非流形边；
- OBJ 引用了缺失的 `3dmodel.mtl`；
- OBJ 本身不保存明确单位。

因此该文件是机械外形参考，不应直接送入打印机。详细数据见 `AIGlasses_for_navigation/mesh_inspection.json`。

## 来源与许可

### Gemini Sight

- 项目：https://github.com/alexsteinerr/gemini-sight
- 模型目录：https://github.com/alexsteinerr/gemini-sight/tree/main/models
- 项目说明明确将这些文件称为可打印 STL。
- 许可：Apache License 2.0，副本见 `Gemini-Sight/LICENSE_Apache-2.0.txt`。
- 适配硬件：XIAO ESP32S3 Sense、扬声器、MAX98357A 和锂电池。

### AIGlasses for Navigation

- 模型：https://www.modelscope.cn/models/archifancy/AIGlasses_for_navigation/files
- 原文件名：`3dmodel.obj`
- 文件页面称其为“3D 打印外壳模型”，但实际网格检查未通过直接打印条件。

## 第一次切片建议

1. 先分别导入 `Left.stl` 和 `Right.stl`，不要直接使用 `Glasses.stl` 总装文件。
2. 单位选择毫米，导入后核对最大宽度约为 152–162 mm；不要让切片软件自动缩放。
3. 首次样件可用 PLA：0.4 mm 喷嘴、0.20 mm 层高、3 道壁、15%–20% 填充。
4. 正式佩戴样件优先考虑 PETG；镜腿细长区域可增加到 4 道壁。
5. 在切片预览中检查薄壁、悬空和支撑接触面。长镜腿建议加 5–8 mm brim 防翘边。
6. 在购买元器件前测量模型舱体，不要仅凭项目 BOM 判断能装入。不同批次的电池、扬声器和开发板外形可能不同。
7. 原型属于学习和机械集成参考，不可作为视障人士安全辅助设备的最终验证件。

## 校验工具

检查脚本位于 `../../scripts/inspect_obj.py`。它会统计顶点、三角面、包围尺寸、开放边、非流形边、水密性和体积，并输出 JSON 报告。

