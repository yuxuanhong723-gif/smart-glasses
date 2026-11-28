#!/usr/bin/env python
"""生成智能眼镜项目 E01-E06 refined-v02 SolidWorks 布局模型。"""

from __future__ import annotations

import hashlib
import json
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(__file__).resolve().parents[1]
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
PARAMETERS_PATH = PROJECT_DIR / "electronics_parameters_refined_v02.json"
NATIVE_DIR = PROJECT_DIR / "native" / "refined-v02"
STEP_DIR = PROJECT_DIR / "step" / "refined-v02"
REVIEW_DIR = PROJECT_DIR / "review" / "refined-v02"
DOCS_DIR = PROJECT_DIR / "docs" / "refined-v02"
MANIFEST_PATH = PROJECT_DIR / "delivery_manifest_refined_v02.json"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_appearance import (
    set_document_appearance,
    set_feature_appearance,
    verify_appearance,
)
from sw_assembly import add_component, get_components
from sw_connect import get_com_member, mm
from sw_part import extrude_boss, sketch, sketch_circle, sketch_rectangle
from sw_review import collect_geometry_measurements, run_review
from sw_session import SolidWorksSession


def ensure_dirs() -> None:
    for path in (NATIVE_DIR, STEP_DIR, REVIEW_DIR, DOCS_DIR):
        path.mkdir(parents=True, exist_ok=True)


def set_feature_name(feature, name: str) -> None:
    if feature is None:
        raise RuntimeError(f"特征创建失败: {name}")
    try:
        feature.Name = name
    except Exception:
        pass


def create_boss(model, item: dict):
    with sketch(model, "Front Plane") as sketch_ref:
        if item["kind"] == "rect_boss":
            sketch_rectangle(
                model,
                mm(float(item["cx"])),
                mm(float(item["cy"])),
                mm(float(item["length"])),
                mm(float(item["width"])),
            )
        elif item["kind"] == "circle_boss":
            sketch_circle(
                model,
                mm(float(item["cx"])),
                mm(float(item["cy"])),
                mm(float(item["diameter"]) / 2.0),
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
    return feature


def apply_feature_color(feature, item: dict) -> dict:
    color = item.get("color")
    if not color:
        return {"feature": item["name"], "color": None, "ok": True}
    ok = bool(set_feature_appearance(feature, color))
    report = verify_appearance(feature, color)
    return {
        "feature": item["name"],
        "color": color,
        "ok": bool(ok and report["ok"]),
        "expected_rgb": report.get("expected_rgb"),
        "actual_rgb": report.get("actual_rgb"),
        "max_error": report.get("max_error"),
    }


def create_part(
    session: SolidWorksSession,
    code: str,
    spec: dict,
) -> dict:
    stem = spec["file_stem"]
    native_path = NATIVE_DIR / f"{stem}.SLDPRT"
    step_path = STEP_DIR / f"{stem}.step"
    evidence_path = DOCS_DIR / f"{code}_refined_v02_cad_spec.json"
    review_dir = REVIEW_DIR / code

    # refined-v02 是独立修订目录；这里只清理同一修订的失败残留。
    session.sw.CloseDoc(native_path.name)
    for path in (native_path, step_path, evidence_path):
        if path.exists():
            path.unlink()

    model = session.new_part()
    if model is None:
        raise RuntimeError(f"{code}: 无法新建零件文档")

    base_feature = create_boss(model, spec["base"])
    if not set_document_appearance(model, spec["base"]["color"]):
        raise RuntimeError(f"{code}: 文档基础外观写入失败")

    appearance_audit = [apply_feature_color(base_feature, spec["base"])]
    for item in spec["features"]:
        feature = create_boss(model, item)
        appearance_audit.append(apply_feature_color(feature, item))

    model.ForceRebuild3(False)
    base_appearance = verify_appearance(model, spec["base"]["color"])

    if not session.save(model, str(native_path)):
        raise RuntimeError(f"{code}: SLDPRT保存失败")
    if not session.export(model, str(step_path)):
        raise RuntimeError(f"{code}: STEP导出失败")

    measurements = collect_geometry_measurements(model)
    evidence = {
        "component": code,
        "name": spec["name"],
        "revision": "refined-v02",
        "model_class": "layout_reference",
        "confirmed_envelope_mm": spec.get("confirmed_envelope"),
        "modeled_envelope_mm": spec.get("modeled_envelope"),
        "solidworks_measurements": measurements,
        "feature_count_requested": 1 + len(spec["features"]),
        "feature_appearance_audit": appearance_audit,
        "document_appearance_verification": base_appearance,
        "assumptions": spec["assumptions"],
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
        review_dir,
        basename=stem,
        views=("isometric", "front", "top", "right"),
        expected_outputs=[
            str(native_path),
            str(step_path),
            str(evidence_path),
        ],
    )

    title = str(get_com_member(model, "GetTitle"))
    session.sw.CloseDoc(title)

    return {
        "code": code,
        "revision": "refined-v02",
        "native": str(native_path),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "measured_envelope_mm": measurements.get("envelope_mm"),
        "feature_color_pass_count": sum(1 for item in appearance_audit if item["ok"]),
        "feature_color_total": len(appearance_audit),
    }


def create_assembly(
    session: SolidWorksSession,
    spec: dict,
    part_results: dict[str, dict],
) -> dict:
    code = "E04"
    stem = spec["file_stem"]
    native_path = NATIVE_DIR / f"{stem}.SLDASM"
    step_path = STEP_DIR / f"{stem}.step"
    evidence_path = DOCS_DIR / "E04_refined_v02_cad_spec.json"
    review_dir = REVIEW_DIR / code

    session.sw.CloseDoc(native_path.name)
    for path in (native_path, step_path, evidence_path):
        if path.exists():
            path.unlink()

    assembly = session.new_assembly()
    if assembly is None:
        raise RuntimeError("E04: 无法新建装配体")

    inserted = []
    for item in spec["components"]:
        part_code = item["part"]
        tx, ty, tz = item["translation"]
        component = add_component(
            assembly,
            part_results[part_code]["native"],
            x=mm(float(tx)),
            y=mm(float(ty)),
            z=mm(float(tz)),
            sw=session.sw,
        )
        if component is None:
            raise RuntimeError(f"E04: 添加组件{part_code}失败")
        inserted.append(
            {
                "code": part_code,
                "name": str(component.Name2),
                "translation_mm": [tx, ty, tz],
            }
        )

    assembly.ClearSelection2(True)
    assembly.ForceRebuild3(False)
    if not session.save(assembly, str(native_path)):
        raise RuntimeError("E04: SLDASM保存失败")
    if not session.export(assembly, str(step_path)):
        raise RuntimeError("E04: STEP导出失败")

    component_inventory = get_components(assembly)
    evidence = {
        "component": "E04",
        "name": spec["name"],
        "revision": "refined-v02",
        "model_class": "layout_reference_assembly",
        "inserted_components": inserted,
        "component_inventory": component_inventory,
        "assumptions": spec["assumptions"],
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
        assembly,
        review_dir,
        basename=stem,
        views=("isometric", "front", "top", "right"),
        expected_outputs=[
            str(native_path),
            str(step_path),
            str(evidence_path),
        ],
    )
    title = str(get_com_member(assembly, "GetTitle"))
    session.sw.CloseDoc(title)

    return {
        "code": "E04",
        "revision": "refined-v02",
        "native": str(native_path),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "component_count": len(component_inventory),
    }


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write_manifest(results: list[dict]) -> None:
    artifacts = []
    for result in results:
        for kind in ("native", "step", "evidence", "review_report"):
            path = Path(result[kind])
            artifacts.append(
                {
                    "component": result["code"],
                    "kind": kind,
                    "path": str(path),
                    "size_bytes": path.stat().st_size,
                    "sha256": sha256(path),
                }
            )

    manifest = {
        "status": "generated",
        "revision": "refined-v02",
        "model_purpose": "layout_reference",
        "original_files_preserved": True,
        "solidworks_write_mode": "serial_com",
        "parameter_file": str(PARAMETERS_PATH),
        "results": results,
        "artifacts": artifacts,
    }
    MANIFEST_PATH.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )


