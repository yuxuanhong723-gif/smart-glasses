#!/usr/bin/env python3
"""
原始 INVOKE JSON 日志 → C++ 测试夹具代码转换器。

用法:
    py scripts/invoke_to_fixture.py path/to/invoke_20260725_001.json

输出:
    可直接嵌入 test_v2_replay_e2e.cpp 的 C++ 字符串和 assert。
"""

import json
import sys
from pathlib import Path


def load_json(path: str) -> dict:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def extract_boxes(data: dict) -> list[list[int]]:
    """从解析后的 JSON 提取 boxes 数组。"""
    try:
        boxes = data["parsed"]["boxes"]
    except KeyError:
        # 尝试原始 JSON 结构
        boxes = data.get("data", {}).get("boxes", [])
    return boxes


def extract_perf(data: dict) -> list[int]:
    try:
        perf = data["parsed"]["perf"]
    except KeyError:
        perf = data.get("data", {}).get("perf", [0, 0, 0])
    return perf


def cpp_string(literal: str) -> str:
    """C++ raw string literal 转义。"""
    return f'"{literal}"'


def main():
    if len(sys.argv) < 2:
        print("用法: py invoke_to_fixture.py <json_path>")
        sys.exit(1)

    path = Path(sys.argv[1])
    if not path.exists():
        print(f"文件不存在: {path}")
        sys.exit(1)

    data = load_json(str(path))
    meta = data.get("meta", {})

    # 提取原始 event JSON（优先用 parsed 重建）
    boxes = extract_boxes(data)
    perf = extract_perf(data)

    # 重建标准 event 字符串
    event = {
        "type": 1,
        "name": "INVOKE",
        "code": 0,
        "data": {
            "count": len(boxes),
            "perf": perf,
            "boxes": boxes,
        },
    }
    event_str = json.dumps(event, separators=(",", ":"))

    # 输出 C++ 夹具代码
    print("// ── 自动生成自:", path.name, "──")
    if meta:
        print(f"// 场景: {meta.get('scene', 'N/A')}")
        print(f"// 模型: {meta.get('model_name', 'N/A')}")
        print(f"// 运输层: {meta.get('transport', 'N/A')}")
    print()
    print("void test_scene()")
    print("{")
    print("    PipelineFixture f;")
    print()
    print('    constexpr const char *event = R"(')
    print(event_str)
    print(')";')
    print()
    print("    assert(f.feed(event, 1000));")
    print("    const auto &latest = f.cache.latest();")
    print(f"    assert(latest.detection_count == {len(boxes)});")
    if perf:
        print(f"    assert(latest.perf.preprocess_ms == {perf[0]});")
        print(f"    assert(latest.perf.inference_ms == {perf[1]});")
        print(f"    assert(latest.perf.postprocess_ms == {perf[2]});")
    for i, box in enumerate(boxes):
        score = box[4] / 100.0
        target = box[5] if len(box) > 5 else 0
        print(f"    assert(latest.detections[{i}].x == {box[0]});")
        print(f"    assert(latest.detections[{i}].y == {box[1]});")
        print(f"    assert(latest.detections[{i}].w == {box[2]});")
        print(f"    assert(latest.detections[{i}].h == {box[3]});")
        print(f"    assert(latest.detections[{i}].score == {score}F);")
        print(f"    assert(latest.detections[{i}].category == {target});")
    if boxes:
        print()
        print("    // TODO: 根据实际场景添加风险引擎/提示预期的 assert")
    print("}")


if __name__ == "__main__":
    main()
