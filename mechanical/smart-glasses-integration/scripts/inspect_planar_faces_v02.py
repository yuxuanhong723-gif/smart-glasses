#!/usr/bin/env python
"""列出 G00/G10 的大平面，供一体化电子舱选取可靠草图面。"""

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
]


def mm_values(values):
    return [round(float(value) * 1000.0, 6) for value in values]


def main() -> int:
    session = SolidWorksSession(visible=True)
    output = []
    for source in SOURCES:
        model = session.open(str(source), read_only=True, silent=True)
        faces_out = []
        bodies = get_com_member(model, "GetBodies2", 0, False) or ()
        for body_index, body in enumerate(bodies):
            faces = get_com_member(body, "GetFaces") or ()
            for face_index, face in enumerate(faces):
                surface = get_com_member(face, "GetSurface")
                try:
                    if not get_com_member(surface, "IsPlane"):
                        continue
                    params = list(get_com_member(surface, "PlaneParams"))
                    box = None
                    try:
                        box = mm_values(get_com_member(face, "GetBox"))
                    except Exception:
                        pass
                    faces_out.append(
                        {
                            "body_index": body_index,
                            "face_index": face_index,
                            "area_mm2": round(
                                float(get_com_member(face, "GetArea")) * 1_000_000.0,
                                6,
                            ),
                            "origin_mm": mm_values(params[:3]),
                            "normal": [round(float(value), 8) for value in params[3:6]],
                            "box_mm": box,
                        }
                    )
                except Exception:
                    continue
        faces_out.sort(key=lambda item: item["area_mm2"], reverse=True)
        output.append({"file": str(source), "planar_faces": faces_out[:80]})
        session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))

    path = PROJECT_DIR / "docs" / "v02_planar_faces.json"
    path.write_text(
        json.dumps({"parts": output}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
