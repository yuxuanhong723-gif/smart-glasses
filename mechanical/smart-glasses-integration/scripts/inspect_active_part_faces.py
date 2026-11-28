#!/usr/bin/env python
"""读取当前活动零件的包围盒和大平面，供自动建模失败后校准。"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import pythoncom
from win32com.client import VARIANT


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def to_mm(values):
    return [round(float(value) * 1000.0, 6) for value in values]


def main() -> int:
    session = SolidWorksSession(visible=True)
    if len(sys.argv) > 1:
        errors = VARIANT(pythoncom.VT_BYREF | pythoncom.VT_I4, 0)
        session.sw.ActivateDoc3(sys.argv[1], False, 0, errors)
    model = get_com_member(session.sw, "ActiveDoc")
    if model is None or int(get_com_member(model, "GetType")) != 1:
        raise RuntimeError("当前活动文档不是零件")

    box = list(get_com_member(model, "GetPartBox", True))
    faces_out = []
    for body_index, body in enumerate(get_com_member(model, "GetBodies2", 0, False) or ()):
        for face_index, face in enumerate(get_com_member(body, "GetFaces") or ()):
            try:
                surface = get_com_member(face, "GetSurface")
                if not get_com_member(surface, "IsPlane"):
                    continue
                params = [float(value) for value in get_com_member(surface, "PlaneParams")]
                area = float(get_com_member(face, "GetArea")) * 1_000_000.0
                faces_out.append(
                    {
                        "body_index": body_index,
                        "face_index": face_index,
                        "normal": [round(value, 8) for value in params[:3]],
                        "point_mm": to_mm(params[3:6]),
                        "area_mm2": round(area, 6),
                        "box_mm": to_mm(get_com_member(face, "GetBox")),
                    }
                )
            except Exception:
                continue
    faces_out.sort(key=lambda item: item["area_mm2"], reverse=True)
    result = {
        "title": str(get_com_member(model, "GetTitle")),
        "part_box_mm": {
            "min": to_mm(box[:3]),
            "max": to_mm(box[3:]),
        },
        "solid_body_count": len(get_com_member(model, "GetBodies2", 0, False) or ()),
        "planar_faces": faces_out[:100],
    }
    output = PROJECT_DIR / "docs" / "active_part_faces_debug.json"
    output.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
