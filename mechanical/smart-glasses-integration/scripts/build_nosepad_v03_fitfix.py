#!/usr/bin/env python
"""Build the dimensionally matched nosepad connector revision."""

from pathlib import Path

import build_nosepad_v03 as base


REVISION = "nosepad-v03-fitfix"

base.REVISION = REVISION
base.PLAN_PATH = base.PROJECT_DIR / "design_plan_nosepad_v03_fitfix.json"

base.NATIVE_DIR = base.PROJECT_DIR / "native" / REVISION
base.STEP_DIR = base.PROJECT_DIR / "step" / REVISION
base.STL_DIR = base.PROJECT_DIR / "stl" / REVISION
base.REVIEW_DIR = base.PROJECT_DIR / "review" / REVISION
base.DOCS_DIR = base.PROJECT_DIR / "docs" / REVISION

base.G17 = (
    base.NATIVE_DIR
    / "G17_Frame_PETG_Nosepad_Mounts_v03_fitfix.SLDPRT"
)
base.G18 = (
    base.NATIVE_DIR
    / "G18_Nosepad_FrontView_Left_TPU_v03_fitfix.SLDPRT"
)
base.G19 = (
    base.NATIVE_DIR
    / "G19_Nosepad_FrontView_Right_TPU_v03_fitfix.SLDPRT"
)
base.A03 = (
    base.NATIVE_DIR
    / "A03_Frame_Nosepads_v03_fitfix.SLDASM"
)
base.MANIFEST = (
    base.PROJECT_DIR / "delivery_manifest_nosepad_v03_fitfix.json"
)

base.NOSEPAD_CONFIGS["G18"]["path"] = base.G18
base.NOSEPAD_CONFIGS["G19"]["path"] = base.G19

# Matched profile:
# - PETG tongue width 2.60 mm.
# - TPU slot width 2.80 mm gives 0.10 mm clearance per side.
# - The slot follows the same centerline as the tongue, from just outside
#   the 7.0 mm semi-major pad boundary to 0.5 mm past the tongue endpoint.
base.PETG_BLADE_WIDTH = 2.60
base.TPU_SLOT_WIDTH = 2.80
base.SLOT_START_OFFSET = -7.20
base.SLOT_END_OFFSET = 0.50
base.SLOT_CUT_DEPTH = 4.20


if __name__ == "__main__":
    raise SystemExit(base.main())
