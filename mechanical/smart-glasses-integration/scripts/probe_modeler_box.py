#!/usr/bin/env python
"""最小验证：检查 IModeler.CreateBodyFromBox3 的轴向和尺寸映射。"""

from __future__ import annotations

import sys
from pathlib import Path

from win32com.client import VARIANT
import pythoncom


SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_session import SolidWorksSession


def main() -> int:
    session = SolidWorksSession(visible=True)
    modeler = get_com_member(session.sw, "GetModeler")
    dims = (0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.003, 0.002, 0.007)
    body = modeler.CreateBodyFromBox3(dims)
    if body is None:
        raise RuntimeError("CreateBodyFromBox3 返回空对象")
    box = [round(float(v) * 1000.0, 6) for v in get_com_member(body, "GetBodyBox")]
    print("body_box_mm", box)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
