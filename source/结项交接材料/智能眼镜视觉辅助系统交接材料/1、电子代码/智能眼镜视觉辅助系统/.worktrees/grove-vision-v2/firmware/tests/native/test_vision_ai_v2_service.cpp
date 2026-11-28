#include <cassert>
#include <cstring>

#include "vision_ai_v2_service.hpp"

namespace {

class FakeTransport final : public smart_glasses::VisionV2Transport {
public:
    bool begin() override
    {
        ++begin_calls;
        return begin_result;
    }

    bool request_invoke() override
    {
        ++invoke_calls;
        return invoke_result;
    }

    int read_event(char *buffer, size_t capacity, uint32_t) override
    {
        if (event == nullptr) {
            return -1;
        }
        const size_t length = std::strlen(event);
        if (length >= capacity) {
            return -1;
        }
        std::memcpy(buffer, event, length);
        return static_cast<int>(length);
    }

    bool begin_result = true;
    bool invoke_result = true;
    const char *event = nullptr;
    int begin_calls = 0;
    int invoke_calls = 0;
};

constexpr const char *kSuccessEvent =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[2,12,1],"boxes":[[4,5,6,7,88,2]]}})";

void test_successful_poll_publishes_result_and_sets_online_health()
{
    FakeTransport transport;
    transport.event = kSuccessEvent;
    smart_glasses::VisionAiV2Service service(transport);

    assert(service.init());
    assert(service.poll_once(100));

    const smart_glasses::VisionResult result = service.latest_result();
    const smart_glasses::VisionHealth health = service.health();
    assert(transport.begin_calls == 1);
    assert(transport.invoke_calls == 1);
    assert(result.sequence == 1);
    assert(result.detection_count == 1);
    assert(result.detections[0].category == smart_glasses::kObstacle);
    assert(result.perf.transport_ms == 0);
    assert(health.link_state == smart_glasses::VisionLinkState::kOnline);
    assert(health.model_ready);
    assert(health.last_success_ms == 100);
    assert(health.consecutive_failures == 0);
}

void test_failed_poll_keeps_last_result_and_marks_service_degraded()
{
    FakeTransport transport;
    transport.event = kSuccessEvent;
    smart_glasses::VisionAiV2Service service(transport);
    assert(service.init());
    assert(service.poll_once(10));

    transport.event = "{truncated";
    assert(!service.poll_once(20));

    const smart_glasses::VisionResult result = service.latest_result();
    const smart_glasses::VisionHealth health = service.health();
    assert(result.sequence == 1);
    assert(result.timestamp_ms == 10);
    assert(health.link_state == smart_glasses::VisionLinkState::kDegraded);
    assert(health.model_ready);
    assert(health.consecutive_failures == 1);
}

void test_failed_initialization_is_offline_and_never_invokes()
{
    FakeTransport transport;
    transport.begin_result = false;
    smart_glasses::VisionAiV2Service service(transport);

    assert(!service.init());
    assert(!service.poll_once(10));
    assert(service.health().link_state == smart_glasses::VisionLinkState::kOffline);
    assert(transport.invoke_calls == 0);
}

}  // namespace

int main()
{
    test_successful_poll_publishes_result_and_sets_online_health();
    test_failed_poll_keeps_last_result_and_marks_service_degraded();
    test_failed_initialization_is_offline_and_never_invokes();
    return 0;
}
