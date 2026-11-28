# 智能眼镜视觉辅助系统 — 完整接手文档

> 版本：最终版（2026-08-04）
> 本文档为项目交接的权威参考，涵盖环境配置、项目结构、模块功能、构建/烧录/测试方法、模型与数据详情。

---

## 1. 项目概述

**智能眼镜视觉辅助系统**：完全本地闭环的穿戴式障碍物检测与语音提醒设备。

```
摄像头(OV5647) → Grove Vision AI V2 (推理) → UART → XIAO ESP32-S3 (业务逻辑) → SYN6288 语音 + 蜂鸣器
```

- **Grove Vision AI V2**（Seeed，含 HX6538/Ethos-U55-64 NPU）：负责摄像头采集、模型推理、NMS，输出检测结果
- **XIAO ESP32-S3**：接收检测结果，判断距离/方向/风险，驱动语音与蜂鸣器
- 三类检测目标：`0=pedestrian`(行人)、`1=vehicle`(车辆)

**关键结论**：当前已部署 **B1 二类模型**（行人+车辆）到 V2，行人误报问题经数据增强 + 固件形状修正后大幅改善。

---

## 2. 环境配置

### 2.1 ESP-IDF 环境（XIAO 固件构建）

| 项              | 值                                                                                 |
| --------------- | ---------------------------------------------------------------------------------- |
| ESP-IDF 版本    | **v5.4.4**                                                                         |
| IDF 安装目录    | `D:\ESP-IDF\.espressif\v5.4.4\esp-idf`                                             |
| IDF 工具目录    | `D:\DevTools\.espressif`                                                           |
| IDF Python 环境 | `D:\DevTools\.espressif\python_env\idf5.4_py3.13_env\Scripts\python.exe`           |
| cmake           | `D:\DevTools\.espressif\tools\cmake\3.30.2\bin`（实际存在）                        |
| ninja           | `D:\DevTools\.espressif\tools\ninja\1.12.1`（实际存在，构建实际用 MinGW 的 ninja） |
| MinGW           | `C:\mingw64`（g++ 15.2.0，主机测试用）                                             |
| 芯片            | ESP32-S3（8MB Flash，Octal PSRAM 64Mbit）                                          |
| ESP_ROM_ELF_DIR | `D:\ESP-IDF\.espressif\v5.4.4\esp-idf\components\esp_rom\elf`                      |

> ⚠️ **注意**：`build.bat` 中 PATH 指向的 `cmake/4.2.20251105` 和 `ninja/1.14.3` **目录不存在**（实际是 3.30.2/1.12.1）。实际构建依赖 MinGW 的 ninja（`C:\mingw64\bin\ninja.exe`），cmake 由 IDF 工具链找到。构建命令中的 `--no-ccache` 和 `CCACHE_DISABLE=1` 用于规避 MinGW 无法处理中文路径的问题。

**关键约束**：

