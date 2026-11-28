#!/usr/bin/env python
"""只读检查 G15 镜框的实体包络，用于识别两个鼻托实体。"""

from __future__ import annotations

import json
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
DEFAULT_SOURCE = PROJECT_DIR / "native" / "smart-v02" / "G15_Frame_Camera_Integrated_v02.SLDPRT"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def mm_values(values):
    return [round(float(value) * 1000.0, 6) for value in values]


def main() -> int:
    source = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_SOURCE
    output = (
        PROJECT_DIR
        / "docs"
        / "nosepad-v03"
        / f"{source.stem}_body_inventory.json"
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    session = SolidWorksSession(visible=True)
    model = session.open(str(source), read_only=True, silent=True)
    if model is None:
        raise RuntimeError(f"无法打开镜框: {source}")

    try:
        bodies = list(get_com_member(model, "GetBodies2", 0, False) or ())
        inventory = []
        for index, body in enumerate(bodies):
            box = list(get_com_member(body, "GetBodyBox"))
            planar_faces = []
            for face_index, face in enumerate(get_com_member(body, "GetFaces") or ()):
                try:
                    surface = get_com_member(face, "GetSurface")
                    if not get_com_member(surface, "IsPlane"):
                        continue
                    params = [float(v) for v in get_com_member(surface, "PlaneParams")]
                    planar_faces.append(
                        {
                            "face_index": face_index,
                            "normal": [round(v, 8) for v in params[:3]],
                            "point_mm": mm_values(params[3:6]),
                            "area_mm2": round(
                                float(get_com_member(face, "GetArea")) * 1_000_000.0,
                                6,
                            ),
                            "box_mm": mm_values(get_com_member(face, "GetBox")),
                        }
                    )
                except Exception:
                    continue
            planar_faces.sort(key=lambda value: value["area_mm2"], reverse=True)
            item = {
                "index": index,
                "name": str(getattr(body, "Name", f"Body-{index}")),
                "box_mm": {
                    "min": mm_values(box[:3]),
                    "max": mm_values(box[3:]),
                    "size": [
                        round((float(box[i + 3]) - float(box[i])) * 1000.0, 6)
                        for i in range(3)
                    ],
                },
                "face_count": len(get_com_member(body, "GetFaces") or ()),
                "planar_faces": planar_faces,
            }
            try:
                item["volume_mm3"] = round(
                    float(get_com_member(body, "GetVolume")) * 1_000_000_000.0,
                    6,
                )
            except Exception:
                item["volume_mm3"] = None
            inventory.append(item)

        result = {
            "source": str(source),
            "solid_body_count": len(bodies),
            "bodies": inventory,
        }
        output.write_text(
            json.dumps(result, ensure_ascii=False, indent=2),
            encoding="utf-8",
        )
        print(output)
        for item in inventory:
            print(
                item["index"],
                item["name"],
                item["box_mm"]["size"],
                item["box_mm"]["min"],
                item["box_mm"]["max"],
                item["volume_mm3"],
            )
        return 0
    except Exception:
        traceback.print_exc()
        return 1
    finally:
        session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))


if __name__ == "__main__":
    raise SystemExit(main())
