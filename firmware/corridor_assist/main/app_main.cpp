#include <cstdio>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "buzzer.hpp"
#include "risk_engine.hpp"

namespace {
// TODO(硬件接入)：替换为实际接线的 GPIO。-1 时仅打印日志、不初始化蜂鸣器。
constexpr int kBuzzerGpio = -1;

DetectionResult read_detector() {
    // 学习用模拟检测结果：真实工程在此处执行“取图 → 模型推理 → 解析检测框”。
    // 每 12 帧循环一次，使障碍物按远→中→近→消失的过程出现。
    static int frame = 0;
    ++frame;
    const int phase = frame % 12;

    if (phase < 2 || phase > 9) {
        return {};  // 没有目标：风险引擎不提示
    }

    DetectionResult result;
    result.object_class = ObjectClass::Obstacle;
    result.confidence = 0.82F;
    result.center_x = 0.50F;  // 若改为 0.10，则为侧边目标，不会提醒
    result.approximate_distance_m =
        (phase < 5) ? 2.5F : (phase < 8) ? 1.5F : 0.8F;
    return result;
}

const char* level_name(RiskLevel level) {
    switch (level) {
        case RiskLevel::Low: return "LOW";
        case RiskLevel::Medium: return "MEDIUM";
        case RiskLevel::High: return "HIGH";
        default: return "NONE";
    }
}
}  // namespace

extern "C" void app_main(void) {
    if (kBuzzerGpio >= 0) {
        buzzer_init(kBuzzerGpio);
    }

    RiskEngine risk_engine;
    while (true) {
        const DetectionResult detection = read_detector();
        const int64_t now_ms = esp_timer_get_time() / 1000;
        const RiskDecision decision = risk_engine.update(detection, now_ms);

        std::printf("confidence=%.2f center_x=%.2f distance≈%.1fm risk=%s alert=%d\n",
                    detection.confidence, detection.center_x,
                    detection.approximate_distance_m, level_name(decision.level),
                    decision.should_alert);

        if (decision.should_alert && kBuzzerGpio >= 0) {
            buzzer_alert(decision.level);
        }
        vTaskDelay(pdMS_TO_TICKS(120));  // 学习用帧间隔；实物由相机帧率决定
    }
}
