#!/usr/bin/env python
"""读取当前活动零件的实体名称和包围盒，不修改文件。"""

from __future__ import annotations

import json
import sys
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
OUTPUT = PROJECT_DIR / "docs" / "nosepad-v03" / "active_body_boxes.json"
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def main() -> int:
    session = SolidWorksSession(visible=True)
    model = get_com_member(session.sw, "ActiveDoc")
    if model is None or int(get_com_member(model, "GetType")) != 1:
        raise RuntimeError("当前活动文档不是零件")
    items = []
    for body in get_com_member(model, "GetBodies2", 0, False) or ():
        values = [float(v) * 1000.0 for v in get_com_member(body, "GetBodyBox")]
        items.append(
            {
                "name": str(getattr(body, "Name", "")),
                "min": [round(v, 6) for v in values[:3]],
                "max": [round(v, 6) for v in values[3:]],
                "size": [
                    round(values[i + 3] - values[i], 6)
                    for i in range(3)
                ],
            }
        )
    payload = {
        "title": str(get_com_member(model, "GetTitle")),
        "body_count": len(items),
        "bodies": items,
    }
    OUTPUT.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(json.dumps(payload, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