- MinGW/ccache **无法处理中文路径** → 构建产物必须输出到 ASCII 路径 `D:\esp_build\`
- ccache 必须禁用：`CCACHE_DISABLE=1`

### 2.2 Python 环境（本地工具脚本）

| 项            | 值                                                                                                                                   |
| ------------- | ------------------------------------------------------------------------------------------------------------------------------------ |
| Python 解释器 | `C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe`（Python 3.13）                                                       |
| 依赖          | `paramiko 5.0.0`（SSH）、`pyserial 3.5`（串口）                                                                                      |
| 用途          | 云端 SSH 工具（`tools/remote_dataset_status.py`）、V2 烧录（`scripts/flash_grove_v2_model.py`）、探测（`scripts/probe_grove_v2.py`） |

> ⚠️ 旧 `python` 命令指向 Python 3.8（无 paramiko）。请用绝对路径 `C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe` 或 `py` 启动器（若可用）。

### 2.3 训练 conda 环境（云端训练用）

| 项         | 值                                                        |
| ---------- | --------------------------------------------------------- |
| conda 环境 | `C:\Users\o\miniconda3\envs\esp-detection`（Python 3.10） |
| PyTorch    | 2.3.0 + CUDA 12.1                                         |
| 用途       | 本地训练环境（云端有独立 miniconda，见 §7）               |

---

## 3. 项目结构（各文件夹功能）

```
d:\工作文件\智能眼镜视觉辅助系统\
├── .worktrees\grove-vision-v2\     # Grove V2 固件 worktree（当前工作分支）
│   ├── firmware\                    #   XIAO ESP32-S3 固件源码（主交付）
│   │   ├── main\                    #     固件主模块（35 .cpp/.hpp + wifi_ap_service.c，见 §4）
│   │   ├── tests\                   #     测试（12 native C++ + test_project_config.py + 7 PowerShell）
│   │   ├── CMakeLists.txt           #     顶层 CMake
│   │   ├── partitions.csv           #     分区表（factory 6MB + storage ~1.9MB）
│   │   ├── sdkconfig.defaults       #     默认配置（esp32s3, 8MB, Octal PSRAM, USB JTAG）
│   │   ├── build.bat / flash.bat    #     构建/烧录脚本
│   │   └── monitor.ps1              #     串口监视器
│   ├── training\swiftyolo_5class\   #   训练运行脚本（run_training.py、resume_training.ps1 等）
│   ├── tests\                       #   训练工具测试（Python + PowerShell）
│   └── CLAUDE.md                    #   worktree 内工作指南
├── data\                            # B1 训练数据集
│   └── pedestrian_vehicle_2class_safewalk_clean_v2_reviewed\  # reviewed 数据集
│       ├── train\                   #   训练集（7126 图 / 19067 标注）
│       ├── valid\                   #   验证集（238 图，与基线 hash 一致）
│       ├── test\                    #   测试集（358 图，与基线 hash 一致）
│       └── summary.json             #   数据统计
├── models\v2_models\                # 可切换模型（见 §5）
│   ├── official_person_detection_192_int8_vela.tflite  # 官方单类行人模型
│   ├── safewalk_b1_twoclass_192_int8_vela.tflite       # B1 二类模型（已部署）
│   └── README.md                    #   模型切换说明
├── training\swiftyolo_5class\       # 训练/数据工具（见 §6）
│   ├── build_v2_reviewed.py         #   reviewed 数据集构建
│   ├── audit_openimages_person_v2.py#   Open Images 审计
│   ├── build_openimages_person_v2.py#   Open Images 行人增强构建
│   ├── classwise_eval.py            #   逐类 AP50 评估
│   ├── upload_and_launch_safewalk.py#   训练上传启动
│   └── configs\swift_yolo\          #   Swift-YOLO 训练配置（11 个）
├── scripts\                         # 工具脚本
│   ├── flash_grove_v2_model.py      #   V2 模型烧录（XMODEM）
│   └── probe_grove_v2.py            #   V2 状态探测
├── tests\                           # 根目录 Python 测试
├── tools\                           # 云端工具
│   └── remote_dataset_status.py     #   SSH 查询远端数据集状态
├── .training_artifacts\             # 模型权重/量化/Vela/评估产物（见 §5.3）
├── CLAUDE.md                        # Claude Code 工作指南（含最终状态）
└── HANDOFF.md                       # 本文档
```

---

## 4. 固件模块（`.worktrees/grove-vision-v2/firmware/main/`）

### 4.1 模块职责

| 模块           | 文件                                            | 职责                                                                                        |
| -------------- | ----------------------------------------------- | ------------------------------------------------------------------------------------------- |
| **入口/装配**  | `main.cpp`                                      | `app_main`：初始化硬件、V2 服务、WiFi AP、状态网页；启动视觉轮询任务（250ms）和提示输出任务 |
| **共享类型**   | `vision_types.hpp`                              | VisionDetection/Result/Health 等全系统类型（结果契约唯一权威来源）                          |
| **协议解析**   | `vision_v2_protocol.cpp/.hpp`                   | 解析 V2 的 SSCMA INVOKE JSON 事件（手写扫描器，不依赖完整 JSON 库）                         |
| **结果缓存**   | `vision_result_cache.cpp/.hpp`                  | 线程安全检测结果缓存（单写多读）                                                            |
| **视觉服务**   | `vision_ai_v2_service.cpp/.hpp`                 | 后台轮询 V2，握手两帧协议（type=0 确认 → type=1 事件）                                      |
| **传输抽象**   | `vision_v2_transport.hpp`                       | 传输层抽象接口（begin/request_invoke/read_event）                                           |
| **UART 传输**  | `vision_v2_uart_transport.cpp/.hpp`             | **实际使用的传输**（GPIO43/44 @ 921600）                                                    |
| **I2C 传输**   | `vision_v2_i2c_transport.cpp/.hpp`              | 骨架（受 CONFIG_V2_HARDWARE_VERIFIED 门控，当前未用）                                       |
| **回放传输**   | `vision_v2_replay_transport.cpp/.hpp`           | 测试回放用（离线场景）                                                                      |
| **无硬件后端** | `vision_v2_unverified_transport.hpp`            | 无硬件时的默认失败后端                                                                      |
| **风险引擎**   | `risk_engine.cpp/.hpp`                          | 检测结果 → 风险事件（置信度/类别/方向/过期/冷却/形状修正）                                  |
| **接近估计**   | `relative_proximity.cpp/.hpp`                   | 类别专属阈值估算接近度                                                                      |
| **风险类型**   | `risk_types.hpp`                                | RiskLevel/RiskDirection/RiskEvent 类型                                                      |
| **提示管理**   | `alert_manager.cpp/.hpp`                        | 优先级/节流/去重 → AlertOutput                                                              |
| **提示类型**   | `alert_types.hpp`                               | AlertPriority/AlertVoicePrompt                                                              |
| **语音驱动**   | `syn6288_voice.cpp/.hpp` + `syn6288_packet.hpp` | SYN6288 语音播报（UART1 GPIO2 @ 9600）                                                      |
| **蜂鸣器**     | `buzzer_output.cpp/.hpp`                        | 蜂鸣器驱动（异步任务）                                                                      |
| **硬件调度**   | `alert_hardware_dispatcher.cpp/.hpp`            | 异步输出队列（语音+蜂鸣）                                                                   |
| **外设接口**   | `voice_buzzer_interface.hpp`                    | 语音/蜂鸣抽象接口                                                                           |
| **状态网页**   | `status_web_service.cpp/.hpp`                   | 只读 HTTP 状态页（/health /api/status），**禁止触发推理**                                   |
| **诊断**       | `diagnostics.hpp`                               | 诊断快照（两任务生产，网页消费）                                                            |
| **WiFi AP**    | `wifi_ap_service.c/.h`                          | Wi-Fi AP 热点（SSID: SmartGlasses-CAM / 12345678）                                          |

### 4.2 数据流

```
V2 SSCMA INVOKE event
  → VisionV2UartTransport::read_event
  → parse_v2_invoke_event()（vision_v2_protocol）
  → VisionResultCache::publish()（线程安全缓存，非法框丢弃）
  → RiskEngine::evaluate()（置信度/形状/接近度/方向/过期/冷却）
  → AlertManager::dispatch()（优先级/节流/去重）
  → AlertOutput（语音+蜂鸣器）
  → HTTP /api/status（只读）
