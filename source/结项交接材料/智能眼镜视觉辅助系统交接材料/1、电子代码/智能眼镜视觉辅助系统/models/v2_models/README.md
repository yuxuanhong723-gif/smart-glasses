# Grove Vision AI V2 可切换模型

两个模型都可在 V2 上部署，按需切换（见下方烧录方法）。

## 模型对比

| 文件 | 说明 | 类别 | 大小 | SHA-256 |
|------|------|------|------|---------|
| `official_person_detection_192_int8_vela.tflite` | Seeed 官方 Person Detection（单类） | 仅行人 | 1,683,536 B | `67621369CAE06A0B661D4491111B2B5EEC90FC4C397DA9230554B003038C1049` |
| `safewalk_b1_twoclass_192_int8_vela.tflite` | SafeWalk B1 二类模型（推荐，已部署） | 行人 + 车辆 | 1,074,432 B | `29A4D86731A20EEE2466F89677DE94F1319C8122A68BE41F735303BF24C47960` |

## B1 二类模型（当前部署）

- 训练：reviewed 数据集 + 202 官方模型伪框（B1），best epoch 184
- 精度（test 集）：mAP50 0.517，pedestrian AP50 **0.358**，vehicle AP50 **0.675**
- Vela：SRAM 255.81 KiB，Off-chip Flash 1012 KiB（U55-64）
- 实测：行人误报大幅改善（配合 XIAO 固件形状修正阈值 1.6）

## 官方单类模型（备选）

- Seeed 官方 Swift-YOLO Nano person 检测，单类
- 用于：需要"仅行人检测"稳定场景，或作为 B1 的回退

## 烧录切换方法

```powershell
# 烧录 B1（二类，推荐）
& 'C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe' `
  scripts\flash_grove_v2_model.py `
  --port COM11 `
  --model models\v2_models\safewalk_b1_twoclass_192_int8_vela.tflite `
  --address 0x400000

# 烧录官方（单类）
& 'C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe' `
  scripts\flash_grove_v2_model.py `
  --port COM11 `
  --model models\v2_models\official_person_detection_192_int8_vela.tflite `
  --address 0x400000
```

> 注意：烧录后需通过 `probe_grove_v2.py --configure-*` 配置 AT+INFO 元数据，V2 才能识别模型。
> 单类用 `--configure-official`，B1 二类用 `--configure-safewalk`（需更新脚本内 size/checksum 匹配当前文件）。
