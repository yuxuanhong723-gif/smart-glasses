#!/usr/bin/env python
"""只读检查用户修改后的 G11 一体化镜腿和 G12 盖板。"""

from __future__ import annotations

import json
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SOURCE_DIR = PROJECT_DIR / "native" / "source-base"
OUTPUT_DIR = PROJECT_DIR / "review" / "user-integrated-source"
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_connect import get_com_member
from sw_review import collect_geometry_measurements, collect_model_summary, run_review
from sw_session import SolidWorksSession


SOURCES = [
    SOURCE_DIR / "G11_Left_Arm_Base.SLDPRT",
    SOURCE_DIR / "G12眼镜腿盖子.SLDPRT",
]


def inspect_one(session: SolidWorksSession, source: Path) -> dict:
    output = OUTPUT_DIR / source.stem
    output.mkdir(parents=True, exist_ok=True)
    model = session.open(str(source), read_only=True, silent=True)
    if model is None:
        raise RuntimeError(f"无法打开源文件: {source}")

    summary = collect_model_summary(model)
    measurements = collect_geometry_measurements(model)
    report, report_path = run_review(
        model,
        output,
        basename=source.stem,
        views=("isometric", "front", "back", "top", "right"),
        expected_outputs=[str(source)],
    )
    result = {
        "source": str(source),
        "summary": summary,
        "measurements": measurements,
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
    }
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def main() -> int:
    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    missing = [str(path) for path in SOURCES if not path.exists()]
    if missing:
        raise FileNotFoundError(f"缺少源文件: {missing}")

    session = SolidWorksSession(visible=True)
    results = []
    try:
        for source in SOURCES:
            print(f"[INSPECT] {source.name}", flush=True)
            result = inspect_one(session, source)
            results.append(result)
            print(
                f"[OK] {source.name} "
                f"envelope={result['measurements'].get('envelope_mm')} "
                f"features={result['summary'].get('feature_count')}",
                flush=True,
            )
    except Exception:
        traceback.print_exc()
        return 1

    output = PROJECT_DIR / "docs" / "user_integrated_source_inspection.json"
    output.write_text(
        json.dumps({"sources": results}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(f"[DONE] {output}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
