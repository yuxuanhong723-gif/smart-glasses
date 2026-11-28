// ─────────────────────────────────────────────────────────────
// status_web_service.cpp — 只读状态网页服务（实现）
//
// 所属模块：系统状态呈现 — HTTP 状态页
// 职责：实现端口 80 的只读 HTTP 服务：
//   /            首页 HTML（5s 自动刷新，展示视觉/风险/音频/性能）
//   /health      精简健康检查 JSON
//   /api/status  完整状态 JSON（含最近检测框、诊断计数）
//   /favicon.ico 空响应（避免 404 噪音）
//
// 实现要点：
//   - 服务启动时注入各模块指针（可为 nullptr，对应项显示占位）
//   - 所有处理器只读缓存/统计，绝不触发推理或发送图像帧
//   - 诊断快照用互斥锁原子读取，alert 实时计数单独取自 dispatcher
// ─────────────────────────────────────────────────────────────

#include "status_web_service.hpp"

#include <cstdio>
#include <cstring>

#include "alert_hardware_dispatcher.hpp"
#include "diagnostics.hpp"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "vision_ai_v2_service.hpp"

static const char *TAG = "status_web";  // ESP_LOG 标签
// ── 服务启动时注入的模块指针（全局单例，所有 httpd 线程共享）──
static smart_glasses::VisionAiV2Service *g_vision = nullptr;        // 视觉链路（可为 nullptr）
static smart_glasses::AlertHardwareDispatcher *g_dispatcher = nullptr;  // 提示调度器（可为 nullptr）
static smart_glasses::DiagnosticsSnapshot *g_diag = nullptr;        // 诊断快照（可为 nullptr）
static SemaphoreHandle_t g_diag_mutex = nullptr;                    // 诊断快照互斥锁（可为 nullptr）
static httpd_handle_t g_server = nullptr;                           // HTTP 服务器句柄

