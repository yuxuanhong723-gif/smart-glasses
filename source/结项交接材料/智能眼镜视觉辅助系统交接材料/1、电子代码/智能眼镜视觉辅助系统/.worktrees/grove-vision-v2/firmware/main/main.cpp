// ─────────────────────────────────────────────────────────────
// main.cpp — XIAO ESP32-S3 业务主控入口
//
// 所属模块：业务主控（上位机），对应架构图中的 XIAO ESP32-S3。
// 系统链路：
//   Grove Vision AI V2 检测 → UART/占位传输 → 协议解析 → 缓存
//   → 风险判断 → 语音播报（SYN6288）+ 蜂鸣告警，全程本地闭环。
//
// 职责：
//   - 全局组件装配（语音、蜂鸣、提示调度、风险引擎、V2 服务、诊断快照）
//   - 启动顺序编排（见 CLAUDE.md「启动顺序 (不可变)」：日志 → V2 → AP
//     → 状态网页 → 后台任务）
//   - vision_poll_task：每 250ms 轮询 V2 并驱动整条数据链路
//   - alert_output_task：从硬件调度器队列取出提示逐一输出（语音+蜂鸣）
//   - 维护诊断快照 g_diag（互斥锁保护），供状态网页只读展示
// ─────────────────────────────────────────────────────────────

#include <inttypes.h>

#include "alert_hardware_dispatcher.hpp"
#include "alert_manager.hpp"
#include "voice_buzzer_interface.hpp"
#include "diagnostics.hpp"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "risk_engine.hpp"
#include "status_web_service.hpp"
#include "syn6288_voice.hpp"
#include "vision_ai_v2_service.hpp"
#include "vision_v2_uart_transport.hpp"
#include "vision_v2_unverified_transport.hpp"
#include "wifi_ap_service.h"

// ── 结构化日志 TAG 约定 ───────────────────────────────
// TAG             模块
// ──────────────  ────────────────────────────
// smart_glasses     app_main / 启动 / 全局
// status_web        HTTP 状态服务
// v2_svc           VisionAiV2Service
// v2_proto         协议解析
// risk             RiskEngine
// alert_mgr        AlertManager
// alert_hw         AlertHardwareDispatcher
// syn6288          SYN6288 语音
// buzzer           蜂鸣器
// ─────────────────────────────────────────────────────

static const char *TAG = "smart_glasses";

/// 硬件到货前的占位蜂鸣器实现。
/// 所有操作均为空操作且永不就绪，确保音频硬件缺失时
/// AlertHardwareDispatcher 走 audio_unverified 降级路径，不产生真实输出。
class DisabledBuzzer final : public smart_glasses::BuzzerDevice {
public:
    bool init() override { return false; }   // 永不初始化成功
    void beep(uint8_t) override {}           // 静默丢弃蜂鸣请求
    bool is_ready() const override { return false; }  // 永远报告未就绪
};

// ── 全局组件 ──────────────────────────────────────────
// 均为静态单例，在 app_main 之前完成构造；
// 依赖注入方向：voice/buzzer → dispatcher → alerts，
// transport → v2_service，risk_engine 独立无依赖。
// g_diag 由两个后台任务写入、状态网页读取，必须经 g_diag_mutex 保护。

static smart_glasses::Syn6288Voice g_voice;
static DisabledBuzzer g_buzzer;
static smart_glasses::AlertHardwareDispatcher
    g_dispatcher(g_voice, g_buzzer);
static smart_glasses::AlertManager
    g_alerts(g_dispatcher);
static smart_glasses::RiskEngine g_risk_engine;
#if CONFIG_V2_HARDWARE_VERIFIED
// 硬件验证通过后启用真实 UART 传输（GPIO43=RX, GPIO44=TX, 921600 波特率）
static smart_glasses::VisionV2UartTransport g_transport(43, 44, 921600);
#else
// 默认使用「始终失败」的占位传输，保证无硬件时系统安全降级
static smart_glasses::VisionV2UnverifiedTransport g_transport;
#endif
static smart_glasses::VisionAiV2Service g_v2_service(g_transport);
static smart_glasses::DiagnosticsSnapshot g_diag;
static SemaphoreHandle_t g_diag_mutex = nullptr;

// ── 硬件信息 ──────────────────────────────────────────

