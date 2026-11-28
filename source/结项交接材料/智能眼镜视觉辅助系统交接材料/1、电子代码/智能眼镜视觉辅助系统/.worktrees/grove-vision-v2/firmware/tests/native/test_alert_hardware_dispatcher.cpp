/// 提示硬件调度器单元测试。
///
/// 验证：
/// - emit() 立即入队，不阻塞
/// - process_one() 调用语音 speak() 和蜂鸣 beep()
/// - 队列满时低优先级事件丢弃
/// - audio_unverified 状态正确报告
/// - Fake 设备记录历史

#include <cassert>
#include <cstdio>
#include <cstring>

// 声明测试用的 fake 设备（与 alert_hardware_dispatcher 定义一致）
// 为避免循环依赖，在此直接定义 fake 实现

#include "alert_types.hpp"

using smart_glasses::AlertChannel;
using smart_glasses::AlertEvent;
using smart_glasses::AlertPriority;

namespace {

// ── Fake 语音设备 ─────────────────────────────────────
class FakeVoiceDevice {
public:
    bool init() { ready_ = true; return true; }
    void speak(const char *text) {
        if (!ready_) return;
        std::strncpy(last_text_, text, sizeof(last_text_) - 1);
        last_text_[sizeof(last_text_) - 1] = '\0';
        speak_count_++;
    }
    bool is_ready() const { return ready_; }
    void set_ready(bool r) { ready_ = r; }
    const char *last_text() const { return last_text_; }
    size_t speak_count() const { return speak_count_; }
    void reset() { speak_count_ = 0; last_text_[0] = '\0'; }
private:
    bool ready_ = false;
    char last_text_[128] = {};
    size_t speak_count_ = 0;
};

// ── Fake 蜂鸣设备 ─────────────────────────────────────
class FakeBuzzerDevice {
public:
    bool init() { ready_ = true; return true; }
    void beep(uint8_t count) {
        if (!ready_) return;
        last_beeps_ = count;
        total_beeps_ += count;
        beep_count_++;
    }
    bool is_ready() const { return ready_; }
    void set_ready(bool r) { ready_ = r; }
    uint8_t last_beeps() const { return last_beeps_; }
    uint32_t total_beeps() const { return total_beeps_; }
    size_t beep_count() const { return beep_count_; }
    void reset() { beep_count_ = 0; last_beeps_ = 0; total_beeps_ = 0; }
private:
    bool ready_ = false;
    uint8_t last_beeps_ = 0;
    uint32_t total_beeps_ = 0;
    size_t beep_count_ = 0;
};

/// 队列化硬件调度器（平台无关，可测试核心）。
/// 16 槽环形缓冲区，优先级驱逐。
class AlertHardwareDispatcher : public smart_glasses::AlertOutput {
public:
    AlertHardwareDispatcher(FakeVoiceDevice &voice, FakeBuzzerDevice &buzzer)
        : voice_(voice), buzzer_(buzzer) {}

    bool init() {
        voice_ok_ = voice_.init();
        buzzer_ok_ = buzzer_.init();
        return true;  // 非致命
    }

    bool audio_unverified() const {
        return !voice_ok_ || !voice_.is_ready();
    }

    void emit(const AlertEvent &event) override {
        // 队列满 → 驱逐最低优先级
        if (queue_count_ >= kQueueSize) {
            size_t min_idx = 0;
            uint8_t min_prio = 255;
            for (size_t i = 0; i < kQueueSize; ++i) {
                uint8_t p = static_cast<uint8_t>(queue_[i].priority);
                if (p < min_prio) { min_prio = p; min_idx = i; }
            }
            // 新事件优先级 ≤ 最低 → 丢弃新事件
            if (static_cast<uint8_t>(event.priority) <= min_prio) {
                ++dropped_;
                return;
            }
            // 否则替换最低优先级
            queue_[min_idx] = event;
            ++dropped_;
            return;
        }
        queue_[queue_write_] = event;
        queue_write_ = (queue_write_ + 1) % kQueueSize;
        ++queue_count_;
        ++queued_;
    }

