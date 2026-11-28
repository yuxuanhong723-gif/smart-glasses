#!/usr/bin/env python
"""最小验证：复制一个鼻托实体并创建独立 SolidWorks 零件。"""

from __future__ import annotations

import sys
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
SOURCE = PROJECT_DIR / "native" / "smart-v02" / "G15_Frame_Camera_Integrated_v02.SLDPRT"
OUTPUT = PROJECT_DIR / "scratch" / "nosepad_extract_probe.SLDPRT"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def main() -> int:
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    session = SolidWorksSession(visible=True)
    source = session.open(str(SOURCE), read_only=True, silent=True)
    bodies = list(get_com_member(source, "GetBodies2", 0, False) or ())
    target = next(body for body in bodies if str(body.Name) == "Fillet40")
    copied = get_com_member(target, "Copy2", True)
    new_part = session.new_part()
    feature = get_com_member(new_part, "CreateFeatureFromBody3", copied, False, 0)
    if feature is None:
        raise RuntimeError("CreateFeatureFromBody3 返回空对象")
    feature.Name = "IMPORTED_NOSEPAD_BODY"
    new_part.ForceRebuild3(False)
    if not session.save(new_part, str(OUTPUT)):
        raise RuntimeError("探针零件保存失败")
    print(OUTPUT)
    print("body_count", len(get_com_member(new_part, "GetBodies2", 0, False) or ()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
