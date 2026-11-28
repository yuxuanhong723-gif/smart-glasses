# SolidWorks 执行摘要

- 零件族: `assembly`
- 执行模式: `solidworks_com_serial`
- 单位策略: plan uses mm; SolidWorks API receives meters via sw_connect.mm()

## 步骤

1. `close_same_name_documents` -> `sw_session.SolidWorksSession.close` [ready]
2. `copy_source_parts` -> `api_lookup_required` [needs_api_lookup]
3. `new_part` -> `sw_session.SolidWorksSession.new_part` [ready]
4. `base_enclosure` -> `api_lookup_required` [needs_api_lookup]
5. `pockets` -> `sw_part.sketch_rectangle or sketch_slot + extrude_cut` [ready]
6. `interface_openings` -> `api_lookup_required` [needs_api_lookup]
7. `save_export_review` -> `session.save + session.export + sw_review.run_review` [ready]
8. `new_assembly` -> `api_lookup_required` [needs_api_lookup]
9. `insert_reference_parts` -> `api_lookup_required` [needs_api_lookup]
10. `apply_reference_transforms` -> `api_lookup_required` [needs_api_lookup]
11. `insert_housings_and_electronics` -> `api_lookup_required` [needs_api_lookup]
12. `apply_layout_transforms` -> `api_lookup_required` [needs_api_lookup]
13. `interference_review` -> `api_lookup_required` [needs_api_lookup]
14. `save_export_review` -> `session.save + session.export + sw_review.run_review` [ready]

## 特征门禁

- `source_base_copies` (preserved_native_parts), required=True；降级：若源文件SaveAs失败，最终装配继续引用只读源文件，并在清单中保留路径
- `G01_camera_housing` (removable_enclosure), required=True；降级：保留相机包络和前向镜头开口，安装耳后续按实物补建
- `G02_left_main_pod` (removable_enclosure), required=True；降级：若抽壳失败，使用外壳实体和半透明占位区分，避免错误宣称存在可安装内腔
- `G03_right_voice_pod` (removable_enclosure), required=True；降级：保留E05包络及2 mm壁厚，音频孔方向待实物确认
- `G04_speaker_housing` (acoustic_enclosure), required=True；降级：保留Ø16×6 mm声腔包络，声学泄漏和网罩结构后续实测优化
- `smart_glasses_assembly` (assembly), required=True；降级：如果Mate自动化不稳定，使用参考装配体Transform2位姿和明确坐标生成固定布局装配体

## 停止条件

- SolidWorks preflight fails
- required base geometry feature returns None
- save/export output file missing or zero bytes
- review report marks previews blank
