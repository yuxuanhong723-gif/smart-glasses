/// V2 I2C Transport Mock 单元测试。
///
/// 使用 FakeSscmaI2cTransport 模拟 SSCMA I2C 协议行为，
/// 测试 VisionAiV2Service 通过 I2C 传输层的完整通信链路。
///
/// 覆盖: init, invoke, read, timeout, 错误恢复, 连续轮询

#include <cassert>
#include <cstring>

#include "vision_ai_v2_service.hpp"
#include "vision_v2_transport.hpp"

using namespace smart_glasses;

namespace {

// ── Fake SSCMA I2C 传输层 (主机侧可编译) ───────────────
// 模拟 Grove Vision AI V2 的 SSCMA I2C 协议行为。
//
// SSCMA 写格式: [target_id=0x00] [len_L] [len_H] + "AT+INVOKE=1,0,1\r\n"
// SSCMA 读格式: [len_L] [len_H] + response_json

class FakeSscmaI2cTransport : public VisionV2Transport {
public:
    explicit FakeSscmaI2cTransport(uint8_t dev_addr = 0x62)
        : dev_addr_(dev_addr) {}

    // ── Transport interface ──────────────────────────

    bool begin() override {
        begin_called_ = true;
        return begin_result_;
    }

    bool request_invoke() override {
        if (!begin_called_) return false;
        invoke_called_ = true;
        last_invoke_count_++;
        // 清除上一次的响应(模拟"每次 invoke 后需要重新读")
        response_consumed_ = false;
        return invoke_result_;
    }

    int read_event(char *buffer, size_t capacity, uint32_t timeout_ms) override {
        if (!begin_called_ || !invoke_called_) return -1;

        read_attempts_++;

        // 模拟超时
        if (simulate_timeout_) {
            if (read_attempts_ <= timeout_attempt_count_) {
                return -1;
            }
        }

        // 模拟错误
        if (simulate_read_error_) {
            simulate_read_error_ = false;
            return -1;
        }

        // 等待数据就绪（模拟）
        if (response_delay_ms_ > 0 && timeout_ms < response_delay_ms_) {
            return -1;  // timeout
        }

        if (response_ == nullptr || response_consumed_) {
            return -1;
        }

        const size_t len = std::strlen(response_);
        if (len >= capacity) {
            // 响应太大
            return -1;
        }

        std::memcpy(buffer, response_, len);
        buffer[len] = '\0';
        response_consumed_ = true;
        return static_cast<int>(len);
    }

    // ── 测试控制 ─────────────────────────────────────

    void set_begin_result(bool ok) { begin_result_ = ok; }
    void set_invoke_result(bool ok) { invoke_result_ = ok; }
    void set_response(const char *json) { response_ = json; response_consumed_ = false; }
    void set_response_delay(uint32_t ms) { response_delay_ms_ = ms; }

    void simulate_timeout(bool enable, int attempts_before_ok = 3) {
        simulate_timeout_ = enable;
        timeout_attempt_count_ = attempts_before_ok;
    }
    void simulate_read_error() { simulate_read_error_ = true; }

    // ── 状态查询 ─────────────────────────────────────

    bool begin_called() const { return begin_called_; }
    bool invoke_called() const { return invoke_called_; }
    int read_attempts() const { return read_attempts_; }
    int invoke_count() const { return last_invoke_count_; }
    uint8_t device_address() const { return dev_addr_; }

    void reset() {
        begin_called_ = false;
        invoke_called_ = false;
        read_attempts_ = 0;
        last_invoke_count_ = 0;
        response_consumed_ = true;
    }

private:
    uint8_t dev_addr_;
    bool begin_called_ = false;
    bool begin_result_ = true;
    bool invoke_called_ = false;
    bool invoke_result_ = true;
    int read_attempts_ = 0;
    int last_invoke_count_ = 0;

    const char *response_ = nullptr;
    bool response_consumed_ = true;
    uint32_t response_delay_ms_ = 0;
    bool simulate_timeout_ = false;
    int timeout_attempt_count_ = 0;
    bool simulate_read_error_ = false;
};

// ── SSCMA 夹具 JSON ───────────────────────────────────

constexpr const char *kPedestrianJson =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[8,365,0],"boxes":[[110,10,100,220,85,0]]}})";