```

### 4.3 启动顺序（不可变）

```
log_hardware → v2_service.init()（非致命）→ wifi_ap → status_web → xTaskCreate(vision_poll_task, 250ms)
```

### 4.4 关键参数（risk_engine.hpp）

| 参数                             | 默认值   | 说明                                                  |
| -------------------------------- | -------- | ----------------------------------------------------- |
| `confidence_threshold`           | **0.40** | 低于此置信度忽略（原 0.50，降阈值提升行人召回）       |
| `result_expiry_ms`               | 2000     | 帧龄超此值忽略                                        |
| `cooldown_ms`                    | 3000     | 同类别+方向最小播报间隔                               |
| `shape_tall_as_pedestrian_ratio` | **1.6**  | h/w 超过此值且判车辆 → 按行人（细长框修正，实测最优） |
| `shape_fix_max_confidence`       | 0.85     | 仅对低于此置信度做形状修正                            |

**类别专属接近度阈值**（relative_proximity.hpp）：

- pedestrian：near 0.44 / immediate 0.72
- vehicle：near 0.38 / immediate 0.66

### 4.5 提示管理参数（alert_manager.hpp）

- 语音最小间隔：**2500ms**；蜂鸣：**1000ms**
- 相同消息去重窗口：**3000ms**
- warning/critical → 语音+蜂鸣；info → 仅语音

### 4.6 分区表（partitions.csv）

```
nvs (0x9000), phy_init (0xf000), factory (0x10000, 6MB), storage (0x610000, ~1.9MB)
```

---

## 5. 模型与部署

### 5.1 可切换模型（`models/v2_models/`）

| 模型                  | 文件                                             | 大小      | SHA-256                                                            | 类别      |
| --------------------- | ------------------------------------------------ | --------- | ------------------------------------------------------------------ | --------- |
| **B1 二类（已部署）** | `safewalk_b1_twoclass_192_int8_vela.tflite`      | 1,074,432 | `29A4D86731A20EEE2466F89677DE94F1319C8122A68BE41F735303BF24C47960` | 行人+车辆 |
| **官方单类**          | `official_person_detection_192_int8_vela.tflite` | 1,683,536 | `67621369CAE06A0B661D4491111B2B5EEC90FC4C397DA9230554B003038C1049` | 仅行人    |

### 5.2 模型精度（test 集，逐类 AP50）

| 模型               | mAP50     | pedestrian AP50 | vehicle AP50 | 部署          |
| ------------------ | --------- | --------------- | ------------ | ------------- |
| 基线（epoch189）   | 0.497     | 0.279           | 0.662        | 已部署过      |
| Tiny（epoch176）   | 0.515     | 0.356           | 0.673        | Vela 可部署   |
| **B1（epoch184）** | **0.517** | **0.358**       | **0.675**    | **已部署 V2** |

### 5.3 训练/量化产物（`.training_artifacts/`）

| 目录                                                   | 内容                                    |
| ------------------------------------------------------ | --------------------------------------- |
| `reviewed_twoclass_b1/`                                | B1：权重/INT8/Vela/ONNX/评估/训练配置   |
| `reviewed_twoclass_tiny/`                              | Tiny：权重/INT8/Vela/ONNX/评估/训练配置 |
| `remote_completed_runs/safewalk_clean_twoclass_final/` | 基线二类权重（epoch189）                |
| `safewalk_clean_twoclass_v2_deployment/`               | 基线量化/Vela/评估产物                  |
| `safewalk_openimages_v2_audit/`                        | Open Images 污染图 CSV + 审图记录       |
| `pretrained_grove_v2_5class_epoch75.pth`               | 5class 预训练权重（训练初始化用）       |

### 5.4 烧录方法

```powershell
# 烧录 B1 模型到 V2（COM11）
& 'C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe' `
  scripts\flash_grove_v2_model.py --port COM11 `
  --model models\v2_models\safewalk_b1_twoclass_192_int8_vela.tflite `
  --address 0x400000

# 探测 V2 状态 + 配置 AT+INFO
& 'C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe' `
  scripts\probe_grove_v2.py --port COM11 --configure-safewalk
