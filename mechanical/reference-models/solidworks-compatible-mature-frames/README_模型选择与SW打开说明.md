# SolidWorks 可用眼镜模型说明

## 已验证结果

`models_ready_for_solidworks` 中的 8 个文件均已检查：

- 文件扩展名为 `.stp` 或 `.step`
- 文件头为 `ISO-10303-21;`
- 属于标准 STEP 实体/装配交换文件，可由 SolidWorks 直接打开
- 来源项目采用 MIT License，许可原文已放在模型文件夹中

> 注意：STEP 可以在 SolidWorks 中作为实体或装配几何继续修改，但不会保留原作者在其他 CAD 软件中的草图、尺寸和特征历史。需要参数化时，建议以模型作为“空间骨架”，再用自己的基准面、草图和特征重建关键零件。

## 推荐先看的模型

### 1. `01_OSSG_v0p3_full_frame.stp`

最适合研究一整副智能眼镜的总体外形和分件关系。先用它观察前框、镜腿、电子结构空间与佩戴外形之间的关系。

### 2. `03_Zenni125221_base_glasses.stp`

普通成熟眼镜基型。适合当作人体工学和外观比例参考，再在镜腿外侧增加摄像头、主板、电池和声音模块的安装空间。

### 3. `06_OSSG_v1_hardware_electronics_assembly.step`

最适合研究“元器件如何集成到眼镜上”。它包含硬件/电子结构组合，建议与普通眼镜基型同时打开，比较器件占用空间和镜腿增厚位置。

## 其余文件用途

| 文件 | 用途 |
|---|---|
| `02_OSSG_v0p2_full_frame.stp` | 对比上一代方案，学习结构迭代 |
| `04_Zenni125221_hinges_v2.stp` | 研究铰链区域和镜腿连接 |
| `05_Zenni_onepiece_larger_arms.stp` | 研究加宽镜腿如何容纳电子器件 |
| `07_ear_battery_to_scale.step` | 电池尺寸与耳后/镜腿尾部布置参考 |
| `08_lens_reference.stp` | 镜片边界、镜圈槽和装配间隙参考 |

## 在 SolidWorks 中打开

1. 启动 SolidWorks。
2. 选择“文件 → 打开”。
3. 文件类型选择 `STEP AP203/214/242 (*.step; *.stp)`。
4. 首次建议打开 `01_OSSG_v0p3_full_frame.stp`。
5. 如果弹出 3D Interconnect 选项：
   - 只观察和装配：保留 3D Interconnect。
   - 准备直接修改：打开后右键导入特征，选择“断开链接”或“溶解特征”，再运行“导入诊断”。
6. 执行“工具 → 评估 → 导入诊断”，修复有问题的面或缝隙。
7. 另存为 `.SLDPRT` 或 `.SLDASM`，不要覆盖原始 STEP。

## 建议的学习顺序

1. 用 `03` 测量镜框宽度、镜片尺寸、鼻梁、桩头和镜腿长度。
2. 用 `04` 单独研究铰链连接。
3. 用 `05` 观察镜腿为容纳电子元件而增厚后的变化。
4. 用 `06` 测量电子结构包络。
5. 最后以 `01` 为总装参考，在 SolidWorks 中重建自己的参数化镜架。

## 来源

- 项目：Open Source Smart Glasses
- 仓库：https://github.com/Mentra-Community/OpenSourceSmartGlasses
- 许可：MIT License
- 本地保留的完整源码压缩包：`OpenSourceSmartGlasses.zip`

这些模型适合学习、方案设计和样机验证。用于实际佩戴或制造前，还需要自行校核人体尺寸、镜片装配、公差、铰链寿命、材料强度、皮肤接触安全和重心。
