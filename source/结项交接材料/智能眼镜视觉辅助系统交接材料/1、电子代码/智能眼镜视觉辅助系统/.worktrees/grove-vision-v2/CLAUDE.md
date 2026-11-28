# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

> **规则：每次写代码后必须同步更新本文件**，保持进度状态、已知问题和 workaround 信息准确。这是强制性规则，不是建议。

## Git 工作流约定

- **分支命名**：`feature/<描述>` 或 `fix/<描述>`
- **提交风格**：中文 commit message，首行 `<scope>: <描述>`（如 `feat(V2-T1): 建立 V2 结果契约与协议解析`）
- **当前分支**：`grove-vision-v2`（Grove Vision AI V2 固件迁移）
- **禁止**在 `main` 上直接开发，始终从 main 切出功能分支
- 已完成的功能分支合并后**不删除**

---

## 项目概要

智能眼镜视觉辅助系统 — **XIAO ESP32-S3 业务主控 + Grove Vision AI V2 (OV5647) 视觉协处理器**。

**架构：** Grove Vision AI V2 负责采集、推理和 NMS；XIAO 仅接收检测结果，维护缓存、状态网页以及后续风险提示和语音。HTTP 请求只能读缓存，视觉轮询在 FreeRTOS 后台任务中运行。

**当前阶段：** 固件重构完成，等待 V2 硬件到货后执行硬件适配（Task 5）。

---

## 迁移进度

| 阶段 | 内容 | 状态 | 提交 |
|------|------|:----:|------|
| V2-T1 | 结果契约与协议解析 | ✅ 完成 | `0ef8337` |
| V2-T2 | 后台视觉服务与无硬件降级 | ✅ 完成 | `b5d0f14` |
| V2-T3 | 只读状态网页 | ✅ 完成 | `cb5ad8b` |
| V2-T4 | 替换入口与 CMake | ✅ 完成 | `f4db1fe` / `85a2a26` |
| S4 | 风险引擎 risk_engine | ✅ 完成 | `adc990e` |
| S5 | 提示输出抽象层 + 回放测试 | ✅ 完成 | `876072f` |
| V2-PKG | 构建脚本 + GPIO 绑定 | ✅ 完成 | *本期* |
| V2-PKG | 硬件到货检查清单 | ✅ 完成 | *本期* |
| V2-PKG | 通信采集与回放机制 | ✅ 完成 | *本期* |
| V2-PKG | 模型部署资产清单 | ✅ 完成 | *本期* |
| V2-PKG | 到货后验收顺序 | ✅ 完成 | *本期* |
| V2-MDL | V2 模型部署链路研究 + 旧架构清除 | ✅ 完成 | *本期* |
| T5 | 硬件适配（I2C/UART 实机通信） | 🔄 等待 V2 到货 | — |
| T6 | 模型部署到 V2（TFLite 转换 + SenseCraft） | 🔄 等待 V2 到货 | — |

---

## 架构概述

### 模块职责

| 模块 | 职责 | 接口 |
|------|------|------|
| `vision_types.hpp` | Detection/Result/Health/Perf 类型 | 全系统共享 |
| `vision_v2_protocol` | SSCMA INVOKE JSON 解析 | `parse_v2_invoke_event()` |
| `vision_result_cache` | 线程安全检测结果缓存 | `publish()` / `latest()` |
| `vision_v2_transport.hpp` | 传输层抽象接口 | `begin()` / `request_invoke()` / `read_event()` |
| `vision_ai_v2_service` | 后台视觉服务 | `init()` / `poll_once()` / `health()` / `latest_result()` |
| `vision_v2_unverified_transport.hpp` | 无硬件默认后端 | 三操作均返回失败 |
| `risk_types.hpp` / `risk_engine` | 风险引擎 | `evaluate(VisionResult) → RiskEvent` |
| `alert_types.hpp` / `alert_manager` | 提示管理器 | `dispatch(RiskEvent) → AlertEvent → AlertOutput` |
| `status_web_service` | 只读状态网页 (port 80) | `/` `/health` `/api/status` `/favicon.ico` |
| `wifi_ap_service` | Wi-Fi AP 热点 | 不变（SmartGlasses-CAM / 12345678） |
| `main.cpp` | 启动入口 + 后台轮询任务 | `vision_poll_task` (250ms) |

### 启动顺序（不可变）

```
log_hardware → v2_service.init()(非致命) → wifi_ap → status_web → xTaskCreate(vision_poll_task, 250ms)
```

### 完整数据流（含风险与提示）