/// 打印硬件与状态概览日志（启动时调用一次）。
/// 含芯片版本/核数/Flash、PSRAM 容量与剩余、以及 V2/音频/模型的
/// 「等待硬件」占位状态，便于日志首屏快速定位部署进度。
static void log_hardware_info(void)
{
    esp_chip_info_t chip_info;
    uint32_t flash_size = 0;
    esp_chip_info(&chip_info);
    esp_flash_get_size(NULL, &flash_size);

    ESP_LOGI(TAG, "=== Smart Glasses V2 — Pre-Arrival Build ===");
    ESP_LOGI(TAG, "ESP32-S3 rev %d, %d cores, %" PRIu32 "MB flash",
             chip_info.revision, chip_info.cores,
             flash_size / (1024U * 1024U));
    ESP_LOGI(TAG, "PSRAM: %uMB, free: %u bytes",
             (unsigned)(esp_psram_get_size() / (1024U * 1024U)),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    ESP_LOGI(TAG, "Grove Vision AI V2: AWAITING HARDWARE");
    ESP_LOGI(TAG, "Audio (SYN6288+buzzer): AWAITING HARDWARE VERIFICATION");
    ESP_LOGI(TAG, "Model: NOT DEPLOYED");
}

/// 致命错误处理：打印错误后无限挂起。
/// 启动阶段的关键服务（Wi-Fi AP / 状态网页）失败属不可恢复错误，
/// 挂起比带病运行更能暴露问题；重启后由看门狗接管。
static void stop_on_error(const char *service_name, esp_err_t err)
{
    ESP_LOGE(TAG, "[FATAL] %s: %s", service_name, esp_err_to_name(err));
    while (true) { vTaskDelay(pdMS_TO_TICKS(1000)); }
}

// ── 提示输出任务 ──────────────────────────────────────
// 独立于视觉轮询，把「语音/蜂鸣」从「视觉+风险」链路中解耦。
// AlertManager.dispatch() 只把事件塞入硬件调度器队列并立即返回，
// 由本任务异步逐条取出并驱动 SYN6288/蜂鸣器，避免硬件阻塞主链路。

/// 提示输出任务（FreeRTOS task）。
/// 死循环持续调用 g_dispatcher.process_one() 消费队列；
/// 每次成功处理一条即同步刷新诊断快照（派发数/丢弃数/队列深度）。
static void alert_output_task(void * /*pv*/)
{
    ESP_LOGI("alert_hw", "Alert output task started (audio_unverified=%d)",
             g_dispatcher.audio_unverified() ? 1 : 0);
    while (true) {
        if (g_dispatcher.process_one()) {
            // 更新诊断快照（带超时的短暂取锁，不阻塞本任务太久）
            if (g_diag_mutex && xSemaphoreTake(g_diag_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                g_diag.alerts_dispatched = g_dispatcher.processed_count();
                g_diag.alerts_dropped = g_dispatcher.dropped_count();
                g_diag.queue_current = g_dispatcher.queue_current();
                xSemaphoreGive(g_diag_mutex);
            }
        }
    }
}

// ── 视觉轮询任务 ──────────────────────────────────────
// 系统数据链路的「心脏」：每个周期驱动一次 V2 轮询，
// 有结果则经风险引擎评估、必要时触发提示，并把可观测指标写入诊断快照。
// 周期 250ms（与 CLAUDE.md 架构约定一致）。

/// 视觉轮询任务（FreeRTOS task，栈 8KB，优先级 1）。
/// 每个 250ms 周期执行：取当前时间 → 更新轮询计数 →
/// poll_once 拉取一帧 → 失败时细化原因 → 成功时评估风险并触发提示。
static void vision_poll_task(void * /*pv*/)
{
    ESP_LOGI(TAG, "Vision poll task started (250ms cycle)");

    while (true) {
        // esp_timer 单位是微秒，换算为毫秒作为本周期统一时间基准
        const uint32_t now_ms = static_cast<uint32_t>(
            esp_timer_get_time() / 1000);

        // ── 诊断：轮询计数 ─────────────────────────
        // 每次取锁都带超时（5ms），避免与 alert_output_task/网页读锁长时间互斥
        if (g_diag_mutex && xSemaphoreTake(g_diag_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            g_diag.total_polls++;
            g_diag.uptime_ms = now_ms;
            xSemaphoreGive(g_diag_mutex);
        }

        // 核心：驱动一轮「V2 请求 → 读事件 → 解析 → 缓存」数据链路
        const bool poll_ok = g_v2_service.poll_once(now_ms);

        if (g_diag_mutex && xSemaphoreTake(g_diag_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            if (poll_ok) {
                g_diag.successful_polls++;
            } else {
                // 细化失败原因：连续失败>0 说明拿到过事件但解析/发布失败，
                // 否则是通信层（read_event 超时等）问题
                const auto health = g_v2_service.health();
                if (health.consecutive_failures > 0) {
                    g_diag.parse_failures++;
                } else {
                    g_diag.comm_timeouts++;
                }
            }
            // 缓存层拒绝统计透传到诊断快照（供网页展示脏数据拦截情况）
            g_diag.cache_rejected_frames =
                g_v2_service.health().rejected_frames;
            g_diag.cache_rejected_dets =
                g_v2_service.health().rejected_detections;
            xSemaphoreGive(g_diag_mutex);
        }

        // 仅当本轮拿到有效帧时才做风险评估与提示
        if (poll_ok) {
            const auto result = g_v2_service.latest_result();
            // timestamp_ms > 0 判定帧有效（避免读到空缓存的首帧）
            if (result.timestamp_ms > 0) {
                const auto risk = g_risk_engine.evaluate(result, now_ms);

                if (g_diag_mutex && xSemaphoreTake(g_diag_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
                    g_diag.risk_evaluations++;
                    g_diag.last_risk_timestamp_ms = now_ms;

                    // 手动拷贝 C 字符串到定长 char 数组（不能用 std::string 在
                    // 中断/多任务间共享；此处为诊断展示用的最近值）
                    switch (risk.proximity) {
                    case smart_glasses::RelativeProximity::kImmediate:
                        { const char *s = "immediate"; for (int i = 0; s[i]; ++i) g_diag.last_proximity[i] = s[i]; g_diag.last_proximity[9] = '\0'; }
                        { const char *s = "critical"; for (int i = 0; s[i]; ++i) g_diag.last_risk_level[i] = s[i]; g_diag.last_risk_level[8] = '\0'; }
                        break;
                    case smart_glasses::RelativeProximity::kNear:
                        { const char *s = "near"; for (int i = 0; s[i]; ++i) g_diag.last_proximity[i] = s[i]; g_diag.last_proximity[4] = '\0'; }
                        { const char *s = "warning"; for (int i = 0; s[i]; ++i) g_diag.last_risk_level[i] = s[i]; g_diag.last_risk_level[7] = '\0'; }
                        break;
                    default:
                        { const char *s = "far"; for (int i = 0; s[i]; ++i) g_diag.last_proximity[i] = s[i]; g_diag.last_proximity[3] = '\0'; }
                        { const char *s = "none"; for (int i = 0; s[i]; ++i) g_diag.last_risk_level[i] = s[i]; g_diag.last_risk_level[4] = '\0'; }
                        break;
                    }
                    xSemaphoreGive(g_diag_mutex);
                }

                // 有实际风险（非 kNone）才进入提示链路
                if (risk.level != smart_glasses::RiskLevel::kNone) {
                    // dispatch 只入队并立即返回，真正的语音/蜂鸣由 alert_output_task 处理
                    const bool dispatched = g_alerts.dispatch(risk, now_ms);
                    if (g_diag_mutex && xSemaphoreTake(g_diag_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
                        g_diag.risk_triggered_total++;
                        // copy last alert text
                        // We can't access the alert message directly here;
                        // the FakeAlertOutput captures it. For real hardware,
                        // the AlertManager's last message would be accessible.
                        // （此处无法直接取得提示文本——测试夹具会捕获它；
                        //   实机上可从 AlertManager 的 last message 获取）
                        g_diag.last_alert_age_ms = 0;
                        g_diag.alerts_dispatched = g_dispatcher.processed_count();
                        g_diag.alerts_dropped = g_dispatcher.dropped_count();

                        // 触发一次风险事件的结构化日志，便于抓现场排查
                        ESP_LOGI("risk", "EVENT level=%s prox=%s score=%.3f cat=%d conf=%.3f dir=%d box=[%d,%d,%d,%d] disp=%d",
                                 g_diag.last_risk_level,
                                 g_diag.last_proximity,
                                 static_cast<double>(risk.proximity_score),
                                 risk.category,
                                 static_cast<double>(risk.confidence),
                                 static_cast<int>(risk.direction),
                                 risk.box_x, risk.box_y,
                                 risk.box_width, risk.box_height,
                                 dispatched ? 1 : 0);
                        xSemaphoreGive(g_diag_mutex);
                    }
                }
            }
        }

        // 固定 250ms 周期
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

// ── app_main ──────────────────────────────────────────

/// 固件入口（ESP-IDF 约定名）。
/// 严格遵循 CLAUDE.md 中「启动顺序（不可变）」：
///   创建诊断锁 → 打印硬件 → 提示硬件 init → V2 服务 init（非致命）
///   → Wi-Fi AP → 状态网页 → 创建两个后台任务 → 主循环空闲保活。
/// 关键服务（Wi-Fi AP / 状态网页）失败视为致命错误，挂起等待看门狗。
extern "C" void app_main(void)
{
    // 先创建诊断快照的互斥锁，后续所有 g_diag 读写依赖它
    g_diag_mutex = xSemaphoreCreateMutex();

    log_hardware_info();

    // ── 1. 提示硬件 ──────────────────────────────────
    // 硬件未到货时 init 失败属预期，只记录警告不中断启动
    if (!g_dispatcher.init()) {
        ESP_LOGW(TAG, "Alert HW init: audio_unverified=true "
                 "(expected — hardware not arrived)");
    }
    g_diag.audio_unverified = g_dispatcher.audio_unverified();

    if (g_diag.audio_unverified) {
        // 醒目标识：提醒部署者音频硬件尚未验证（见部署清单）
        ESP_LOGI(TAG, "==============================================");
        ESP_LOGI(TAG, " AUDIO HARDWARE NOT VERIFIED");
        ESP_LOGI(TAG, " SYN6288: NOT driven (UART TX=GPIO%d disabled)",
                 43);
        ESP_LOGI(TAG, " Buzzer:  NOT driven (GPIO%d disabled)",
                 1);
        ESP_LOGI(TAG, " Set AUDIO_HARDWARE_VERIFIED=y in Kconfig");
        ESP_LOGI(TAG, " after wiring + SYN6288 protocol verified.");
        ESP_LOGI(TAG, "==============================================");
    }

    // ── 2. V2 视觉服务 ──────────────────────────────
    // 上电语音自检：不依赖视觉检测，也不改变后续的风险提示策略。
    // 只有 SYN6288 已成功初始化时才发送，避免未接音频硬件时阻塞启动。
    if (g_voice.is_ready()) {
        ESP_LOGI(TAG, "SYN6288 startup voice self-test");
        vTaskDelay(pdMS_TO_TICKS(300));
        g_voice.speak_prompt(smart_glasses::AlertVoicePrompt::kReady,
                             "系统已就绪");
    }

    // V2 服务初始化失败（无硬件）非致命，状态网页会明确显示 offline
    if (!g_v2_service.init()) {
        ESP_LOGW(TAG, "Vision V2: offline/unverified (expected)");
    }

    // ── 3. Wi-Fi AP ──────────────────────────────────
    // AP 是状态网页访问通道，失败即致命
    esp_err_t err = wifi_ap_service_start();
    if (err != ESP_OK) stop_on_error("Wi-Fi AP", err);

    // ── 4. 状态网页 ──────────────────────────────────
    // 注入 V2 服务/硬件调度器/诊断快照（含其互斥锁），网页只读访问
    err = status_web_service_start(&g_v2_service, &g_dispatcher, &g_diag,
                                    g_diag_mutex);
    if (err != ESP_OK) stop_on_error("status_web", err);

    // ── 5. 后台任务 ──────────────────────────────────
    // vision_poll 优先级 1（视觉链路，栈 8KB）
    xTaskCreate(vision_poll_task, "vision_poll", 8192, nullptr, 1, nullptr);
    // alert_output 优先级 2（提示输出，栈 3KB），保证语音/蜂鸣不拖垮视觉轮询
    xTaskCreate(alert_output_task, "alert_output", 3072, nullptr, 2, nullptr);

    ESP_LOGI(TAG, "=== System ready ===");
    ESP_LOGI(TAG, "AP: %s / %s", SMART_GLASSES_AP_SSID, wifi_ap_service_ip());
    ESP_LOGI(TAG, "Web: http://%s", wifi_ap_service_ip());
    ESP_LOGI(TAG, "Audio: %s, V2: %s",
             g_diag.audio_unverified ? "unverified" : "ready",
             g_v2_service.health().link_state !=
                     smart_glasses::VisionLinkState::kOffline
                 ? "online" : "offline");

    // 主循环保活：启动完成后 main 只需保持任务存活，不再做业务
    while (true) { vTaskDelay(pdMS_TO_TICKS(10000)); }
}
