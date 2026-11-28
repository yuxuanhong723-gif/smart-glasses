#include <cassert>
#include <cstring>

#include "vision_v2_protocol.hpp"

namespace {

void test_documented_invoke_event_is_normalized()
{
    constexpr const char *event = R"({
      "type": 1,
      "name": "INVOKE",
      "code": 0,
      "data": {
        "count": 8,
        "perf": [8, 365, 0],
        "boxes": [[87, 83, 77, 65, 70, 0]]
      }
    })";

    smart_glasses::VisionResult result{};
    assert(smart_glasses::parse_v2_invoke_event(event, std::strlen(event), &result));
    assert(result.perf.preprocess_ms == 8);
    assert(result.perf.inference_ms == 365);
    assert(result.perf.postprocess_ms == 0);
    assert(result.detection_count == 1);
    assert(result.detections[0].x == 87);
    assert(result.detections[0].width == 77);
    assert(result.detections[0].score == 0.70F);
    assert(result.detections[0].category == 0);
}

void test_empty_boxes_are_a_valid_result()
{
    constexpr const char *event =
        R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3],"boxes":[]}})";
    smart_glasses::VisionResult result{};
    assert(smart_glasses::parse_v2_invoke_event(event, std::strlen(event), &result));
    assert(result.detection_count == 0);
}

void test_rejects_wrong_event_and_truncated_payload()
{
    constexpr const char *wrong_name =
        R"({"type":1,"name":"SAMPLE","code":0,"data":{"perf":[1,2,3],"boxes":[]}})";
    constexpr const char *truncated =
        R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3],"boxes":[[1,2])";
    smart_glasses::VisionResult result{};
    assert(!smart_glasses::parse_v2_invoke_event(wrong_name, std::strlen(wrong_name), &result));
    assert(!smart_glasses::parse_v2_invoke_event(truncated, std::strlen(truncated), &result));
}

void test_rejects_oversized_box_list()
{
    constexpr const char *event =
        R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3],"boxes":[[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0],[1,2,3,4,50,0]]}})";
    smart_glasses::VisionResult result{};
    assert(!smart_glasses::parse_v2_invoke_event(event, std::strlen(event), &result));
}

}  // namespace

int main()
{
    test_documented_invoke_event_is_normalized();
    test_empty_boxes_are_a_valid_result();
    test_rejects_wrong_event_and_truncated_payload();
    test_rejects_oversized_box_list();
    return 0;
}
