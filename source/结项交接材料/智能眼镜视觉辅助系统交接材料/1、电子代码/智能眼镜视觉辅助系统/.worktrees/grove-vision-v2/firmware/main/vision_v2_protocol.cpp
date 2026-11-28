// ─────────────────────────────────────────────────────────────
// vision_v2_protocol.cpp — SSCMA INVOKE 协议解析（实现）
//
// 设计要点：
//   1. 不依赖完整 JSON 库，采用手写轻量扫描器（Cursor + strtod），
//      只关心 INVOKE 事件中的 "code" / "perf" / "boxes" 三个字段。
//   2. 所有数值都做有限性与范围校验，非法数据一律返回 false，
//      由上层决定如何计入失败统计（见 VisionAiV2Service）。
//   3. score 从协议百分比(0~100)换算为 0.0~1.0 的浮点置信度，
//      与缓存层/风险引擎的阈值口径保持一致。
//   4. 纯函数实现：不持有全局状态，线程安全，可在任意上下文调用。
// ─────────────────────────────────────────────────────────────

#include "vision_v2_protocol.hpp"

#include <cmath>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

namespace smart_glasses {
namespace {

/// 轻量 JSON 扫描器（匿名命名空间，仅本翻译单元使用）。
///
/// 维护一份字符串输入与游标位置，提供三种原语：
/// skip_whitespace / consume / number，供 perf、boxes 数组解析复用。
/// 不做完整 JSON 语法支持——只解析本项目协议关心的扁平结构。
class Cursor {
public:
    explicit Cursor(std::string input) : input_(std::move(input)) {}

    /// 跳过当前位置起的所有空白字符（空格/制表/回车/换行）。
    void skip_whitespace()
    {
        while (position_ < input_.size()) {
            const char current = input_[position_];
            if (current != ' ' && current != '\t' && current != '\r' && current != '\n') {
                break;
            }
            ++position_;
        }
    }

    /// 尝试消费一个预期字符：先跳过空白，若当前字符匹配则前进游标。
    /// 成功返回 true，失败返回 false（游标不变）。
    bool consume(char expected)
    {
        skip_whitespace();
        if (position_ >= input_.size() || input_[position_] != expected) {
            return false;
        }
        ++position_;
        return true;
    }