// ── 首页 HTML ──────────────────────────────────────────
static const char INDEX_HTML[] =
    "<!doctype html><html lang=\"zh-CN\"><head>"
    "<meta charset=\"utf-8\"><meta name=\"viewport\" "
    "content=\"width=device-width,initial-scale=1\">"
    "<meta http-equiv=\"refresh\" content=\"5\">"
    "<title>Smart Glasses V2</title><style>"
    "body{margin:0;background:#10151d;color:#edf3fa;font-family:system-ui}"
    "main{max-width:720px;margin:auto;padding:24px}"
    "h1{font-size:1.4em;margin:0 0 8px}"
    "h2{font-size:1.1em;margin:12px 0 4px}"
    "p{margin:4px 0;color:#8a99aa}"
    ".card{background:#1a2230;border-radius:12px;padding:16px;margin:12px 0}"
    ".online{color:#4ade80}.offline{color:#f87171}.degraded{color:#fbbf24}"
    ".unverified{color:#f59e0b}"
    "table{width:100%;border-collapse:collapse;margin-top:8px}"
    "th,td{text-align:left;padding:6px 8px;border-bottom:1px solid #2a3440}"
    ".stat-row{display:flex;justify-content:space-between;padding:4px 0}"
    ".stat-label{color:#8a99aa}.stat-value{font-weight:600}"
    "</style></head><body><main>"
    "<h1>智能眼镜 V2 — 到货前预集成版本</h1>"
    "<p>Grove Vision AI V2 + XIAO ESP32-S3 &middot; 5s 刷新 &middot; "
    "<a href=\"/api/status\" style=\"color:#28a7ff\">JSON</a></p>"

    // V2 通信状态卡片
    "<div class=\"card\">"
    "<h2 id=\"link-label\">视觉链路</h2>"
    "<div class=\"stat-row\"><span class=\"stat-label\">链路状态</span><span class=\"stat-value\" id=\"link-state\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">模型就绪</span><span class=\"stat-value\" id=\"model-ready\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">最新帧龄</span><span class=\"stat-value\" id=\"age\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">总轮询/成功</span><span class=\"stat-value\" id=\"polls\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">超时/解析失败</span><span class=\"stat-value\" id=\"comm-err\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">缓存拒绝(帧/框)</span><span class=\"stat-value\" id=\"cache-rej\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">序列号</span><span class=\"stat-value\" id=\"seq\">—</span></div>"
    "</div>"

    // 风险与提示卡片
    "<div class=\"card\">"
    "<h2>风险与提示</h2>"
    "<div class=\"stat-row\"><span class=\"stat-label\">上次风险等级</span><span class=\"stat-value\" id=\"risk-lvl\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">上次接近等级</span><span class=\"stat-value\" id=\"prox\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">风险评估次数</span><span class=\"stat-value\" id=\"risk-evals\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">已触发风险</span><span class=\"stat-value\" id=\"risk-trig\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">已派发/丢弃提示</span><span class=\"stat-value\" id=\"alerts\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">提示队列深度</span><span class=\"stat-value\" id=\"q-depth\">—</span></div>"
    "</div>"

    // 音频硬件卡片
    "<div class=\"card\">"
    "<h2>音频硬件</h2>"
    "<div id=\"audio-status\" style=\"font-size:1.1em;padding:8px 0\">—</div>"
    "<p style=\"font-size:0.85em;color:#6b7280\">"
    "到货前 SYN6288 和蜂鸣器均不驱动。"
    "到货后需在 Kconfig 中启用 AUDIO_HARDWARE_VERIFIED=y。</p>"
    "</div>"

    // 性能
    "<div class=\"card\">"
    "<h2>性能</h2>"
    "<div class=\"stat-row\"><span class=\"stat-label\">预处理/推理/后处理/传输</span><span class=\"stat-value\" id=\"perf\">—</span></div>"
    "<div class=\"stat-row\"><span class=\"stat-label\">系统运行时间</span><span class=\"stat-value\" id=\"uptime\">—</span></div>"
    "</div>"

    // 最近的检测框
    "<div class=\"card\">"
    "<h2>最近检测 (<span id=\"det-count\">—</span> 个框)</h2>"
    "<table><thead><tr><th>类别</th><th>置信度</th><th>位置</th><th>尺寸</th></tr></thead>"
    "<tbody id=\"det-body\"><tr><td colspan=\"4\">等待数据…</td></tr></tbody></table>"
    "</div>"

    "<script>"
    "var prevUptime=0;"
    "function fmtMs(ms){if(ms===null)return'—';if(ms<1000)return ms+'ms';return(ms/1000).toFixed(1)+'s';}"
    "fetch('/api/status').then(r=>r.json()).then(s=>{"
    // Visual link
    "var el=document.getElementById('link-state');"
    "el.textContent=s.vision_online?'ONLINE':(s.errors.consecutive_failures>0?'DEGRADED':'OFFLINE');"
    "el.className=s.vision_online?'online':(s.errors.consecutive_failures>0?'degraded':'offline');"
    "document.getElementById('model-ready').textContent=s.model_ready?'就绪':'未就绪';"
    "document.getElementById('age').textContent=fmtMs(s.last_result_age_ms);"
    "document.getElementById('polls').textContent=s.diag.total_polls+'/'+s.diag.successful_polls;"
    "document.getElementById('comm-err').textContent=s.diag.comm_timeouts+'/'+s.diag.parse_failures;"
    "document.getElementById('cache-rej').textContent=s.diag.cache_rejected_frames+'/'+s.diag.cache_rejected_dets;"
    "document.getElementById('seq').textContent=s.sequence;"
    // Risk
    "document.getElementById('risk-lvl').textContent=s.diag.last_risk_level;"
    "document.getElementById('prox').textContent=s.diag.last_proximity;"
    "document.getElementById('risk-evals').textContent=s.diag.risk_evaluations;"
    "document.getElementById('risk-trig').textContent=s.diag.risk_triggered_total;"
    "document.getElementById('alerts').textContent=s.diag.alerts_dispatched+'/'+s.diag.alerts_dropped;"
    "document.getElementById('q-depth').textContent=s.diag.queue_current;"
    // Audio
    "var a=document.getElementById('audio-status');"
    "if(s.audio_unverified){a.innerHTML='<span class=\"unverified\">&#9888; 音频硬件待验证</span> — 到货前正常状态';"
    "a.style.background='rgba(245,158,11,0.1)';a.style.padding='12px';a.style.borderRadius='8px';}"
    "else{a.innerHTML='<span class=\"online\">&#10003; 音频硬件就绪</span>';} "
    // Perf
    "document.getElementById('perf').textContent=s.perf.preprocess_ms+'/'+s.perf.inference_ms+'/'+s.perf.postprocess_ms+'/'+s.perf.transport_ms;"
    "document.getElementById('uptime').textContent=fmtMs(s.diag.uptime_ms);"
    // Detections
    "document.getElementById('det-count').textContent=s.detections.length;"
    "var t=document.getElementById('det-body');t.innerHTML='';"
    "var cats=['行人','车辆','障碍物'];"
    "s.detections.forEach(function(d){"
    "t.innerHTML+='<tr><td>'+cats[d.c]||'未知'+'</td><td>'+(d.s*100).toFixed(0)+'%</td><td>('+d.x+','+d.y+')</td><td>'+d.w+'&times;'+d.h+'</td></tr>';"
    "});"
    "if(!s.detections.length)t.innerHTML='<tr><td colspan=\"4\">无检测</td></tr>';"
    "})"
    ".catch(function(e){"
    "document.getElementById('link-state').textContent='API 错误';"
    "document.getElementById('link-state').className='offline';"
    "});"
    "</script></main></body></html>";

