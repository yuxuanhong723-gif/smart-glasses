# 美观、可编辑眼镜模型清单

整理日期：2026-07-28

## 先说明格式优先级

从“后续自己修改”的角度，推荐顺序是：

1. 原生参数化工程：Fusion 360 `.f3d`、FreeCAD `.FCStd`、Grasshopper `.gh`、OpenSCAD `.scad`
2. 通用实体：`.step` / `.stp`
3. 打印交换：`.3mf`
4. 三角网格：`.stl`

STL 适合切片打印，但不适合修改尺寸、圆角、镜片槽和电子舱。若同时存在 STEP/F3D/SCAD 与 STL，应保留前者作为设计母版，STL 只作为打印输出。

## A 级：最值得作为本项目母版

### 1. FRAME – Open Source Eyewear

- 网址：https://www.frameopensource.org/
- 格式：Grasshopper 参数化工程，可生成打印文件
- 造型评价：目前候选中外观完成度最高，接近商品化板材眼镜；模块化前框与镜腿，比例比常见 DIY 智能眼镜自然。
- 可编辑性：很高，可调镜片形状、框宽、鼻梁和镜腿。
- 软件：Rhino + Grasshopper。
- 许可：CC BY-NC 4.0，适合教学和非商业原型，商业用途需另行获得许可。
- 推荐用途：作为“外观母版”，再在镜腿内部增加 ESP32、摄像头排线和电池舱。

### 2. Glasses Frame – Fusion 360 项目

- 网址：https://www.printables.com/model/514438-glasses-frame
- 格式：页面作者说明同时提供 STL 和 Fusion 360 项目文件。
- 造型评价：干净、轻薄、日常化，比大多数 3D 打印眼镜更接近普通成品眼镜。
- 可编辑性：高。Fusion 工程比 STL 更适合修改镜片槽、鼻梁、铰链和镜腿截面。
- 推荐用途：最适合机械教师学习“从镜片照片/轮廓建立镜框”的完整 CAD 逻辑。
- 注意：下载前在页面确认具体模型许可；不要默认允许商业销售。

### 3. Glasses Frames with Detachable Arms

- 网址：https://www.printables.com/model/1503788-glasses-frames-with-detachable-arms
- 格式：STL；作者还说明提供公开 Onshape 文档。
- 造型评价：普通日用眼镜思路，镜腿可拆，比一体式打印更适合后期植入电子模块。
- 可编辑性：高，优先在 Onshape 原始文档中改，不建议直接修改 STL。
- 推荐用途：研究镜腿连接、拆装和快速更换电子镜腿。

## B 级：参数化基础好，适合深入学习

### 4. PrintableGlasses – 已下载到本地

- 本地目录：`PrintableGlasses-parametric/`
- 来源：https://github.com/mlaga97/PrintableGlasses
- 格式：
  - `Frames/Frame.scad`：前框参数化源文件；
  - `Frames/RightLensFrontView.dxf`：镜片正视轮廓；
  - `Frames/RightLensTopView.dxf`：镜片俯视曲率；
  - `Arms/GlassesArm.scad`：镜腿参数化源文件；
  - `Arms/*.dxf`：110–140 mm 镜腿轮廓；
  - `Frames/Frame.stl`、`Arms/*.stl`：可打印输出。
- 许可：MIT。
- 网格检查：前框和 5 种长度镜腿均为封闭水密网格，无开放边、无非流形边。
- 造型评价：原始示例偏工程化，但它最适合改造成自己的美观造型，因为镜片轮廓由 DXF 驱动。
- 推荐用途：学习“镜片轮廓 → 镜片槽 → 前框 → 鼻梁 → 铰链 → 镜腿”的参数逻辑。

### 5. Parametric Glasses with OpenSCAD and SVG