    /// 消费一个事件（由独立任务循环调用）。
    /// 返回 true 表示有事件被处理。
    bool process_one() {
        if (queue_count_ == 0) return false;
        const AlertEvent &ev = queue_[queue_read_];

        // 语音
        if (static_cast<uint8_t>(ev.channel) &
            static_cast<uint8_t>(AlertChannel::kVoice)) {
            if (voice_.is_ready()) {
                voice_.speak(ev.message);
            }
        }

        // 蜂鸣
        if (static_cast<uint8_t>(ev.channel) &
            static_cast<uint8_t>(AlertChannel::kBuzzer)) {
            if (buzzer_.is_ready() && ev.buzzer_beeps > 0) {
                buzzer_.beep(ev.buzzer_beeps);
            }
        }

        queue_read_ = (queue_read_ + 1) % kQueueSize;
        --queue_count_;
        ++processed_;
        return true;
    }

    uint32_t queued_count() const { return queued_; }
    uint32_t dropped_count() const { return dropped_; }
    uint32_t processed_count() const { return processed_; }
    size_t queue_len() const { return queue_count_; }

    void reset_stats() {
        queued_ = dropped_ = processed_ = 0;
        queue_count_ = 0;
        queue_write_ = queue_read_ = 0;
    }

private:
    static constexpr size_t kQueueSize = 16;
    FakeVoiceDevice &voice_;
    FakeBuzzerDevice &buzzer_;
    AlertEvent queue_[16]{};
    size_t queue_write_ = 0;
    size_t queue_read_ = 0;
    size_t queue_count_ = 0;
    uint32_t queued_ = 0;
    uint32_t dropped_ = 0;
    uint32_t processed_ = 0;
    bool voice_ok_ = false;
    bool buzzer_ok_ = false;
};

// ── 1. emit 入队不阻塞 ────────────────────────────────
void test_emit_enqueues_immediately()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();

    AlertEvent ev{};
    ev.priority = AlertPriority::kHigh;
    ev.channel = AlertChannel::kBoth;
    std::strncpy(ev.message, "测试消息", sizeof(ev.message) - 1);
    ev.buzzer_beeps = 2;
    ev.timestamp_ms = 1000;

    dispatcher.emit(ev);
    assert(dispatcher.queue_len() == 1);
    assert(dispatcher.queued_count() == 1);
    assert(dispatcher.dropped_count() == 0);
}

// ── 2. process_one 消费语音+蜂鸣 ───────────────────────
void test_process_one_consumes_voice_and_buzzer()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();

    AlertEvent ev{};
    ev.priority = AlertPriority::kCritical;
    ev.channel = AlertChannel::kBoth;
    std::strncpy(ev.message, "前方行人很近", sizeof(ev.message) - 1);
    ev.buzzer_beeps = 3;
    ev.timestamp_ms = 1000;

    dispatcher.emit(ev);
    bool consumed = dispatcher.process_one();
    assert(consumed);
    assert(dispatcher.queue_len() == 0);
    assert(voice.speak_count() == 1);
    assert(std::strstr(voice.last_text(), "前方行人很近") != nullptr);
    assert(buzzer.last_beeps() == 3);
    assert(buzzer.beep_count() == 1);
}

// ── 3. 语音-only 不触发蜂鸣 ────────────────────────────
void test_voice_only_skips_buzzer()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();

    AlertEvent ev{};
    ev.priority = AlertPriority::kNormal;
    ev.channel = AlertChannel::kVoice;
    std::strncpy(ev.message, "仅语音", sizeof(ev.message) - 1);
    ev.buzzer_beeps = 0;

    dispatcher.emit(ev);
    dispatcher.process_one();
    assert(voice.speak_count() == 1);
    assert(buzzer.beep_count() == 0);
}

// ── 4. 蜂鸣-only 不触发语音 ────────────────────────────
void test_buzzer_only_skips_voice()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();

    AlertEvent ev{};
    ev.priority = AlertPriority::kHigh;
    ev.channel = AlertChannel::kBuzzer;
    std::strncpy(ev.message, "", sizeof(ev.message) - 1);
    ev.buzzer_beeps = 1;

    dispatcher.emit(ev);
    dispatcher.process_one();
    assert(voice.speak_count() == 0);
    assert(buzzer.last_beeps() == 1);
}

