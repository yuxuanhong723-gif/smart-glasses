#!/usr/bin/env python
"""读取源零件坐标边界和质心，用于后续安装舱定位。"""

from __future__ import annotations

import json
import sys
from pathlib import Path


MECHANICAL_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical")
PROJECT_DIR = MECHANICAL_DIR / "smart-glasses-integration"
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def to_mm(values):
    return [round(float(value) * 1000.0, 6) for value in values]


def main() -> int:
    session = SolidWorksSession(visible=True)
    results = []
    for source in (
        MECHANICAL_DIR / "frame.SLDPRT",
        MECHANICAL_DIR / "Right Arm.SLDPRT",
    ):
        model = session.open(str(source), read_only=True, silent=True)
        box = list(get_com_member(model, "GetPartBox", True))
        bodies = get_com_member(model, "GetBodies2", 0, False) or ()
        mass = list(get_com_member(model.Extension, "CreateMassProperty").CenterOfMass)
        results.append(
            {
                "file": str(source),
                "box_mm": {
                    "min": to_mm(box[:3]),
                    "max": to_mm(box[3:]),
                    "size": [
                        round((float(box[index + 3]) - float(box[index])) * 1000.0, 6)
                        for index in range(3)
                    ],
                },
                "center_of_mass_mm": to_mm(mass),
                "solid_body_count": len(bodies),
            }
        )
        session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))

    output = PROJECT_DIR / "source_axes.json"
    output.write_text(
        json.dumps({"parts": results}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(json.dumps({"parts": results}, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