- 网址：https://www.thingiverse.com/thing:5976644
- 格式：OpenSCAD `.scad`、SVG 轮廓及 STL 输出。
- 造型评价：薄框、简洁，可通过 SVG 快速尝试圆框、Panto、方框、眉框等风格。
- 可编辑性：高，适合不会复杂曲面建模时用二维轮廓快速换造型。
- 注意：鼻托仍需要根据佩戴者调整。

## C 级：适合作为漂亮外观参考

### 6. Filip Dioszegi – 3D Print Eyewear

- 网址：https://www.filipdio.com/3D-print-eyewear.html
- 格式：免费 STL。
- 造型评价：提供多种镜片形状、尺寸和颜色效果，视觉效果比普通开源工程模型成熟。
- 可编辑性：低至中；STL 适合 Blender、Meshmixer 或 Fusion 网格工具，不适合作为精确参数化母版。
- 许可：页面说明仅限非商业用途。
- 推荐用途：挑选前框轮廓和颜色风格，再自己重建 STEP/Fusion 模型。

### 7. 3D CAD Browser – 普通眼镜实体模型

- 网址：https://www.3dcadbrowser.com/3d-model/glasses-31255
- 格式：STEP、IGES。
- 造型评价：普通商品眼镜外形，适合用作整体比例、曲率和装配空间参考。
- 可编辑性：中高；STEP 可在 SolidWorks、Fusion 360、Inventor 和 FreeCAD 中继续加特征。
- 限制：网站明确禁止重新分发源文件，因此未代替用户下载或复制到项目目录。
- 推荐用途：个人 CAD 学习和外形参考，使用前阅读网站授权条款。

### 8. Marathon OS – Glasses CAD

- 网址：https://marathon-os.com/library/glasses-highquality-cad-model-6816f52185630dbbc6601874
- 格式：STEP，网页标注文件名为 `23092021 glasses_01.stp`。
- 造型评价：高质量普通眼镜实体，适合空间布局和外观包络参考。
- 注意：未确认可再分发许可，下载前需阅读平台条款。

## 对智能眼镜项目最有价值的选择

如果目标是后续把 ESP32-S3、摄像头、电池和音频元件装入眼镜：

1. 用 FRAME 或 Fusion 360 Glasses Frame 决定好看的正面轮廓。
2. 用本地 PrintableGlasses 学习镜片槽、鼻梁和镜腿参数。
3. 用 Detachable Arms 的结构思路，把普通镜腿改成左右电子模块。
4. 不要直接把所有元件堆在同一侧；建议右镜腿放主板和摄像头排线，左镜腿放电池和音频，降低偏载。
5. 第一轮只做“普通眼镜外壳 + 空电子舱”，先验证佩戴、视野和重心，再放真实元件。

## 本地模型的主要可调参数

`PrintableGlasses-parametric/Frames/Frame.scad`：

- `lensWidth`、`lensHeight`：镜片宽高；
- `parameter_a`：镜框向外扩展量；
- `parameter_b`：镜片开口/包边相关余量；
- `parameter_g`：鼻梁相关尺寸；
- `parameter_i`：前框弯曲半径。

更换以下文件即可改变镜片造型：

- `RightLensFrontView.dxf`：正面轮廓；
- `RightLensTopView.dxf`：俯视曲率。

`PrintableGlasses-parametric/Arms/GlassesArm.scad` 通过导入镜腿 DXF 生成 7 mm 厚的镜腿。现成输出覆盖 110、115、120、130、140 mm 五种长度。

## 下一步建模建议

不要立即在 STL 上雕电子舱。先选定一个外观方向，然后建立自己的 STEP/Fusion/SolidWorks 母版，至少拆成：

- 前框；
- 左镜腿外壳；
- 左镜腿盖板；
- 右镜腿外壳；
- 右镜腿盖板；
- 铰链或转轴件；
- 摄像头装饰盖/固定座。

这样后续换主板、电池或摄像头时，只改镜腿内部，不必推翻整个眼镜造型。
