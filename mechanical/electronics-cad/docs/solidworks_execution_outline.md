# SolidWorks 执行摘要

- 零件族: `assembly`
- 执行模式: `solidworks_com_serial`
- 单位策略: plan uses mm; SolidWorks API receives meters via sw_connect.mm()

## 步骤

1. `close_same_name_documents` -> `sw_session.SolidWorksSession.close` [ready]
2. `new_part` -> `sw_session.SolidWorksSession.new_part` [ready]
3. `base_plate` -> `sw_part.sketch_rectangle + sw_part.extrude_boss` [ready]
4. `custom_properties` -> `model.Extension.CustomPropertyManager` [ready]
5. `save_export_review` -> `session.save + session.export + sw_review.run_review` [ready]

## 特征门禁

- `E01_Grove_Vision_AI_V2` (layout_reference_part), required=True；降级：若局部器件特征失败，保留已确认最大包络实体并在报告中标记
- `E02_OV5647_62` (layout_reference_part), required=True；降级：不猜测孔径孔距，只交付相机板、镜头和CSI接口识别特征
- `E03_XIAO_ESP32_C3` (layout_reference_part), required=True；降级：保留官方平面尺寸，厚度继续标记为工程假设
- `E04_STACK` (assembly), required=True；降级：若Mate不可用，按明确坐标插入并保留装配位置假设
- `E05_SYN6288` (layout_reference_part), required=True；降级：保留20×22 mm平面包络，接口凸出继续标记待测

## 停止条件

- SolidWorks preflight fails
- required base geometry feature returns None
- save/export output file missing or zero bytes
- review report marks previews blank