// ── JSON 生成 ──────────────────────────────────────────

/// 组装并发送状态 JSON（/health 与 /api/status 共用）。
/// 从各注入模块快照读取数据，手工拼接 JSON 文本（无需 JSON 库）。
/// brief 参数暂未使用（预留精简模式），两个路由当前返回相同内容。
static void write_status_json(httpd_req_t *req, bool /*brief*/)
{
    using smart_glasses::VisionLinkState;

    // 各字段的默认占位值：模块指针为 nullptr 时保持默认
    const char *online_str = "false";  // 视觉链路是否在线
    const char *ready_str = "false";   // 模型是否就绪
    const char *audio_str = "true";    // 音频硬件是否未验证（true=待验证）
    char age_str[32] = "null";         // 最近成功帧龄（毫秒）
    char detections[1024] = "[]";      // 最近检测框 JSON 数组
    uint32_t seq = 0;                  // 最新结果序列号
    uint32_t pp_ms = 0, inf_ms = 0, post_ms = 0, transport_ms = 0;  // 四段耗时
    uint32_t consec_fail = 0, rej_frames = 0, rej_dets = 0;         // 错误统计

    // ── 视觉状态 ─────────────────────────────────
    if (g_vision != nullptr) {
        const auto health = g_vision->health();
        const auto result = g_vision->latest_result();
        // kOnline 与 kDegraded 都算「在线」（降级是可用但抖动）
        online_str = (health.link_state == VisionLinkState::kOnline ||
                      health.link_state == VisionLinkState::kDegraded)
                         ? "true" : "false";
        ready_str = health.model_ready ? "true" : "false";
        // 帧龄 = 当前时间 − 最近成功时间（毫秒）
        if (health.last_success_ms > 0) {
            const uint32_t now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
            const uint32_t age = (now_ms > health.last_success_ms)
                                     ? (now_ms - health.last_success_ms) : 0;
            std::snprintf(age_str, sizeof(age_str), "%" PRIu32, age);
        }
        seq = result.sequence;
        pp_ms = result.perf.preprocess_ms;
        inf_ms = result.perf.inference_ms;
        post_ms = result.perf.postprocess_ms;
        transport_ms = result.perf.transport_ms;
        consec_fail = health.consecutive_failures;
        rej_frames = health.rejected_frames;
        rej_dets = health.rejected_detections;

        // ── 把最近检测框序列化为 JSON 数组 ──────────────
        // 手写 snprintf 流式拼接，每框 {"c","s","x","y","w","h"}，
        // 用剩余缓冲区长度做边界防护，写满即截断。
        if (result.detection_count > 0) {
            char *p = detections;
            p += std::snprintf(p, sizeof(detections), "[");
            for (size_t i = 0; i < result.detection_count; ++i) {
                const auto &d = result.detections[i];
                const int w = std::snprintf(
                    p, sizeof(detections) - static_cast<size_t>(p - detections),
                    "%s{\"c\":%d,\"s\":%.2f,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}",
                    (i > 0) ? "," : "",
                    d.category, static_cast<double>(d.score),
                    d.x, d.y, d.width, d.height);
                if (w < 0) break;  // 编码错误（理论不发生）
                p += w;
            }
            std::snprintf(p, sizeof(detections) - static_cast<size_t>(p - detections), "]");
        }
    }

    // ── 音频状态 ─────────────────────────────────
    if (g_dispatcher != nullptr) {
        // true 表示「音频硬件尚未实机验证」（到货前的正常状态）
        audio_str = g_dispatcher->audio_unverified() ? "true" : "false";
    }

    // ── 诊断快照（原子读取） ──────────────────────
    smart_glasses::DiagnosticsSnapshot diag;
    if (g_diag_mutex != nullptr && g_diag != nullptr) {
        // 持锁拷贝快照（10ms 超时，避免阻塞 httpd 线程）
        if (xSemaphoreTake(g_diag_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            diag = *g_diag;
            xSemaphoreGive(g_diag_mutex);
        }
    }
    // 确保 alert 计数器从 dispatcher 获取实时值
    // （快照可能滞后，这里用 dispatcher 的当前值覆盖，保证展示最新）
    if (g_dispatcher != nullptr) {
        diag.alerts_dispatched = g_dispatcher->processed_count();
        diag.alerts_dropped = g_dispatcher->dropped_count();
        diag.queue_current = g_dispatcher->queue_current();
        diag.audio_unverified = g_dispatcher->audio_unverified();
    }

    // ── 构造 JSON ────────────────────────────────
    // 固定 2560 字节栈缓冲，用 R"(...)" 原始字符串混合 PRIu32 占位符
    // 一次性格式化所有字段，最后整体发送。
    char json[2560];
    std::snprintf(json, sizeof(json),
        "{"
        R"("vision_online":%s,"model_ready":%s,"last_result_age_ms":%s,)"
        R"("sequence":%)" PRIu32 ","
        R"("perf":{"preprocess_ms":%)" PRIu32 R"(,"inference_ms":%)" PRIu32
        R"(,"postprocess_ms":%)" PRIu32 R"(,"transport_ms":%)" PRIu32 "},"
        R"("detections":%s,)"
        R"("audio_unverified":%s,)"
        R"("diag":{)"
        R"("total_polls":%)" PRIu32 ","
        R"("successful_polls":%)" PRIu32 ","
        R"("comm_timeouts":%)" PRIu32 ","
        R"("parse_failures":%)" PRIu32 ","
        R"("cache_rejected_frames":%)" PRIu32 ","
        R"("cache_rejected_dets":%)" PRIu32 ","
        R"("risk_evaluations":%)" PRIu32 ","
        R"("risk_triggered_total":%)" PRIu32 ","
        R"("last_risk_level":"%s",)"
        R"("last_proximity":"%s",)"
        R"("alerts_dispatched":%)" PRIu32 ","
        R"("alerts_dropped":%)" PRIu32 ","
        R"("queue_current":%)" PRIu32 ","
        R"("uptime_ms":%)" PRIu32
        "},"
        R"("errors":{"consecutive_failures":%)" PRIu32
        R"(,"rejected_frames":%)" PRIu32 R"(,"rejected_detections":%)" PRIu32 "}"
        "}",
        online_str, ready_str, age_str,
        seq, pp_ms, inf_ms, post_ms, transport_ms,
        detections,
        audio_str,
        diag.total_polls, diag.successful_polls,
        diag.comm_timeouts, diag.parse_failures,
        diag.cache_rejected_frames, diag.cache_rejected_dets,
        diag.risk_evaluations, diag.risk_triggered_total,
        diag.last_risk_level, diag.last_proximity,
        diag.alerts_dispatched, diag.alerts_dropped,
        diag.queue_current, diag.uptime_ms,
        consec_fail, rej_frames, rej_dets);

    // 发送响应：禁用缓存（动态状态），开放跨域（便于局域网调试页面）
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_sendstr(req, json);
}

// ── 路由 ────────────────────────────────────────────────

/// 首页：返回内嵌 HTML（5s 自动刷新，JS 拉取 /api/status 渲染）。
static esp_err_t index_h(httpd_req_t *r)
{
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}
/// /health：精简健康检查（当前与完整状态返回相同 JSON）。
static esp_err_t health_h(httpd_req_t *r) { write_status_json(r, true); return ESP_OK; }
/// /api/status：完整状态 JSON（首页 JS 轮询的数据源）。
static esp_err_t status_h(httpd_req_t *r) { write_status_json(r, false); return ESP_OK; }
/// /favicon.ico：返回 204 空响应，避免浏览器反复请求 404。
static esp_err_t favicon_h(httpd_req_t *r)
{
    httpd_resp_set_status(r, "204 No Content");
    return httpd_resp_sendstr(r, "");
}

// 全部只读 GET 路由注册表（均不触发推理、不发送图像帧）
static const httpd_uri_t URIS[] = {
    {"/",           HTTP_GET, index_h,   nullptr},
    {"/health",     HTTP_GET, health_h,  nullptr},
    {"/api/status", HTTP_GET, status_h,  nullptr},
    {"/favicon.ico",HTTP_GET,favicon_h,  nullptr},
};

// ── 启动 ────────────────────────────────────────────────

/// 启动只读状态网页服务器。
/// 注入各模块指针（可含 nullptr），启动 httpd 并注册全部路由。
/// 任一路由注册失败都会停止服务器并返回错误。
esp_err_t status_web_service_start(
    smart_glasses::VisionAiV2Service *vision_service,
    smart_glasses::AlertHardwareDispatcher *alert_dispatcher,
    smart_glasses::DiagnosticsSnapshot *diag,
    SemaphoreHandle_t diag_mutex)
{
    // 保存模块指针供全局处理器线程使用
    g_vision = vision_service;
    g_dispatcher = alert_dispatcher;
    g_diag = diag;
    g_diag_mutex = diag_mutex;

    // ── httpd 配置：端口 80，限制句柄/套接字，允许 LRU 淘汰 ──
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port      = 80;
    config.max_uri_handlers = 7;  // 容纳 URIS 中全部路由
    config.max_open_sockets = 4;  // 限制并发连接，保护资源
    config.lru_purge_enable = true;  // 满连接时按 LRU 淘汰旧连接

    esp_err_t err = httpd_start(&g_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP start failed: %s", esp_err_to_name(err));
        return err;
    }
    // 逐个注册路由；任何一个失败都要整体回滚（停服）再返回错误
    for (auto &uri : URIS) {
        err = httpd_register_uri_handler(g_server, &uri);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register %s failed", uri.uri);
            httpd_stop(g_server); g_server = nullptr;
            return err;
        }
    }
    ESP_LOGI(TAG, "Ready on :80 (cache-only, diag-enabled)");
    return ESP_OK;
}