def main() -> int:
    ensure_dirs()
    parameters = json.loads(PARAMETERS_PATH.read_text(encoding="utf-8"))
    session = SolidWorksSession(visible=True)
    all_codes = ("E01", "E02", "E03", "E04", "E05", "E06")
    part_codes = ("E01", "E02", "E03", "E05", "E06")
    requested = set(sys.argv[1:]) if len(sys.argv) > 1 else set(all_codes)
    unknown = requested.difference(all_codes)
    if unknown:
        print(f"未知组件编号: {sorted(unknown)}", flush=True)
        return 2

    existing_results: dict[str, dict] = {}
    if MANIFEST_PATH.exists():
        existing_manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
        existing_results = {
            item["code"]: item for item in existing_manifest.get("results", [])
        }

    part_results: dict[str, dict] = {
        code: result
        for code, result in existing_results.items()
        if code in part_codes
    }

    try:
        for code in part_codes:
            if code not in requested:
                continue
            print(f"[BUILD] {code} refined-v02", flush=True)
            result = create_part(session, code, parameters["parts"][code])
            part_results[code] = result
            existing_results[code] = result
            print(
                f"[OK] {code} review={result['review_status']} "
                f"envelope={result['measured_envelope_mm']} "
                f"colors={result['feature_color_pass_count']}/{result['feature_color_total']}",
                flush=True,
            )

        if "E04" in requested:
            missing = [code for code in ("E01", "E03") if code not in part_results]
            if missing:
                raise RuntimeError(f"E04缺少已生成源零件: {missing}")
            print("[BUILD] E04 refined-v02 assembly", flush=True)
            assembly_result = create_assembly(
                session,
                parameters["assembly"]["E04"],
                part_results,
            )
            existing_results["E04"] = assembly_result
            print(
                f"[OK] E04 review={assembly_result['review_status']} "
                f"components={assembly_result['component_count']}",
                flush=True,
            )

        ordered_results = [
            existing_results[code] for code in all_codes if code in existing_results
        ]
        write_manifest(ordered_results)
        print(f"[DONE] {MANIFEST_PATH}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
