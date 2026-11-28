#!/usr/bin/env python
"""只读检查同项目中的原始完整装配体，提取组件位姿作为装配参考。"""

from __future__ import annotations

import json
import sys
import traceback
from pathlib import Path


REFERENCE_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\ar-glass-smart-glass SW")
SOURCE = REFERENCE_DIR / "Final ARM ass.SLDASM"
PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
OUTPUT_DIR = PROJECT_DIR / "reference-assembly-inspection"
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_review import run_review
from sw_session import SolidWorksSession


def transform_data(component):
    transform = get_com_member(component, "Transform2")
    if transform is None:
        return None
    values = get_com_member(transform, "ArrayData")
    return [round(float(value), 9) for value in values] if values else None


def main() -> int:
    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    session = SolidWorksSession(visible=True)
    model = None
    try:
        model = session.open(str(SOURCE), read_only=True, silent=True)
        components = get_com_member(model, "GetComponents", False) or ()
        inventory = []
        for component in components:
            inventory.append(
                {
                    "name": str(get_com_member(component, "Name2")),
                    "path": str(get_com_member(component, "GetPathName")),
                    "suppressed": bool(get_com_member(component, "IsSuppressed")),
                    "visible": int(get_com_member(component, "Visible")),
                    "transform_array": transform_data(component),
                }
            )

        report, report_path = run_review(
            model,
            OUTPUT_DIR,
            basename="Final_ARM_ass_reference",
            views=("isometric", "front", "top", "right"),
            expected_outputs=[str(SOURCE)],
        )
        output = PROJECT_DIR / "reference_assembly_transforms.json"
        output.write_text(
            json.dumps(
                {
                    "source": str(SOURCE),
                    "components": inventory,
                    "review_report": str(report_path),
                    "review_status": report["evaluation"]["status"],
                },
                ensure_ascii=False,
                indent=2,
            ),
            encoding="utf-8",
        )
        print(json.dumps(inventory, ensure_ascii=False, indent=2), flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1
    finally:
        if model is not None:
            session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))


if __name__ == "__main__":
    raise SystemExit(main())
