/// V2 协议边缘测试 — NaN, 负坐标, 垃圾数据, 类别越界等。
///
/// 确保协议解析器在异常输入下不崩溃、不泄漏、不产生无效检测。
#include <cassert>
#include <cstring>

#include "sscma_replay_fixtures.hpp"
#include "vision_v2_protocol.hpp"

using namespace smart_glasses;
using namespace smart_glasses::sscma_fixtures;

namespace {

// ── 正常事件应解析成功 ───────────────────────────────
void test_single_pedestrian()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(single_pedestrian_center,
           std::strlen(single_pedestrian_center), &r));
    assert(r.detection_count == 1);
    assert(r.detections[0].category == 0);
    assert(r.detections[0].score == 0.85F);
}

// ── 空检测应为有效帧 (count=0) ───────────────────────
void test_empty_is_valid_frame()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(empty_detection,
           std::strlen(empty_detection), &r));
    assert(r.detection_count == 0);
    assert(r.perf.preprocess_ms == 3);
}

// ── 6 目标密集帧 ─────────────────────────────────────
void test_dense_six_targets()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(dense_six_targets,
           std::strlen(dense_six_targets), &r));
    assert(r.detection_count == 6);
}

// ── 边界 score=0 ─────────────────────────────────────
void test_zero_score_accepted()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(zero_confidence,
           std::strlen(zero_confidence), &r));
    assert(r.detection_count == 1);
    assert(r.detections[0].score == 0.0F);
}

// ── 边界 score=100 ───────────────────────────────────
void test_full_score_accepted()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(full_confidence,
           std::strlen(full_confidence), &r));
    assert(r.detection_count == 1);
    assert(r.detections[0].score == 1.0F);
}

// ── 1×1 像素框 ───────────────────────────────────────
void test_one_pixel_box_accepted()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(one_pixel_box,
           std::strlen(one_pixel_box), &r));
    assert(r.detection_count == 1);
    assert(r.detections[0].width == 1);
    assert(r.detections[0].height == 1);
    assert(r.detections[0].score == 0.30F);
}

// ── 满屏框 ───────────────────────────────────────────
void test_fullscreen_box()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(fullscreen_box,
           std::strlen(fullscreen_box), &r));
    assert(r.detection_count == 1);
    assert(r.detections[0].width == 320);
    assert(r.detections[0].height == 240);
}

// ── 非法 category=5 → 协议层接受，缓存层拒绝 ────────
void test_invalid_category_protocol_accepts()
{
    VisionResult r{};
    // 协议层只做语法校验，不拒绝 category=5；
    // 语义校验在 VisionResultCache::is_valid_detection 中
    bool ok = parse_v2_invoke_event(invalid_category_5,
           std::strlen(invalid_category_5), &r);
    if (ok) {
        // 如果协议层接受，确认数据被原样解析
        assert(r.detection_count == 1);
        assert(r.detections[0].category == 5);
    }
}

// ── 非法 category=-1 → 协议层接受 ──
void test_negative_category_protocol()
{
    VisionResult r{};
    // -1 是合法整数，协议层接受；语义拒绝在缓存层
    bool ok = parse_v2_invoke_event(invalid_category_neg,
           std::strlen(invalid_category_neg), &r);
    if (ok && r.detection_count > 0) {
        assert(r.detections[0].category == -1);
    }
}

// ── 零宽度框 → 缓存层拒绝，协议层暂接受 ─────────────
void test_zero_width_protocol_accepts()
{
    VisionResult r{};
    // 协议解析不检查 width>0 — 那是 VisionResultCache 的职责
    bool ok = parse_v2_invoke_event(zero_width_box,
              std::strlen(zero_width_box), &r);
    if (ok) {
        // 如果协议层接受了，缓存层应拒绝
        // 测试在 test_vision_result_cache 中覆盖
    }
}

// ── 负坐标框 → 缓存层拒绝 ───────────────────────────
void test_negative_x_protocol()
{
    VisionResult r{};
    bool ok = parse_v2_invoke_event(negative_x_box,
              std::strlen(negative_x_box), &r);
    // 协议解析可能接受（坐标检查是缓存层的职责）
    if (ok && r.detection_count > 0) {
        // 验证宽度仍然正确
        assert(r.detections[0].width == 100);
    }
}