```
V2 SSCMA INVOKE event
  → VisionV2Transport::read_event (待硬件实现)
  → parse_v2_invoke_event()
  → VisionResultCache::publish() (整帧替换，非法框丢弃)
  → RiskEngine::evaluate() (置信度/面积/方向/过期/冷却)
  → AlertManager::dispatch() (优先级/节流/去重)
  → AlertOutput (语音+蜂鸣器，待硬件绑定)
  → HTTP /api/status 只读缓存
```

### 风险引擎规则

- 置信度 < 0.50 → 忽略；帧龄 > 2000ms → 过期
- 框面积 > 4000px² → "近距风险估计" (warning)；< 1000px² → info
- 水平方向分区：0-33% 左 / 33-66% 中 / 66-100% 右
- 车辆优先级 > 行人 > 障碍物（同等面积下）
- 同一类别+方向 3000ms 冷却期内不重复播报

### 提示管理器规则

- 语音最小间隔 2500ms / 蜂鸣 1000ms
- 相同消息文本 3000ms 窗口内去重
- warning/critical → 语音+蜂鸣；info → 仅语音
- critical → 3 次蜂鸣；warning → 1 次

### 约束

- **类别固定：** 0=pedestrian, 1=vehicle, 2=obstacle
- **坐标固定：** x,y,w,h
- **HTTP 禁止触发推理：** 所有路由只能读缓存
- **不含旧路由：** 无 /capture、/detect、/stream、MJPEG
- **不依赖：** esp32-camera、esp-dl、.espdl 模型

---

## 编译/测试命令

### 主机端 C++ 测试（全部 6 套）

```powershell
$src = "d:/工作文件/智能眼镜视觉辅助系统/.worktrees/grove-vision-v2"
$out = "d:/esp_build/native_tests"
$inc = "-I$src/firmware/main"
$gpp = 'C:\mingw64\bin\g++.exe'
$opt = "-std=c++17 -Wall -Wextra -Werror"

# T1: 结果缓存
& $gpp $opt $inc "$src/firmware/tests/native/test_vision_result_cache.cpp" "$src/firmware/main/vision_result_cache.cpp" -o "$out/test_vision_result_cache.exe"
# T1: 协议解析
& $gpp $opt $inc "$src/firmware/tests/native/test_vision_v2_protocol.cpp" "$src/firmware/main/vision_v2_protocol.cpp" -o "$out/test_vision_v2_protocol.exe"
# T2: 视觉服务
& $gpp $opt $inc "$src/firmware/tests/native/test_vision_ai_v2_service.cpp" "$src/firmware/main/vision_ai_v2_service.cpp" "$src/firmware/main/vision_v2_protocol.cpp" "$src/firmware/main/vision_result_cache.cpp" -o "$out/test_vision_ai_v2_service.exe"
# S4: 风险引擎 (14 用例)
& $gpp $opt $inc "$src/firmware/tests/native/test_risk_engine.cpp" "$src/firmware/main/risk_engine.cpp" -o "$out/test_risk_engine.exe"
# S5: 提示管理器 (9 用例)
& $gpp $opt $inc "$src/firmware/tests/native/test_alert_manager.cpp" "$src/firmware/main/alert_manager.cpp" -o "$out/test_alert_manager.exe"
# 端到端回放 (10 用例)
& $gpp $opt $inc "$src/firmware/tests/native/test_v2_replay_e2e.cpp" "$src/firmware/main/vision_v2_protocol.cpp" "$src/firmware/main/vision_result_cache.cpp" "$src/firmware/main/risk_engine.cpp" "$src/firmware/main/alert_manager.cpp" -o "$out/test_v2_replay_e2e.exe"

# 全量运行
& "$out/test_vision_result_cache.exe"; & "$out/test_vision_v2_protocol.exe"
& "$out/test_vision_ai_v2_service.exe"
& "$out/test_risk_engine.exe"; & "$out/test_alert_manager.exe"
& "$out/test_v2_replay_e2e.exe"
```

### Python 静态配置测试

```powershell
cd "d:/工作文件/智能眼镜视觉辅助系统/.worktrees/grove-vision-v2/firmware"
py -m pytest tests\ -v  # 7 套测试
```

### ESP-IDF 构建（仅 ASCII 路径，禁止烧录）

