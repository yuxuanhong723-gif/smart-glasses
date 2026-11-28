#!/usr/bin/env python
"""在 jsonschema 包不可用时，对当前 VibeCAD schema 执行等价的关键字段校验。"""

from __future__ import annotations

import json
from pathlib import Path


PLAN = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration\design_plan.json")
REQUIRED = {
    "plan_version",
    "source_brief",
    "part_family",
    "parameters",
    "features",
    "operation_sequence",
    "assumptions",
    "risk_register",
    "review_plan",
}
PART_FAMILIES = {
    "cnc_mount",
    "connector_block",
    "bracket",
    "plate",
    "shaft",
    "enclosure",
    "assembly",
    "unknown",
}


def main() -> int:
    plan = json.loads(PLAN.read_text(encoding="utf-8"))
    missing = REQUIRED.difference(plan)
    assert not missing, f"缺少顶层字段: {sorted(missing)}"
    assert isinstance(plan["plan_version"], int) and plan["plan_version"] >= 1
    assert plan["part_family"] in PART_FAMILIES
    assert isinstance(plan["parameters"], dict)
    assert isinstance(plan["features"], list)
    assert isinstance(plan["operation_sequence"], list)
    assert isinstance(plan["assumptions"], list)
    assert isinstance(plan["risk_register"], list)

    for index, feature in enumerate(plan["features"]):
        for key in ("name", "type", "params", "required"):
            assert key in feature, f"features[{index}]缺少{key}"
        assert isinstance(feature["params"], dict)
        assert isinstance(feature["required"], bool)

    for index, risk in enumerate(plan["risk_register"]):
        assert "risk" in risk and "mitigation" in risk, f"risk_register[{index}]字段不完整"

    review = plan["review_plan"]
    for key in ("expected_outputs", "views", "checks"):
        assert key in review and isinstance(review[key], list), f"review_plan.{key}无效"

    print("design plan key-schema validation passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
