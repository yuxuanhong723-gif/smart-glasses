// ─────────────────────────────────────────────────────────────
// status_web_service.hpp — 只读状态网页服务（声明）
//
// 所属模块：系统状态呈现 — HTTP 状态页
// 职责：在端口 80 启动一个只读 HTTP 服务，提供首页 HTML 与
//       /health、/api/status 两个 JSON 状态接口，供手机/PC 查看
//       视觉链路、风险提示、音频硬件与性能统计。
//
// 关键约束：所有路由只读缓存与统计，绝不触发推理、绝不提供
//   MJPEG/单帧图像——避免 httpd 任务阻塞拖垮实时视觉链路。
// ─────────────────────────────────────────────────────────────

#pragma once

#include "esp_err.h"

// FreeRTOS
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace smart_glasses {
class VisionAiV2Service;
class AlertHardwareDispatcher;
struct DiagnosticsSnapshot;
}

/// 启动只读状态网页服务器（端口 80）。
/// vision_service:  视觉链路线程安全句柄（可为 nullptr）
/// alert_dispatcher: 提示调度器（可为 nullptr）
/// diag:            系统诊断快照指针（可为 nullptr）
/// diag_mutex:      诊断快照的互斥锁（可为 nullptr）
/// @return ESP_OK 启动并注册全部路由成功；否则返回对应错误码
esp_err_t status_web_service_start(
    smart_glasses::VisionAiV2Service *vision_service,
    smart_glasses::AlertHardwareDispatcher *alert_dispatcher,
    smart_glasses::DiagnosticsSnapshot *diag,
    SemaphoreHandle_t diag_mutex);