```powershell
Copy-Item -Recurse -Force `
  "d:/工作文件/智能眼镜视觉辅助系统/.worktrees/grove-vision-v2/firmware" `
  "d:/esp_build/grove_v2_src"

$env:IDF_PATH = "D:\ESP-IDF\.espressif\v5.4.4\esp-idf"
$env:IDF_TOOLS_PATH = "D:\DevTools\.espressif"
$env:CCACHE_DISABLE = "1"
$env:ESP_ROM_ELF_DIR = "D:\ESP-IDF\.espressif\v5.4.4\esp-idf\components\esp_rom\elf"
$env:PATH = "D:\DevTools\.espressif\tools\cmake\4.2.20251105\bin;D:\DevTools\.espressif\tools\ninja\1.14.3;$env:PATH"

& 'D:\DevTools\.espressif\python_env\idf5.4_py3.13_env\Scripts\python.exe' `
  'D:\ESP-IDF\.espressif\v5.4.4\esp-idf\tools\idf.py' `
  -C 'D:\esp_build\grove_v2_src' -B 'D:\esp_build\grove-v2' --no-ccache build
```

### 构建验收记录（2026-07-23）

| 指标 | 值 |
|------|----|
| 构建命令 | `idf.py -C D:\esp_build\grove_v2_src -B D:\esp_build\grove-v2 build` |
| 工具链 | ESP-IDF 5.4.4, cmake 4.2, ninja 1.14.3 |
| 构建步骤 | 1059/1059 全部成功 |
| 固件大小 | **782 KB** (800,592 bytes) |
| Factory 分区 | 6 MB，空闲 **87%** (5,537 KB) |
| Bootloader | 20,944 bytes，空闲 36% |
| 依赖 | 无 esp-dl, esp32-camera, .espdl |
| Python 测试 | 7/7 通过 |
| C++ 主机测试 | 6 套 / 33 用例全部通过 |

---

## 代码结构

```
firmware/
├── CMakeLists.txt                  # 顶层 CMake（project.cmake）
├── sdkconfig.defaults              # esp32s3, 8MB, Octal PSRAM, USB JTAG
├── partitions.csv                  # factory 6MB + storage ~1.9MB
├── build.bat / flash.bat           # 构建/烧录脚本
├── tests/
│   ├── test_project_config.py      # 7 个静态配置测试
│   └── native/
│       ├── test_vision_result_cache.cpp
│       ├── test_vision_v2_protocol.cpp
│       ├── test_vision_ai_v2_service.cpp
│       ├── test_risk_engine.cpp         # 14 用例
│       ├── test_alert_manager.cpp       # 9 用例
│       └── test_v2_replay_e2e.cpp       # 10 用例（闭环）
└── main/                           # 主组件
    ├── CMakeLists.txt              # 仅编译 V2 组件（无 ESP-DL、无相机）
    ├── idf_component.yml           # 仅 IDF >=5.4.0（无 esp-dl、无 esp32-camera）
    ├── main.cpp                    # app_main + vision_poll_task (250ms)
    ├── wifi_ap_service.c/h         # Wi-Fi AP（不变）
    ├── vision_types.hpp            # 类型定义
    ├── vision_result_cache.cpp/hpp # 线程安全结果缓存
    ├── vision_v2_protocol.cpp/hpp  # INVOKE JSON 解析
    ├── vision_v2_transport.hpp     # 传输层抽象接口
    ├── vision_v2_unverified_transport.hpp  # 无硬件默认后端
    ├── vision_ai_v2_service.cpp/hpp       # 后台视觉服务
    ├── risk_types.hpp                     # 风险等级/方向类型
    ├── risk_engine.cpp/hpp                # 风险引擎（S4）
    ├── alert_types.hpp                    # 提示类型/输出接口
    ├── alert_manager.cpp/hpp              # 提示管理器（S5）
    └── status_web_service.cpp/hpp         # 只读状态网页
```

---

## 路径约定

