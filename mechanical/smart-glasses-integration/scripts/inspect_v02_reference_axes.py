#!/usr/bin/env python
"""读取 v02 一体化设计所需基础零件的真实坐标边界。"""

from __future__ import annotations

import json
import sys
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SOURCE_DIR = PROJECT_DIR / "native" / "source-base"
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


SOURCES = [
    SOURCE_DIR / "G00_Frame_Base.SLDPRT",
    SOURCE_DIR / "G10_Right_Arm_Base.SLDPRT",
    SOURCE_DIR / "G11_Left_Arm_Base.SLDPRT",
    SOURCE_DIR / "G12眼镜腿盖子.SLDPRT",
    PROJECT_DIR / "native" / "smart-v01" / "G01_Camera_Housing_v01.SLDPRT",
]


def to_mm(values):
    return [round(float(value) * 1000.0, 6) for value in values]


def main() -> int:
    session = SolidWorksSession(visible=True)
    results = []
    for source in SOURCES:
        model = session.open(str(source), read_only=True, silent=True)
        if model is None:
            raise RuntimeError(f"无法打开 {source}")
        box = list(get_com_member(model, "GetPartBox", True))
        bodies = get_com_member(model, "GetBodies2", 0, False) or ()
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
                "solid_body_count": len(bodies),
            }
        )
        session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))

    output = PROJECT_DIR / "docs" / "v02_reference_axes.json"
    output.write_text(
        json.dumps({"parts": results}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(json.dumps({"parts": results}, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