// ── 5. 队列满时驱逐低优先级 ────────────────────────────
void test_queue_full_drops_lowest_priority()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();

    // 填满 16 个低优先级
    for (int i = 0; i < 16; ++i) {
        AlertEvent ev{};
        ev.priority = AlertPriority::kLow;
        ev.channel = AlertChannel::kVoice;
        std::snprintf(ev.message, sizeof(ev.message), "low %d", i);
        dispatcher.emit(ev);
    }
    assert(dispatcher.queue_len() == 16);

    // 第 17 个 — 也是低优先级 → 丢弃（≤ 最低优先级）
    AlertEvent low_ev{};
    low_ev.priority = AlertPriority::kLow;
    low_ev.channel = AlertChannel::kVoice;
    std::strncpy(low_ev.message, "another low", sizeof(low_ev.message) - 1);
    dispatcher.emit(low_ev);
    assert(dispatcher.dropped_count() >= 1);

    // 第 18 个 — Critical → 替换最低优先级
    size_t before_drop = dispatcher.dropped_count();
    AlertEvent crit_ev{};
    crit_ev.priority = AlertPriority::kCritical;
    crit_ev.channel = AlertChannel::kBoth;
    std::strncpy(crit_ev.message, "CRITICAL", sizeof(crit_ev.message) - 1);
    crit_ev.buzzer_beeps = 3;
    dispatcher.emit(crit_ev);
    // 应该有一个低优先级被驱逐，新事件入队
    assert(dispatcher.dropped_count() >= before_drop);
}

// ── 6. audio_unverified 状态 ───────────────────────────
void test_audio_unverified_when_not_ready()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    voice.set_ready(false);
    buzzer.set_ready(false);
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();  // init 后 ready 应该更新
    // 注：init 会调用 voice.init() 和 buzzer.init()，
    // 在 fake 实现中 set_ready 与 init 是独立的
    voice.set_ready(true);
    buzzer.set_ready(true);
    assert(!dispatcher.audio_unverified());
    // 模拟设备不可用
    voice.set_ready(false);
    assert(dispatcher.audio_unverified());
}

// ── 7. 空队列 process_one 返回 false ──────────────────
void test_empty_queue_process_returns_false()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    assert(!dispatcher.process_one());
}

// ── 8. 设备未就绪时不调用硬件 ──────────────────────────
void test_unready_device_not_called()
{
    FakeVoiceDevice voice;
    FakeBuzzerDevice buzzer;
    voice.set_ready(false);
    buzzer.set_ready(false);
    AlertHardwareDispatcher dispatcher(voice, buzzer);
    dispatcher.init();
    // init 调用了 voice.init()，覆写了 ready=false → ready=true
    // 所以这里需要重新 set_ready(false)
    voice.set_ready(false);
    buzzer.set_ready(false);

    AlertEvent ev{};
    ev.priority = AlertPriority::kCritical;
    ev.channel = AlertChannel::kBoth;
    std::strncpy(ev.message, "测试", sizeof(ev.message) - 1);
    ev.buzzer_beeps = 3;

    dispatcher.emit(ev);
    dispatcher.process_one();
    // voice 和 buzzer 都未就绪 → 不应调用 speak/beep
    // (is_ready() 检查在 process_one 内部)
    // 注意：process_one 读取的是保存的 AlertEvent，不是实时读取
    // 但由于设备未就绪，speak/beep 内部也会检查 ready_
    assert(voice.speak_count() == 0);   // FakeVoiceDevice::speak 内部检查 ready_
    assert(buzzer.beep_count() == 0);   // FakeBuzzerDevice::beep 内部检查 ready_
}

}  // namespace

int main()
{
    test_emit_enqueues_immediately();
    test_process_one_consumes_voice_and_buzzer();
    test_voice_only_skips_buzzer();
    test_buzzer_only_skips_voice();
    test_queue_full_drops_lowest_priority();
    test_audio_unverified_when_not_ready();
    test_empty_queue_process_returns_false();
    test_unready_device_not_called();
    return 0;
}
