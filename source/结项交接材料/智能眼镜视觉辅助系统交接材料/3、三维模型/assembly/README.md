# 智能眼镜装配体交付说明

推荐文件：`A10_Smart_Glasses_Full_Assembly_v04.SLDASM`

## v04 装配内容

- G20 镜框（右侧摄像头腔、眉骨走线结构）
- G11 左侧一体镜腿/视觉模块安装盒
- G13 右侧镜腿壳体专用副本
- G14 右侧独立扬声器盖板
- E02 OV5647 摄像头
- E04 Vision AI V2 + XIAO ESP32-C3 子装配体
- E05 SYN6288 语音模块
- E06 13 mm 扬声器

## 结构处理

- 原始零件未被覆盖。
- G13 源零件中含有一块悬开的盖板实体；v04 在 `components/G13_Right_Arm_HousingOnly_v04.SLDPRT` 副本中删除该重复实体，再插入独立盖板。
- G11 源零件只有一个合并实体，独立导出的左盖板不能在不修改源几何的情况下重复插入，因此 v04 沿用 G11 合并结构。
- 当前为固定布局装配，适合外观、空间和模块位置复核；镜腿尚未建立可转动铰链配合。

## 文件用途

- `A10_Smart_Glasses_Full_Assembly_v04.SLDASM`：SolidWorks 原生装配体。
- `A10_Smart_Glasses_Full_Assembly_v04.step`：用于 Fusion 360、其他 CAD 或中性格式交换。
- `components/`：装配所需的壳体专用副本。

v01–v03 为定位与结构排错过程文件，予以保留，最终使用请以 v04 为准。
