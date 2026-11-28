#!/usr/bin/env python
"""生成智能眼镜项目 E06 Ø13 mm 扬声器 SolidWorks 布局模型。"""

from __future__ import annotations

import hashlib
import json
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(__file__).resolve().parents[1]
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
PARAMETERS_PATH = PROJECT_DIR / "electronics_parameters.json"
MANIFEST_PATH = PROJECT_DIR / "delivery_manifest.json"
NATIVE_DIR = PROJECT_DIR / "native"
STEP_DIR = PROJECT_DIR / "step"
REVIEW_DIR = PROJECT_DIR / "review" / "E06"
DOCS_DIR = PROJECT_DIR / "docs"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_appearance import set_document_appearance, verify_appearance
from sw_connect import get_com_member, mm
from sw_part import extrude_boss, sketch, sketch_circle, sketch_rectangle
from sw_review import collect_geometry_measurements, run_review
from sw_session import SolidWorksSession


def set_feature_name(feature, name: str) -> None:
    if feature is None:
        raise RuntimeError(f"特征创建失败: {name}")
    try:
        feature.Name = name
    except Exception:
        pass


def add_feature(model, item: dict) -> None:
    """在前视基准面建立单个扬声器识别特征，并向观察侧拉伸。"""
    with sketch(model, "Front Plane") as sketch_ref:
        if item["kind"] == "circle_boss":
            sketch_circle(
                model,
                mm(float(item["cx"])),
                mm(float(item["cy"])),
                mm(float(item["diameter"]) / 2.0),
            )
        elif item["kind"] == "rect_boss":
            sketch_rectangle(
                model,
                mm(float(item["cx"])),
                mm(float(item["cy"])),
                mm(float(item["length"])),
                mm(float(item["width"])),
            )
        else:
            raise ValueError(f"不支持的特征类型: {item['kind']}")

    feature = extrude_boss(
        model,
        sketch_ref,
        mm(float(item["height"])),
        direction=False,
        merge=True,
    )
    set_feature_name(feature, item["name"])


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def update_manifest(result: dict) -> None:
    if MANIFEST_PATH.exists():
        manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    else:
        manifest = {
            "status": "generated",
            "model_purpose": "layout_reference",
            "solidworks_write_mode": "serial_com",
            "results": [],
            "artifacts": [],
        }

    manifest["results"] = [
        item for item in manifest.get("results", []) if item.get("code") != "E06"
    ]
    manifest["results"].append(result)

    manifest["artifacts"] = [
        item for item in manifest.get("artifacts", []) if item.get("component") != "E06"
    ]
    for kind in ("native", "step", "evidence", "review_report"):
        path = Path(result[kind])
        manifest["artifacts"].append(
            {
                "component": "E06",
                "kind": kind,
                "path": str(path),
                "size_bytes": path.stat().st_size,
                "sha256": sha256(path),
            }
        )

    MANIFEST_PATH.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )


def build() -> dict:
    parameters = json.loads(PARAMETERS_PATH.read_text(encoding="utf-8"))
    spec = parameters["parts"]["E06"]
    stem = spec["file_stem"]
    native_path = NATIVE_DIR / f"{stem}.SLDPRT"
    step_path = STEP_DIR / f"{stem}.step"
    evidence_path = DOCS_DIR / "E06_cad_spec.json"

    for directory in (NATIVE_DIR, STEP_DIR, REVIEW_DIR, DOCS_DIR):
        directory.mkdir(parents=True, exist_ok=True)

    session = SolidWorksSession(visible=True)
    model = None
    try:
        # 只关闭同名目标文档，避免影响用户在 SolidWorks 中打开的其他文件。
        session.sw.CloseDoc(native_path.name)
        model = session.new_part()
        if model is None:
            raise RuntimeError("E06: 无法新建零件文档")

        for item in spec["features"]:
            add_feature(model, item)

        model.ForceRebuild3(False)
        if not set_document_appearance(model, spec["appearance"]):
            raise RuntimeError("E06: 文档外观写入或RGB回读失败")
        appearance = verify_appearance(model, spec["appearance"])

        if not session.save(model, str(native_path)):
            raise RuntimeError("E06: SLDPRT保存失败")
        if not session.export(model, str(step_path)):
            raise RuntimeError("E06: STEP导出失败")

        measurements = collect_geometry_measurements(model)
        evidence = {
            "component": "E06",
            "name": spec["name"],
            "model_class": "layout_reference",
            "confirmed_envelope_mm": spec["confirmed_envelope"],
            "modeled_envelope_mm": spec["model_envelope"],
            "solidworks_measurements": measurements,
            "assumptions": spec["assumptions"],
            "appearance_verification": appearance,
            "outputs": {
                "native": str(native_path),
                "step": str(step_path),
            },
        }
        evidence_path.write_text(
            json.dumps(evidence, ensure_ascii=False, indent=2),
            encoding="utf-8",
        )

        report, report_path = run_review(
            model,
            REVIEW_DIR,
            basename=stem,
            views=("isometric", "front", "top", "right"),
            expected_outputs=[
                str(native_path),
                str(step_path),
                str(evidence_path),
            ],
        )

        result = {
            "code": "E06",
            "native": str(native_path),
            "step": str(step_path),
            "evidence": str(evidence_path),
            "review_report": str(report_path),
            "review_status": report["evaluation"]["status"],
            "review_score": report["evaluation"]["score"],
            "measured_envelope_mm": measurements.get("envelope_mm"),
            "appearance_ok": appearance["ok"],
        }
        update_manifest(result)
        return result
    finally:
        if model is not None:
            title = str(get_com_member(model, "GetTitle"))
            session.sw.CloseDoc(title)


def main() -> int:
    try:
        result = build()
        print(json.dumps(result, ensure_ascii=False, indent=2), flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
