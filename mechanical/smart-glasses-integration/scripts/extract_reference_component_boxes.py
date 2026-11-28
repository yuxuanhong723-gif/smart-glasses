#!/usr/bin/env python
"""提取完整参考装配体中各组件的装配坐标包围盒。"""

from __future__ import annotations

import json
import sys
from pathlib import Path


SOURCE = Path(r"D:\codex\projects\智能眼镜\mechanical\ar-glass-smart-glass SW\Final ARM ass.SLDASM")
PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def box_record(values):
    if not values:
        return None
    numbers = [float(value) * 1000.0 for value in values]
    return {
        "min_mm": [round(value, 6) for value in numbers[:3]],
        "max_mm": [round(value, 6) for value in numbers[3:]],
        "size_mm": [
            round(numbers[index + 3] - numbers[index], 6)
            for index in range(3)
        ],
        "center_mm": [
            round((numbers[index + 3] + numbers[index]) / 2.0, 6)
            for index in range(3)
        ],
    }


def main() -> int:
    session = SolidWorksSession(visible=True)
    model = session.open(str(SOURCE), read_only=True, silent=True)
    components = get_com_member(model, "GetComponents", False) or ()
    records = []
    for component in components:
        records.append(
            {
                "name": str(get_com_member(component, "Name2")),
                "path": str(get_com_member(component, "GetPathName")),
                "box": box_record(get_com_member(component, "GetBox", False, False)),
            }
        )
    output = PROJECT_DIR / "reference_component_boxes.json"
    output.write_text(
        json.dumps({"components": records}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(json.dumps(records, ensure_ascii=False, indent=2), flush=True)
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
