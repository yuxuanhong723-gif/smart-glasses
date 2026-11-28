#!/usr/bin/env python
"""只读检查用户提供的镜框、镜腿和装配文件。"""

from __future__ import annotations

import json
import sys
import traceback
from pathlib import Path


MECHANICAL_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical")
PROJECT_DIR = MECHANICAL_DIR / "smart-glasses-integration"
OUTPUT_DIR = PROJECT_DIR / "source-inspection"
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_assembly import get_components
from sw_connect import get_com_member
from sw_review import collect_geometry_measurements, collect_model_summary, run_review
from sw_session import SolidWorksSession


SOURCES = [
    MECHANICAL_DIR / "frame.SLDPRT",
    MECHANICAL_DIR / "Right Arm.SLDPRT",
    MECHANICAL_DIR / "Right assm.SLDASM",
]


def inspect_one(session: SolidWorksSession, source: Path) -> dict:
    output = OUTPUT_DIR / source.stem
    output.mkdir(parents=True, exist_ok=True)
    model = session.open(str(source), read_only=True, silent=True)
    if model is None:
        raise RuntimeError(f"无法打开源文件: {source}")

    summary = collect_model_summary(model)
    measurements = collect_geometry_measurements(model)
    doc_type = int(get_com_member(model, "GetType"))
    components = get_components(model) if doc_type == 2 else []

    report, report_path = run_review(
        model,
        output,
        basename=source.stem.replace(" ", "_"),
        views=("isometric", "front", "top", "right"),
        expected_outputs=[str(source)],
    )

    result = {
        "source": str(source),
        "document_type": doc_type,
        "summary": summary,
        "measurements": measurements,
        "assembly_components": components,
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
    }

    title = str(get_com_member(model, "GetTitle"))
    session.sw.CloseDoc(title)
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
                f"[OK] {source.name} type={result['document_type']} "
                f"envelope={result['measurements'].get('envelope_mm')} "
                f"components={len(result['assembly_components'])}",
                flush=True,
            )
    except Exception:
        traceback.print_exc()
        return 1

    output = PROJECT_DIR / "source_inspection.json"
    output.write_text(
        json.dumps({"sources": results}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(f"[DONE] {output}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