| 东西 | 路径 |
|------|------|
| Grove V2 源码 (worktree) | `d:\工作文件\智能眼镜视觉辅助系统\.worktrees\grove-vision-v2\` |
| 构建产物 | `d:\esp_build\grove-v2\` |
| 源码复制 (ASCII 构建) | `d:\esp_build\grove_v2_src\` |
| 主机测试产物 | `d:\esp_build\native_tests\` |
| IDF 安装 | `D:\ESP-IDF\.espressif\v5.4.4\esp-idf` |
| IDF 工具 | `D:\DevTools\.espressif\` |
| 目标串口 | **COM19**（XIAO USB Serial/JTAG） |

---

## 环境问题速查

| 问题 | 原因 | 解决 |
|------|------|------|
| MinGW ld 中文路径报错 | ld.exe 不支持 UTF-8 路径 | 使用 ASCII 输出路径 (`d:\esp_build\`) |
| `fatal: already used by worktree` | 分支已 checkout | 复制源码到 ASCII 路径构建 |
| 状态网页显示 offline | V2 硬件未连接 | 正常 — `VisionV2UnverifiedTransport` 始终失败 |
| 构建报找不到 esp-dl | 已移除依赖 | 确认 `idf_component.yml` 只有 `idf:` |
| ESP_ROM_ELF_DIR not defined | 未运行 export.sh | 设置 `$env:ESP_ROM_ELF_DIR = "$IDF_PATH\components\esp_rom\elf"` |

---

## 当前状态总结（2026-07-23）

### 已完成

- S4 风险引擎：14 个主机测试通过，规则可解释保守
- S5 提示输出抽象层：9 个测试通过，双通道节流+去重
- 端到端闭环：10 个回放测试覆盖正常/异常/去重/过期全路径
- ESP-IDF 构建：782 KB，零依赖 esp-dl/esp32-camera
- 无硬件时状态网页明确 offline/unverified，无伪检测框
- V2 模型部署链路研究 + 旧架构清除（espdl/ESP-DL 引用已清理）
- 模型资产盘点报告：6 个训练产物、SHA-256、V2 可行性评估

### 硬件到货执行包已完成

| 文件 | 用途 |
|------|------|
| `firmware/build.bat` / `flash.bat` | 改进的构建/烧录脚本（COM 口可配置、ASCII 路径） |
| `firmware/monitor.ps1` | 独立串口监视器 |
| `docs/hardware/GROVE_V2_BRINGUP_CHECKLIST.md` | 硬件到货检查清单（5 阶段、所有步骤有通过标准/回退） |
| `docs/hardware/V2_ARRIVAL_VERIFICATION_SEQUENCE.md` | 到货后验收顺序（含流程图、各阶段通过条件） |
| `firmware/tests/capture_samples/README.md` | 原始通信日志采集格式说明 |
| `firmware/scripts/invoke_to_fixture.py` | INVOKE JSON → C++ 夹具转换工具 |
| `firmware/main/vision_v2_i2c_transport.hpp/.cpp` | I2C Transport 骨架（带 TODO，不编译） |
| `firmware/main/vision_v2_uart_transport.hpp/.cpp` | UART Transport 骨架（带 TODO，不编译） |
| `deployment/MODEL_MANIFEST_TEMPLATE.md` | 模型部署资产清单模板 |
| `deployment/GROVE_V2_MODEL_DEPLOYMENT.md` | V2 模型部署链路（格式/步骤/约束） |
| `deployment/MODEL_ASSET_INVENTORY.md` | 训练产物资产盘点（SHA-256/V2 可行性） |

### 到货后部署约束（关键）

| 事项 | 说明 |
|------|------|
| V2 模型格式 | **INT8 TFLite**（非 .espdl、非 ONNX） |
| 部署方式 | **SenseCraft Web Toolkit**（WebUSB，非 XIAO 烧录） |
| 输入尺寸 | 官方验证 **192×192**（非 416×416） |
| 416×416 可行性 | ❌ 几乎确定超出 Ethos-U55 2.4 MB SRAM |
| XIAO 与 V2 模型关系 | **独立部署**，XIAO 固件不嵌入任何模型 |
| 工具链 | SSCMA Model Assistant (Colab) + Vela 优化 |

### 到货前可继续

- 规则参数 tuning（置信度/面积/冷却阈值可在 RiskConfig 中调整）
- 在 main.cpp 中将 risk_engine + alert_manager 集成到 vision_poll_task 循环中
- 为主机端闭环测试添加更多边界用例

### 到货后操作顺序

参考 `docs/hardware/V2_ARRIVAL_VERIFICATION_SEQUENCE.md`，执行：

```
Phase A: SenseCraft → 确认 V2 基本功能
Phase B: I2C 稳定性 → 100 次连续测试
Phase C: 替换 Transport → 基于实机日志实现
Phase D: 网页/风险/提示 → 端到端验收
Phase E: 固定测试集 → 演示验证
```

### 到货后第一条命令

```powershell
# 1. 确认 XIAO 可下载
按住 BOOT → 短按 RESET → 松开 BOOT

# 2. 烧录当前固件（包含 UnverifiedTransport）
flash.bat

# 3. 退出串口监视后开始接线+验证
```

---

## 设计文档索引

### 硬件到货
- [硬件到货检查清单](docs/hardware/GROVE_V2_BRINGUP_CHECKLIST.md) — 5 阶段逐项验证
- [到货后验收顺序](docs/hardware/V2_ARRIVAL_VERIFICATION_SEQUENCE.md) — Phase A→E 流程图

### 模型部署
- [V2 模型部署链路](deployment/GROVE_V2_MODEL_DEPLOYMENT.md) — 格式/转换/部署约束
- [模型资产盘点](deployment/MODEL_ASSET_INVENTORY.md) — 全部训练产物 SHA-256 + V2 可行性
- [模型部署资产清单模板](deployment/MODEL_MANIFEST_TEMPLATE.md) — 每模型必填清单
