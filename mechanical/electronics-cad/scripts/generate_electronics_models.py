#!/usr/bin/env python
"""生成智能眼镜项目 E01-E05 SolidWorks 结构布局模型。"""

from __future__ import annotations

import hashlib
import json
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(__file__).resolve().parents[1]
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
PARAMETERS_PATH = PROJECT_DIR / "electronics_parameters.json"
NATIVE_DIR = PROJECT_DIR / "native"
STEP_DIR = PROJECT_DIR / "step"
REVIEW_DIR = PROJECT_DIR / "review"
DOCS_DIR = PROJECT_DIR / "docs"

sys.path.insert(0, str(SKILL_DIR / "scripts"))
sys.path.insert(0, str(SKILL_DIR / "apps" / "desktop" / "cad_workbench"))

from engineering_orchestrator import build_engineering_plan
from sw_appearance import set_document_appearance, verify_appearance
from sw_assembly import add_component, get_components
from sw_connect import get_com_member, mm
from sw_part import extrude_boss, sketch, sketch_circle, sketch_rectangle
from sw_review import collect_geometry_measurements, run_review
from sw_session import SolidWorksSession


def load_parameters() -> dict:
    return json.loads(PARAMETERS_PATH.read_text(encoding="utf-8"))


def ensure_dirs() -> None:
    for path in (NATIVE_DIR, STEP_DIR, REVIEW_DIR, DOCS_DIR):
        path.mkdir(parents=True, exist_ok=True)


def write_engineering_dag() -> Path:
    brief = (
        "在SolidWorks中生成E01至E05多个电子元器件零件和E04叠装装配体，"
        "导出STEP并完成多视图复核交付"
    )
    plan = build_engineering_plan(brief)
    output = DOCS_DIR / "engineering_dag.json"
    output.write_text(json.dumps(plan.to_dict(), ensure_ascii=False, indent=2), encoding="utf-8")
    return output


def set_feature_name(feature, name: str) -> None:
    if feature is None:
        raise RuntimeError(f"特征创建失败: {name}")
    try:
        feature.Name = name
    except Exception:
        pass


def add_rect_boss(model, item: dict) -> None:
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_rectangle(
            model,
            mm(float(item["cx"])),
            mm(float(item["cy"])),
            mm(float(item["length"])),
            mm(float(item["width"])),
        )
    feature = extrude_boss(model, sketch_ref, mm(float(item["height"])), merge=True)
    set_feature_name(feature, item["name"])


def add_circle_boss(model, item: dict) -> None:
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_circle(
            model,
            mm(float(item["cx"])),
            mm(float(item["cy"])),
            mm(float(item["diameter"]) / 2.0),
        )
    feature = extrude_boss(model, sketch_ref, mm(float(item["height"])), merge=True)
    set_feature_name(feature, item["name"])


def create_layout_part(session: SolidWorksSession, code: str, spec: dict) -> dict:
    stem = spec["file_stem"]
    native_path = NATIVE_DIR / f"{stem}.SLDPRT"
    step_path = STEP_DIR / f"{stem}.step"
    review_dir = REVIEW_DIR / code

    for path in (native_path, step_path):
        if path.exists():
            path.unlink()

    model = session.new_part()
    if model is None:
        raise RuntimeError(f"{code}: 无法新建零件文档")

    pcb = spec["pcb"]
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_rectangle(
            model,
            0.0,
            0.0,
            mm(float(pcb["length"])),
            mm(float(pcb["width"])),
        )
    base = extrude_boss(model, sketch_ref, mm(float(pcb["thickness"])), merge=True)
    set_feature_name(base, f"{code}_PCB")

    for item in spec.get("features", []):
        if item["kind"] == "rect_boss":
            add_rect_boss(model, item)
        elif item["kind"] == "circle_boss":
            add_circle_boss(model, item)
        else:
            raise ValueError(f"{code}: 不支持的特征类型 {item['kind']}")

    model.ForceRebuild3(False)
    if not set_document_appearance(model, spec["appearance"]):
        raise RuntimeError(f"{code}: 文档外观写入或RGB回读失败")
    appearance = verify_appearance(model, spec["appearance"])

    if not session.save(model, str(native_path)):
        raise RuntimeError(f"{code}: SLDPRT保存失败")
    if not session.export(model, str(step_path)):
        raise RuntimeError(f"{code}: STEP导出失败")

    measurements = collect_geometry_measurements(model)
    evidence_path = DOCS_DIR / f"{code}_cad_spec.json"
    evidence = {
        "component": code,
        "name": spec["name"],
        "model_class": "layout_reference",
        "confirmed_envelope_mm": spec.get("confirmed_envelope"),
        "solidworks_measurements": measurements,
        "assumptions": spec.get("assumptions", []),
        "appearance_verification": appearance,
        "outputs": {"native": str(native_path), "step": str(step_path)},
    }
    evidence_path.write_text(json.dumps(evidence, ensure_ascii=False, indent=2), encoding="utf-8")

    report, report_path = run_review(
        model,
        review_dir,
        basename=stem,
        views=("isometric", "front", "top", "right"),
        expected_outputs=[str(native_path), str(step_path), str(evidence_path)],
    )
    title = str(get_com_member(model, "GetTitle"))
    session.sw.CloseDoc(title)

    return {
        "code": code,
        "native": str(native_path),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "measured_envelope_mm": measurements.get("envelope_mm"),
        "appearance_ok": appearance["ok"],
    }