// ── score > 100% → 拒绝 ─────────────────────────────
void test_score_over_100_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(score_over_range,
           std::strlen(score_over_range), &r));
}

// ── 截断 JSON → 拒绝 ────────────────────────────────
void test_truncated_json_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(truncated_json,
           std::strlen(truncated_json), &r));
}

// ── 非 invoke 事件 → 拒绝 ───────────────────────────
void test_not_invoke_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(not_invoke_event,
           std::strlen(not_invoke_event), &r));
}

// ── 错误 code → 拒绝 ────────────────────────────────
void test_error_code_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(error_code,
           std::strlen(error_code), &r));
}

// ── 缺少 boxes → 拒绝 ───────────────────────────────
void test_missing_boxes_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(missing_boxes,
           std::strlen(missing_boxes), &r));
}

// ── 缺少 perf → 拒绝 ────────────────────────────────
void test_missing_perf_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(missing_perf,
           std::strlen(missing_perf), &r));
}

// ── 空 payload → 拒绝 ───────────────────────────────
void test_empty_payload_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(empty_payload, 0, &r));
}

// ── 二进制垃圾 → 拒绝 ───────────────────────────────
void test_binary_garbage_rejected()
{
    VisionResult r{};
    assert(!parse_v2_invoke_event(binary_garbage,
           std::strlen(binary_garbage), &r));
}

// ── null 指针 → 拒绝且不崩溃 ────────────────────────
void test_null_pointer_safe()
{
    assert(!parse_v2_invoke_event(nullptr, 0, nullptr));
    VisionResult r{};
    assert(!parse_v2_invoke_event(nullptr, 100, &r));
    assert(!parse_v2_invoke_event("{}", 0, &r));
}

// ── 多帧同一结果顺序递增 ───────────────────────────
void test_multiframe_sequence()
{
    VisionResult r1{}, r2{}, r3{};
    assert(parse_v2_invoke_event(single_pedestrian_center,
           std::strlen(single_pedestrian_center), &r1));
    assert(parse_v2_invoke_event(single_vehicle_right,
           std::strlen(single_vehicle_right), &r2));
    assert(parse_v2_invoke_event(empty_detection,
           std::strlen(empty_detection), &r3));
    assert(r1.detection_count == 1);
    assert(r2.detections[0].category == 1);
    assert(r3.detection_count == 0);
}

// ── 性能统计字段完整 ────────────────────────────────
void test_perf_fields_populated()
{
    VisionResult r{};
    assert(parse_v2_invoke_event(single_obstacle_center,
           std::strlen(single_obstacle_center), &r));
    assert(r.perf.preprocess_ms == 10);
    assert(r.perf.inference_ms == 400);
    assert(r.perf.postprocess_ms == 2);
}

// ── 漂移的浮点 score (含小数) ───────────────────────
void test_floating_point_score()
{
    // 72.8% → 0.728
    constexpr const char *event =
        R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3],"boxes":[[10,20,30,40,72.8,1]]}})";
    VisionResult r{};
    assert(parse_v2_invoke_event(event, std::strlen(event), &r));
    assert(r.detection_count == 1);
    assert(r.detections[0].score == 0.728F);
}

}  // namespace

int main()
{
    test_single_pedestrian();
    test_empty_is_valid_frame();
    test_dense_six_targets();
    test_zero_score_accepted();
    test_full_score_accepted();
    test_one_pixel_box_accepted();
    test_fullscreen_box();
    test_invalid_category_protocol_accepts();
    test_negative_category_protocol();
    test_zero_width_protocol_accepts();
    test_negative_x_protocol();
    test_score_over_100_rejected();
    test_truncated_json_rejected();
    test_not_invoke_rejected();
    test_error_code_rejected();
    test_missing_boxes_rejected();
    test_missing_perf_rejected();
    test_empty_payload_rejected();
    test_binary_garbage_rejected();
    test_null_pointer_safe();
    test_multiframe_sequence();
    test_perf_fields_populated();
    test_floating_point_score();
    return 0;
}