```

> ⚠️ 烧录后必须通过 `AT+INFO` 配置模型元数据（probe 的 `--configure-*` 参数），V2 才能识别模型。B1 二类用 `--configure-safewalk`，官方单类用 `--configure-official`。

---

## 6. 训练工具（`training/swiftyolo_5class/`）

| 脚本                            | 功能                               | 运行环境    |
| ------------------------------- | ---------------------------------- | ----------- |
| `build_v2_reviewed.py`          | 构建 reviewed 数据集（剔除污染图） | 云端        |
| `audit_openimages_person_v2.py` | Open Images 数据集审计（生成拼图） | 云端        |
| `build_openimages_person_v2.py` | Open Images 行人增强构建           | 云端        |
| `classwise_eval.py`             | 逐类 AP50/AP50-95 评估             | 云端        |
| `upload_and_launch_safewalk.py` | 训练数据上传 + 远程启动训练        | 本地（SSH） |
| `configs/swift_yolo/`           | Swift-YOLO 训练配置（11 个变体）   | —           |

---

## 7. 云端服务器

| 项       | 值                                    |
| -------- | ------------------------------------- |
| 主机     | `connect.bjb1.seetacloud.com`         |
| SSH 端口 | 25976（旧 48445）                     |
| 用户     | root                                  |
| Python   | `/root/miniconda3/bin/python`（3.12） |
| 训练目录 | `/root/autodl-tmp/`                   |

**云端关键数据集/模型**（本地已拉取，云端可作备份）：

- `pedestrian_vehicle_2class_safewalk_clean_v2_reviewed` — B1 训练数据集
- `grove_v2_2class_safewalk_clean_v2_reviewed_b1` — B1 训练 workdir

> ⚠️ 2026-08-04 检查时云端不可达（实例可能已停机）。密码不写入文档，由持有者自行申请。

---

## 8. 构建/烧录/测试命令

### 8.1 ESP-IDF 构建（XIAO 固件）

```powershell
# 复制源码到 ASCII 路径（规避中文路径）
Copy-Item -Recurse -Force `
  "d:/工作文件/智能眼镜视觉辅助系统/.worktrees/grove-vision-v2/firmware" `
  "d:/esp_build/grove_v2_src"