def create_stack_assembly(session: SolidWorksSession, parameters: dict, part_results: dict) -> dict:
    spec = parameters["parts"]["E04"]
    stem = spec["file_stem"]
    native_path = NATIVE_DIR / f"{stem}.SLDASM"
    step_path = STEP_DIR / f"{stem}.step"
    review_dir = REVIEW_DIR / "E04"

    for path in (native_path, step_path):
        if path.exists():
            path.unlink()

    assembly = session.new_assembly()
    if assembly is None:
        raise RuntimeError("E04: 无法新建装配体")

    inserted = []
    for item in spec["assembly_components"]:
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
        inserted.append({"code": part_code, "name": str(component.Name2), "translation_mm": [tx, ty, tz]})

    assembly.ClearSelection2(True)
    assembly.ForceRebuild3(False)
    if not session.save(assembly, str(native_path)):
        raise RuntimeError("E04: SLDASM保存失败")
    if not session.export(assembly, str(step_path)):
        raise RuntimeError("E04: STEP导出失败")

    component_inventory = get_components(assembly)
    evidence_path = DOCS_DIR / "E04_cad_spec.json"
    evidence = {
        "component": "E04",
        "name": spec["name"],
        "model_class": "layout_reference_assembly",
        "inserted_components": inserted,
        "component_inventory": component_inventory,
        "assumptions": spec["assumptions"],
        "outputs": {"native": str(native_path), "step": str(step_path)},
    }
    evidence_path.write_text(json.dumps(evidence, ensure_ascii=False, indent=2), encoding="utf-8")

    report, report_path = run_review(
        assembly,
        review_dir,
        basename=stem,
        views=("isometric", "front", "top", "right"),
        expected_outputs=[str(native_path), str(step_path), str(evidence_path)],
    )
    title = str(get_com_member(assembly, "GetTitle"))
    session.sw.CloseDoc(title)

    return {
        "code": "E04",
        "native": str(native_path),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "component_count": len(component_inventory),
    }


def sha256(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write_delivery_manifest(results: list[dict], dag_path: Path) -> Path:
    artifacts = []
    for result in results:
        for key in ("native", "step", "evidence", "review_report"):
            path = result[key]
            file_path = Path(path)
            artifacts.append(
                {
                    "component": result["code"],
                    "kind": key,
                    "path": path,
                    "size_bytes": file_path.stat().st_size,
                    "sha256": sha256(path),
                }
            )
    manifest = {
        "status": "generated",
        "model_purpose": "layout_reference",
        "solidworks_write_mode": "serial_com",
        "engineering_dag": str(dag_path),
        "results": results,
        "artifacts": artifacts,
    }
    path = PROJECT_DIR / "delivery_manifest.json"
    path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
    return path


def main() -> int:
    ensure_dirs()
    parameters = load_parameters()
    dag_path = write_engineering_dag()
    session = SolidWorksSession(visible=True)
    part_results: dict[str, dict] = {}
    ordered_results: list[dict] = []

    try:
        for code in ("E01", "E02", "E03", "E05"):
            print(f"[BUILD] {code} {parameters['parts'][code]['name']}", flush=True)
            result = create_layout_part(session, code, parameters["parts"][code])
            part_results[code] = result
            ordered_results.append(result)
            print(f"[OK] {code} {result['review_status']} {result['measured_envelope_mm']}", flush=True)

        print("[BUILD] E04 stacked assembly", flush=True)
        assembly_result = create_stack_assembly(session, parameters, part_results)
        ordered_results.insert(3, assembly_result)
        print(f"[OK] E04 {assembly_result['review_status']} components={assembly_result['component_count']}", flush=True)

        manifest_path = write_delivery_manifest(ordered_results, dag_path)
        print(f"[DONE] {manifest_path}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