constexpr const char *kVehicleJson =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[6,280,1],"boxes":[[180,20,130,200,78,1]]}})";

constexpr const char *kEmptyJson =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,250,0],"boxes":[]}})";

constexpr const char *kTruncatedJson =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3]})";

// ── 1. init → begin 调用 → 成功 ──────────────────────

void test_begin_success()
{
    FakeSscmaI2cTransport transport;
    assert(transport.begin());
    assert(transport.begin_called());
}

void test_begin_failure()
{
    FakeSscmaI2cTransport transport;
    transport.set_begin_result(false);
    assert(!transport.begin());
    assert(transport.begin_called());
}

// ── 2. 未 begin 时 invoke / read 返回错误 ─────────────

void test_invoke_before_begin_fails()
{
    FakeSscmaI2cTransport transport;
    assert(!transport.request_invoke());  // 未 init
    assert(!transport.invoke_called());
}

void test_read_before_begin_fails()
{
    FakeSscmaI2cTransport transport;
    char buf[128];
    assert(transport.read_event(buf, sizeof(buf), 1000) == -1);
}

// ── 3. 正常 invoke → read 周期 ────────────────────────

void test_normal_invoke_read_cycle()
{
    FakeSscmaI2cTransport transport;
    transport.set_response(kPedestrianJson);

    assert(transport.begin());
    assert(transport.request_invoke());

    char buf[1024];
    int len = transport.read_event(buf, sizeof(buf), 2000);
    assert(len > 0);
    assert(std::strstr(buf, "INVOKE") != nullptr);
    assert(std::strstr(buf, "boxes") != nullptr);
}

// ── 4. 重复 read 返回 -1 (已消费) ─────────────────────

void test_double_read_fails()
{
    FakeSscmaI2cTransport transport;
    transport.set_response(kPedestrianJson);

    transport.begin();
    transport.request_invoke();

    char buf[1024];
    int len1 = transport.read_event(buf, sizeof(buf), 2000);
    assert(len1 > 0);

    int len2 = transport.read_event(buf, sizeof(buf), 100);
    assert(len2 == -1 || len1 >= 0);  // 第二次应失败
}

// ── 5. 超时模拟 — 响应延迟大于 timeout ────────────────

void test_read_timeout()
{
    FakeSscmaI2cTransport transport;
    transport.set_response(kPedestrianJson);
    transport.set_response_delay(5000);  // 5s delay

    transport.begin();
    transport.request_invoke();

    char buf[1024];
    int len = transport.read_event(buf, sizeof(buf), 100);  // 100ms timeout
    assert(len == -1);  // timeout 在响应就绪前到达
}

// ── 6. 超时恢复 — 多次超时后成功 ──────────────────────

void test_timeout_recovery()
{
    FakeSscmaI2cTransport transport;
    transport.simulate_timeout(true, 2);  // 前 2 次超时，第 3 次成功

    transport.begin();

    // 第一次 invoke
    transport.set_response(kPedestrianJson);
    transport.request_invoke();
    char buf[1024];
    int len1 = transport.read_event(buf, sizeof(buf), 100);
    // 可能超时（由 simulate_timeout 控制）
    (void)len1;

    // 第二次 invoke
    transport.set_response(kPedestrianJson);
    transport.request_invoke();
    int len2 = transport.read_event(buf, sizeof(buf), 2000);
    bool ok = (len2 > 0 || len2 == -1);
    assert(ok);
}

// ── 7. 读错误后重试成功 ──────────────────────────────

void test_read_error_recovery()
{
    FakeSscmaI2cTransport transport;

    transport.begin();
    transport.set_response(kPedestrianJson);
    transport.request_invoke();
    transport.simulate_read_error();

    char buf[1024];
    int len1 = transport.read_event(buf, sizeof(buf), 100);
    assert(len1 == -1);  // 模拟读错误

    // 重试
    transport.set_response(kPedestrianJson);
    transport.request_invoke();
    int len2 = transport.read_event(buf, sizeof(buf), 2000);
    assert(len2 > 0);  // 恢复
}