$env:IDF_PATH = "D:\ESP-IDF\.espressif\v5.4.4\esp-idf"
$env:IDF_TOOLS_PATH = "D:\DevTools\.espressif"
$env:CCACHE_DISABLE = "1"
$env:ESP_ROM_ELF_DIR = "D:\ESP-IDF\.espressif\v5.4.4\esp-idf\components\esp_rom\elf"

& 'D:\DevTools\.espressif\python_env\idf5.4_py3.13_env\Scripts\python.exe' `
  'D:\ESP-IDF\.espressif\v5.4.4\esp-idf\tools\idf.py' `
  -C 'D:\esp_build\grove_v2_src' -B 'D:\esp_build\grove-v2' --no-ccache build
```

### 8.2 烧录固件到 XIAO（COM19）

```powershell
# XIAO 进下载模式：按住 BOOT → 短按 RESET → 松开 BOOT
& 'D:\DevTools\.espressif\python_env\idf5.4_py3.13_env\Scripts\python.exe' `
  'D:\ESP-IDF\.espressif\v5.4.4\esp-idf\tools\idf.py' `
  -C 'D:\esp_build\grove_v2_src' -B 'D:\esp_build\grove-v2' -p COM19 flash
```

### 8.3 测试清单

**主机端 C++ 测试**（12 个 native 套件，`firmware/tests/native/`）：

- `test_risk_engine` / `test_relative_proximity` / `test_alert_manager`
- `test_vision_result_cache` / `test_vision_v2_protocol` / `test_vision_ai_v2_service`
- `test_v2_replay_e2e` / `test_v2_replay_full_pipeline` / `test_v2_protocol_edge_cases`
- `test_v2_i2c_transport_mock` / `test_alert_hardware_dispatcher` / `test_syn6288_packet`

```powershells
$src = "d:/工作文件/智能眼镜视觉辅助系统/.worktrees/grove-vision-v2"
$out = "d:/esp_build/native_tests"
$inc = @("-I$src/firmware/main")
$opt = @('-std=c++17', '-Wall', '-Wextra', '-Werror')
# 示例：risk_engine + relative_proximity
& 'C:\mingw64\bin\g++.exe' $opt $inc "$src/firmware/tests/native/test_risk_engine.cpp" "$src/firmware/main/risk_engine.cpp" "$src/firmware/main/relative_proximity.cpp" -o "$out/test_risk_engine.exe"
& "$out/test_risk_engine.exe"
```

**固件 Python 测试**：`firmware/tests/test_project_config.py`（pytest）
**固件 PowerShell 测试**：`firmware/tests/*.ps1`（7 个：构建过滤、协议配置、语音包、UART 配置等）
**根目录 Python 测试**：`tests/test_build_openimages_person_v2.py`
**worktree 训练工具测试**：`.worktrees/grove-vision-v2/tests/*.py|*.ps1`

---

## 9. 已知问题与注意事项

1. **V2 固件仅支持单类 6 通道输出** — 二类模型 7 通道可能空框/类别错位，用框形状修正缓解（`shape_tall_as_pedestrian_ratio=1.6`）
2. **MinGW 中文路径** — 构建产物必须 ASCII 路径（`d:\esp_build\`）
3. **build.bat 工具链版本失效** — PATH 指向的 cmake 4.2/ninja 1.14.3 不存在，实际用 3.30.2/1.12.1 + MinGW ninja
4. **云端实例按需计费** — 可能停机，重连需确认端口
5. ~~`.git` 5.8G~~ — 已于 2026-08-04 清理瘦身至 16M（大文件 blob 已移除，fsck 通过，分支/历史完整）

---

## 10. 接手后第一步

```powershell
# 1. 确认硬件连接（V2=COM11, XIAO=COM19）
& 'C:\Users\o\AppData\Local\Programs\Python\Python313\python.exe' scripts\probe_grove_v2.py --port COM11

# 2. 烧录 XIAO 固件（含形状修正）
# 见 §8.2

# 3. 验证模型
# V2 上是 B1 二类模型，probe 确认 is_ready + INVOKE code=0
```
