# ESP32-S3 走廊风险提醒（学习型 ESP-IDF 工程）

> **分支说明（2026-07-28）：** 这是保留的ESP32-S3学习支线，不是当前已有硬件的直接烧录工程。现有Grove Vision AI V2 + XIAO ESP32-C3路线见[`../grove_ai_v2_corridor_assist/README.md`](../grove_ai_v2_corridor_assist/README.md)。

本工程的目的，是让你读懂设备端最重要的逻辑：**检测结果不等于报警；风险引擎负责决定是否提醒。**

当前工程默认使用 `MockDetector` 模拟模型结果，因此在还没有摄像头、ESP-DL 模型和开发板时也可以学习代码流。接入真实硬件时，只替换 `app_main.cpp` 中的 `read_detector()`：

```text
OV2640 取图 → ESP-DL / ESP-Detection 推理 → DetectionResult → RiskEngine → Buzzer
```

不要自行猜测 ESP-DL 的模型加载 API。真实部署时，应从 ESP-Detection 在导出 `.espdl` 时生成的 ESP-IDF 示例工程开始，把该工程中的相机和模型推理结果适配为 `DetectionResult`。

## 代码阅读顺序

1. [risk_engine.hpp](main/risk_engine.hpp)：输入/输出数据结构。
2. [risk_engine.cpp](main/risk_engine.cpp)：置信度、前方风险区、连续帧和 2 秒冷却。
3. [buzzer.cpp](main/buzzer.cpp)：不同风险等级如何变成 PWM 蜂鸣。
4. [app_main.cpp](main/app_main.cpp)：设备主循环如何串起全部模块。

## 状态

- 已实现：风险逻辑和蜂鸣器驱动骨架。
- 示例模式：模拟一段“障碍物进入中央、靠近、离开”的检测结果。
- 待实物接入：OV2640 引脚表、`esp32-camera` 初始化、ESP-Detection 导出的模型组件、模型输出到 `DetectionResult` 的解析。

## 后续构建命令（有 ESP-IDF 和开发板后）

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

在 `main/app_main.cpp` 填入实际蜂鸣器 GPIO 前，不要接入硬件运行。