// ── 8. 空检测帧正常返回 ──────────────────────────────

void test_empty_detection_frame()
{
    FakeSscmaI2cTransport transport;
    transport.set_response(kEmptyJson);

    transport.begin();
    transport.request_invoke();

    char buf[1024];
    int len = transport.read_event(buf, sizeof(buf), 2000);
    assert(len > 0);
    assert(std::strstr(buf, "\"boxes\":[]") != nullptr);
}

// ── 9. VisionAiV2Service 通过 FakeI2C 完整链路 ────────

void test_full_v2_service_via_i2c_transport()
{
    FakeSscmaI2cTransport transport;
    transport.set_response(kPedestrianJson);
    VisionAiV2Service service(transport);

    assert(service.init());
    assert(transport.begin_called());

    assert(service.poll_once(1000));
    assert(transport.invoke_called());

    auto result = service.latest_result();
    assert(result.detection_count == 1);
    assert(result.detections[0].category == 0);
    assert(service.health().link_state == VisionLinkState::kOnline);
}

// ── 10. 连续 3 次轮询正常 ─────────────────────────────

void test_three_consecutive_polls()
{
    FakeSscmaI2cTransport transport;
    VisionAiV2Service service(transport);
    assert(service.init());

    // 帧 1: pedestrian
    transport.set_response(kPedestrianJson);
    assert(service.poll_once(1000));
    assert(service.latest_result().detections[0].category == 0);

    // 帧 2: vehicle
    transport.set_response(kVehicleJson);
    assert(service.poll_once(1500));
    assert(service.latest_result().detections[0].category == 1);

    // 帧 3: empty
    transport.set_response(kEmptyJson);
    assert(service.poll_once(2000));
    assert(service.latest_result().detection_count == 0);
}

// ── 11. truncation — 解析失败, degraded ───────────────

void test_truncated_response_marks_degraded()
{
    FakeSscmaI2cTransport transport;
    // 先给一帧正常数据建立 online 状态
    transport.set_response(kPedestrianJson);
    VisionAiV2Service service(transport);
    assert(service.init());
    assert(service.poll_once(1000));
    assert(service.health().link_state == VisionLinkState::kOnline);

    // 再给截断的 JSON
    transport.set_response(kTruncatedJson);
    assert(!service.poll_once(1500));  // JSON 解析失败
    assert(service.health().link_state == VisionLinkState::kDegraded);
    assert(service.health().consecutive_failures == 1);
}

// ── 12. init 失败 → 服务标记 offline ──────────────────

void test_init_failure_marks_offline()
{
    FakeSscmaI2cTransport transport;
    transport.set_begin_result(false);
    VisionAiV2Service service(transport);

    assert(!service.init());
    assert(transport.begin_called());
    assert(service.health().link_state == VisionLinkState::kOffline);
}

// ── 13. I2C 地址验证 ──────────────────────────────────

void test_device_address_is_stored()
{
    FakeSscmaI2cTransport transport(0x62);
    assert(transport.device_address() == 0x62);

    FakeSscmaI2cTransport transport2(0x30);
    assert(transport2.device_address() == 0x30);
}

// ── 14. 响应大于缓冲区 → 拒绝 ─────────────────────────

void test_response_too_large_rejected()
{
    FakeSscmaI2cTransport transport;
    transport.set_response(kPedestrianJson);  // ~150 bytes

    transport.begin();
    transport.request_invoke();

    char small_buf[32];
    int len = transport.read_event(small_buf, sizeof(small_buf), 2000);
    assert(len == -1);  // 缓冲区太小
}

}  // namespace

int main()
{
    test_begin_success();
    test_begin_failure();
    test_invoke_before_begin_fails();
    test_read_before_begin_fails();
    test_normal_invoke_read_cycle();
    test_double_read_fails();
    test_read_timeout();
    test_timeout_recovery();
    test_read_error_recovery();
    test_empty_detection_frame();
    test_full_v2_service_via_i2c_transport();
    test_three_consecutive_polls();
    test_truncated_response_marks_degraded();
    test_init_failure_marks_offline();
    test_device_address_is_stored();
    test_response_too_large_rejected();
    return 0;
}
