# Grove Vision AI V2走廊辅助固件支线

## 硬件目标

- Grove Vision AI Module V2 + OV5647-62：本地图像推理。
- XIAO ESP32-C3：读取检测结果并执行危险判断。
- SYN6288：中文语音提示。

## 数据流

```text
Vision AI V2检测结果
    → I²C 0x62
    → XIAO ESP32-C3解析目标框
    → 前方风险区/连续帧/冷却判断
    → UART发送SYN6288命令
    → 语音或降级提示音
```

## 建议bring-up顺序

1. 用SenseCraft AI给Vision AI V2烧录一个官方目标检测模型。
2. 用XIAO ESP32-C3和`Seeed_Arduino_SSCMA`示例读取框坐标和置信度。
3. 把现有ESP32-S3学习工程中的风险逻辑移植为与硬件无关的C++类。
4. 串口先打印高/中/低风险，不连接语音模块。
5. 单独测试SYN6288的UART通信和三条固定提示语。
6. 合并视觉结果、风险判断和语音输出。
7. 测量平均/P95延迟、丢帧、误报、功耗和温升。

## 初步引脚规划

| 功能 | XIAO引脚 | ESP32-C3 GPIO | 状态 |
|---|---|---:|---|
| Vision AI SDA | D4 | GPIO6 | 官方I²C |
| Vision AI SCL | D5 | GPIO7 | 官方I²C |
| SYN6288 RXD（由XIAO发送） | D6/TX | GPIO21 | 待核实逻辑电平 |
| SYN6288 TXD（可选状态返回） | D7/RX | GPIO20 | 待核实逻辑电平 |

## 安全注意

- SYN6288成品板的供电和UART逻辑电平必须以实物说明/测量为准。
- 语音模块、Vision AI和XIAO必须共地。
- 不确认功放输出类型前，不直接连接未知阻抗的扬声器。
- 初次通电使用限流电源或USB功率计监测。

旧的`firmware/corridor_assist`仍作为ESP32-S3与风险引擎学习工程保留，不删除。