    /// 尝试从当前位置读取一个有限 double。
    /// 通过 strtod 解析，成功则把游标推进到数值末尾并返回 true；
    /// 解析不出数值或结果为 NaN/∞ 则返回 false（游标不变）。
    bool number(double *out)
    {
        skip_whitespace();
        if (position_ >= input_.size()) {
            return false;
        }
        const char *begin = input_.c_str() + position_;
        char *end = nullptr;
        const double value = std::strtod(begin, &end);
        // end == begin 表示一个字符都没解析到（不是数字）；
        // 非有限值（NaN/±Inf）无意义，一律拒绝。
        if (end == begin || !std::isfinite(value)) {
            return false;
        }
        position_ = static_cast<size_t>(end - input_.c_str());
        *out = value;
        return true;
    }

private:
    std::string input_;   // 待解析文本（子串视图，随游标移动）
    size_t position_ = 0; // 当前游标位置
};

/// 校验 double 是否为 int 范围内的整数值，若是则写入 out。
/// 用于把协议中的整数型字段（坐标/宽高/类别）安全地转为 int，
/// 避免浮点精度或溢出导致的越界。
bool is_integral_in_range(double value, int *out)
{
    if (!std::isfinite(value) || std::floor(value) != value
        || value < static_cast<double>(std::numeric_limits<int>::min())
        || value > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    *out = static_cast<int>(value);
    return true;
}

/// 在 JSON 中查找 "key": 后紧跟的一个数值。
/// 仅用于顶层扁平字段（本项目只用于 "code"）。
bool parse_key_number(const std::string &json, const char *key, double *out)
{
    const size_t key_position = json.find(key);
    if (key_position == std::string::npos) {
        return false;
    }
    const size_t colon = json.find(':', key_position + std::strlen(key));
    if (colon == std::string::npos) {
        return false;
    }
    Cursor cursor(json.substr(colon + 1));
    return cursor.number(out);
}

/// 解析 "perf": [preprocess_ms, inference_ms, postprocess_ms] 数组。
/// 三项都必须是 0~UINT32_MAX 的有限整数，否则整帧解析失败。
bool parse_perf(const std::string &json, VisionPerf *out)
{
    const size_t key_position = json.find("\"perf\"");
    if (key_position == std::string::npos) {
        return false;
    }
    const size_t opening_bracket = json.find('[', key_position);
    if (opening_bracket == std::string::npos) {
        return false;
    }
    // 从 '[' 处切出子串，交给 Cursor 顺序消费三个数值
    Cursor cursor(json.substr(opening_bracket));
    double values[3]{};
    if (!cursor.consume('[')) {
        return false;
    }
    for (size_t i = 0; i < 3; ++i) {
        if (!cursor.number(&values[i]) || !std::isfinite(values[i])
            || std::floor(values[i]) != values[i]) {
            return false;
        }
        // 毫秒耗时不允许为负，也不允许超过 uint32 上限
        if (values[i] < 0 || values[i] > static_cast<double>(UINT32_MAX)) {
            return false;
        }
        if (i < 2 && !cursor.consume(',')) {
            return false;
        }
    }
    if (!cursor.consume(']')) {
        return false;
    }
    out->preprocess_ms = static_cast<uint32_t>(values[0]);
    out->inference_ms = static_cast<uint32_t>(values[1]);
    out->postprocess_ms = static_cast<uint32_t>(values[2]);
    return true;
}

/// 解析 "boxes": [[x,y,w,h,score,target], ...] 数组。
/// 每个框 6 个数值：前 4 个坐标类整数 + 百分比分数 + 类别索引。
/// 逐框写入 out->detections，超过 kMaxVisionDetections 即整帧失败。
bool parse_boxes(const std::string &json, VisionResult *out)
{
    const size_t key_position = json.find("\"boxes\"");
    if (key_position == std::string::npos) {
        return false;
    }
    const size_t opening_bracket = json.find('[', key_position);
    if (opening_bracket == std::string::npos) {
        return false;
    }
    Cursor cursor(json.substr(opening_bracket));
    if (!cursor.consume('[')) {
        return false;
    }
    // 循环消费每个 [x,y,w,h,score,target]；遇到外层 ']' 表示解析完成
    while (true) {
        cursor.skip_whitespace();
        // 空数组或遍历完最后一个框后的收尾 ']'
        if (cursor.consume(']')) {
            return true;
        }
        // 框数超上限或下一项不是 '[' → 结构非法
        if (out->detection_count >= kMaxVisionDetections || !cursor.consume('[')) {
            return false;
        }

        double values[6]{};
        for (size_t i = 0; i < 6; ++i) {
            if (!cursor.number(&values[i])) {
                return false;
            }
            if (i < 5 && !cursor.consume(',')) {
                return false;
            }
        }
        if (!cursor.consume(']')) {
            return false;
        }

        VisionDetection detection{};
        // 坐标/宽高/类别必须是合法的 int；分数必须是 0~100 的百分比
        if (!is_integral_in_range(values[0], &detection.x)
            || !is_integral_in_range(values[1], &detection.y)
            || !is_integral_in_range(values[2], &detection.width)
            || !is_integral_in_range(values[3], &detection.height)
            || !is_integral_in_range(values[5], &detection.category)
            || values[4] < 0.0 || values[4] > 100.0) {
            return false;
        }
        // 协议分数是 0~100 百分比，换算为 0.0~1.0 置信度
        detection.score = static_cast<float>(values[4] / 100.0);
        out->detections[out->detection_count++] = detection;

        // 框之间以 ',' 分隔；若直接遇到 ']' 表示这是最后一个框
        cursor.skip_whitespace();
        if (cursor.consume(']')) {
            return true;
        }
        if (!cursor.consume(',')) {
            return false;
        }
    }
}

}  // namespace

/// 解析 SSCMA 异步 AT+INVOKE JSON 事件（公开入口）。
///
/// 校验顺序：
///   1. 参数有效性（非空指针、非空负载）
///   2. 事件身份（必须同时出现 "name" 与 "INVOKE"，排除其他类型消息）
///   3. 命令码 code 必须为 0（SSCMA 约定 0 表示成功）
///   4. 解析 "perf" 与 "boxes"，两者缺一不可
/// 任一步失败均返回 false，不写 out_result，保证调用方拿到的是干净状态。
bool parse_v2_invoke_event(const char *payload, size_t payload_size, VisionResult *out_result)
{
    if (payload == nullptr || out_result == nullptr || payload_size == 0) {
        return false;
    }

    // 用 (payload, payload_size) 构造，避免依赖文本以 '\0' 结尾
    const std::string json(payload, payload_size);
    // 身份校验：INVOKE 事件同时携带 "name" 字段与 "INVOKE" 标志
    if (json.find("\"name\"") == std::string::npos || json.find("\"INVOKE\"") == std::string::npos) {
        return false;
    }

    // 命令码校验：code != 0 视为错误响应
    double code = 0;
    if (!parse_key_number(json, "\"code\"", &code) || code != 0.0) {
        return false;
    }

    // 先解析到局部变量 parsed，全部成功后一次性写出，
    // 避免部分成功时污染 out_result 的既有内容
    VisionResult parsed{};
    if (!parse_perf(json, &parsed.perf) || !parse_boxes(json, &parsed)) {
        return false;
    }
    *out_result = parsed;
    return true;
}

}  // namespace smart_glasses
