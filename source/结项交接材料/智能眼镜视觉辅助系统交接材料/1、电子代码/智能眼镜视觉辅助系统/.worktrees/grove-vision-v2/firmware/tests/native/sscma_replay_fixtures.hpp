#pragma once

/// SSCMA INVOKE JSON 回放夹具集。
///
/// 覆盖正常场景和边缘情况，用于 V2 通信回放测试和完整管线验证。
/// 所有事件基于 SSCMA AT+INVOKE 协议：
///   {"type":1,"name":"INVOKE","code":0,"data":{"perf":[pre,inf,post],"boxes":[[x,y,w,h,score%,cat]]}}

namespace smart_glasses {
namespace sscma_fixtures {

// ── 正常场景 ────────────────────────────────────────────

/// 单行人检测 — 中等大小，中心区域
inline constexpr const char *single_pedestrian_center =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"count":1,"perf":[8,365,0],"boxes":[[110,10,100,220,85,0]]}})";

/// 单车辆检测 — 大框，右侧
inline constexpr const char *single_vehicle_right =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"count":1,"perf":[6,280,1],"boxes":[[180,20,130,200,78,1]]}})";

/// 单障碍物检测 — 大框，中心
inline constexpr const char *single_obstacle_center =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"count":1,"perf":[10,400,2],"boxes":[[60,15,200,210,72,2]]}})";

/// 多目标竞争 — 车辆(大)+行人(中)+障碍物(小)
inline constexpr const char *multi_target_competition =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"count":3,"perf":[12,520,4],"boxes":[[180,20,130,200,78,1],[110,50,80,160,65,0],[30,180,40,40,55,2]]}})";

/// 空检测结果 — V2 运行时无目标
inline constexpr const char *empty_detection =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,250,0],"boxes":[]}})";

/// 高密度场景 — 6 个行人/车辆混合（接近 kMaxVisionDetections=16 但未超）
inline constexpr const char *dense_six_targets =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"count":6,"perf":[15,620,6],"boxes":[[10,100,50,80,60,0],[70,90,55,85,55,0],[130,20,80,180,90,1],[210,100,60,90,65,0],[150,150,70,80,50,2],[40,30,90,170,85,1]]}})";

// ── 边界场景 ────────────────────────────────────────────

/// 置信度边界 — score=0 (理论上不应出现，但协议允许)
inline constexpr const char *zero_confidence =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[5,100,1],"boxes":[[50,50,100,100,0,0]]}})";

/// 置信度边界 — score=100 (满分)
inline constexpr const char *full_confidence =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[5,100,1],"boxes":[[50,50,100,100,100,1]]}})";

/// 极小框 — 1×1 像素（合法但 score 会很低）
inline constexpr const char *one_pixel_box =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[2,50,0],"boxes":[[100,100,1,1,30,2]]}})";

/// 满屏框 — 320×240（合法）
inline constexpr const char *fullscreen_box =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[10,400,3],"boxes":[[0,0,320,240,95,1]]}})";

/// 边界坐标 — 框在角落
inline constexpr const char *corner_box =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[5,200,1],"boxes":[[0,0,30,40,50,0],[290,200,30,40,45,2]]}})";

/// 性能极值 — 推理时间接近 0
inline constexpr const char *near_zero_perf =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[0,1,0],"boxes":[[100,100,50,60,70,1]]}})";

// ── 异常/边缘负载 ──────────────────────────────────────

/// 非法类别 — category=5
inline constexpr const char *invalid_category_5 =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,100,1],"boxes":[[50,50,100,100,80,5]]}})";

/// 非法类别 — category=-1
inline constexpr const char *invalid_category_neg =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,100,1],"boxes":[[50,50,100,100,80,-1]]}})";

/// 零宽度框 — width=0
inline constexpr const char *zero_width_box =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,100,1],"boxes":[[50,50,0,80,60,0]]}})";

/// 负坐标框 — x=-10
inline constexpr const char *negative_x_box =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,100,1],"boxes":[[-10,50,100,80,60,0]]}})";

/// score 超范围 — score=150 (>100%)
inline constexpr const char *score_over_range =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[3,100,1],"boxes":[[50,50,100,100,150,1]]}})";

/// NaN perf 值
inline constexpr const char *nan_perf =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[0,0,0],"boxes":[[50,50,100,100,80,0]]}})";

// ── 格式损坏 ────────────────────────────────────────────

/// JSON 截断 — 缺少闭合括号
inline constexpr const char *truncated_json =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3],"boxes":[[1,2,3,4)";

/// 不是 INVOKE 事件 — name=SAMPLE
inline constexpr const char *not_invoke_event =
    R"({"type":1,"name":"SAMPLE","code":0,"data":{"perf":[1,2,3],"boxes":[]}})";

/// code 非零 — 错误响应
inline constexpr const char *error_code =
    R"({"type":1,"name":"INVOKE","code":-1,"data":{"perf":[0,0,0],"boxes":[]}})";

/// 缺少 boxes 字段
inline constexpr const char *missing_boxes =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[1,2,3]}})";

/// 缺少 perf 字段
inline constexpr const char *missing_perf =
    R"({"type":1,"name":"INVOKE","code":0,"data":{"boxes":[[1,2,3,4,50,0]]}})";

/// 空字符串
inline constexpr const char *empty_payload = "";

/// 二进制垃圾
inline constexpr const char *binary_garbage = "\x00\x01\x02\xFF\xFE";

/// 极长 payload — 32000 字节但不是有效 JSON
/// (不直接内联，在测试中动态构建)

// ── 连续回放序列（含时间变化） ──────────────────────────

/// 场景 A：逐渐接近的行人 (3 帧稳定后触发 kImmediate)
inline constexpr const char *approaching_pedestrian[3] = {
    // 帧 1: 中框 (60×80), center
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[8,300,1],"boxes":[[130,100,60,80,70,0]]}})",
    // 帧 2: 稍大 (80×120)
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[8,310,1],"boxes":[[120,70,80,120,75,0]]}})",
    // 帧 3: 大框 (180×200), center → kImmediate
    R"({"type":1,"name":"INVOKE","code":0,"data":{"perf":[9,320,2],"boxes":[[70,10,180,200,88,0]]}})",
};

/// 场景 B：车辆从左到右经过

/// 场景 C：多目标 — 前方车辆很近 + 左侧行人接近

}  // namespace sscma_fixtures
}  // namespace smart_glasses
