#!/usr/bin/env python
"""基于源镜框/镜腿和 E01-E06 布局模型构建智能眼镜 v01。"""

from __future__ import annotations

import hashlib
import json
import math
import sys
import traceback
from pathlib import Path

import pythoncom
from win32com.client import VARIANT


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
ELECTRONICS_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\electronics-cad\native\refined-v02")
SOURCE_BASE_DIR = PROJECT_DIR / "native" / "source-base"
NATIVE_DIR = PROJECT_DIR / "native" / "smart-v01"
STEP_DIR = PROJECT_DIR / "step" / "smart-v01"
REVIEW_DIR = PROJECT_DIR / "review" / "smart-v01"
DOCS_DIR = PROJECT_DIR / "docs"
PLAN_PATH = PROJECT_DIR / "design_plan.json"
REFERENCE_TRANSFORMS_PATH = PROJECT_DIR / "reference_assembly_transforms.json"
MANIFEST_PATH = PROJECT_DIR / "delivery_manifest_smart_v01.json"
ANCHOR_PATH = NATIVE_DIR / "G99_Assembly_Coordinate_Anchor.SLDPRT"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_appearance import set_document_appearance, verify_appearance
from sw_assembly import add_component, get_components
from sw_connect import get_com_member, mm
from sw_part import (
    extrude_boss,
    extrude_cut,
    sketch,
    sketch_circle,
    sketch_rectangle,
)
from sw_review import collect_geometry_measurements, run_review
from sw_session import SolidWorksSession


HOUSINGS = {
    "G01": {
        "name": "Camera Housing",
        "stem": "G01_Camera_Housing_v01",
        "shape": "rect",
        "outer": [29.0, 27.0, 12.0],
        "cavity": [26.0, 24.0, 10.0],
        "openings": [
            {"name": "LENS_APERTURE", "kind": "circle", "cx": 0.0, "cy": 1.0, "diameter": 10.5, "depth": 12.0}
        ],
        "color": "#3C434B",
    },
    "G02": {
        "name": "Left Main Compute Pod",
        "stem": "G02_Left_Main_Compute_Pod_v01",
        "shape": "rect",
        "outer": [46.0, 26.0, 20.0],
        "cavity": [42.0, 22.0, 18.0],
        "openings": [],
        "color": "#343B43",
    },
    "G03": {
        "name": "Right Voice Pod",
        "stem": "G03_Right_Voice_Pod_v01",
        "shape": "rect",
        "outer": [28.0, 26.0, 12.0],
        "cavity": [24.0, 22.0, 10.0],
        "openings": [
            {"name": "AUDIO_ACCESS", "kind": "circle", "cx": -5.0, "cy": 3.5, "diameter": 6.0, "depth": 12.0}
        ],
        "color": "#343B43",
    },
    "G04": {
        "name": "Speaker Housing",
        "stem": "G04_Speaker_Housing_v01",
        "shape": "circle",
        "outer": [16.0, 6.0],
        "cavity": [13.8, 4.5],
        "openings": [
            {"name": "ACOUSTIC_APERTURE", "kind": "circle", "cx": 0.0, "cy": 0.0, "diameter": 10.0, "depth": 6.0}
        ],
        "color": "#454C54",
    },
}


BASE_COMPONENTS = {
    "FRAME": SOURCE_BASE_DIR / "G00_Frame_Base.SLDPRT",
    "RIGHT_ARM": SOURCE_BASE_DIR / "G10_Right_Arm_Base.SLDPRT",
    "LEFT_ARM": SOURCE_BASE_DIR / "G11_Left_Arm_Base.SLDPRT",
}

ELECTRONICS = {
    "E02": ELECTRONICS_DIR / "E02_OV5647_62_Camera_refined_v02.SLDPRT",
    "E04": ELECTRONICS_DIR / "E04_Vision_AI_V2_XIAO_Stack_refined_v02.SLDASM",
    "E05": ELECTRONICS_DIR / "E05_SYN6288_Voice_Module_refined_v02.SLDPRT",
    "E06": ELECTRONICS_DIR / "E06_13mm_Speaker_refined_v02.SLDPRT",
}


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


def cut_feature(model, sketch_ref, depth_mm: float, name: str):
    attempts = (
        {"direction": False, "flip": False},
        {"direction": True, "flip": False},
        {"direction": False, "flip": True},
        {"direction": True, "flip": True},
    )
    for options in attempts:
        model.ClearSelection2(True)
        feature = extrude_cut(
            model,
            sketch_ref,
            mm(depth_mm),
            direction=options["direction"],
            flip=options["flip"],
        )
        if feature is not None:
            set_feature_name(feature, name)
            return feature
    raise RuntimeError(f"切除失败: {name}")


def create_rect_profile(model, length_mm: float, width_mm: float):
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_rectangle(model, 0.0, 0.0, mm(length_mm), mm(width_mm))
    return sketch_ref


def create_circle_profile(model, diameter_mm: float, cx_mm=0.0, cy_mm=0.0):
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_circle(
            model,
            mm(cx_mm),
            mm(cy_mm),
            mm(diameter_mm / 2.0),
        )
    return sketch_ref


def create_housing(session: SolidWorksSession, code: str, spec: dict) -> dict:
    stem = spec["stem"]
    native_path = NATIVE_DIR / f"{stem}.SLDPRT"
    step_path = STEP_DIR / f"{stem}.step"
    evidence_path = DOCS_DIR / f"{code}_cad_spec.json"
    review_dir = REVIEW_DIR / code

    for title in (
        "A01_Smart_Glasses_Integration_v01",
        "A01_Smart_Glasses_Integration_v01.SLDASM",
        native_path.stem,
        native_path.name,
    ):
        try:
            session.sw.CloseDoc(title)
        except Exception:
            pass
    for path in (native_path, step_path, evidence_path):
        if path.exists():
            path.unlink()

    model = session.new_part()
    if model is None:
        raise RuntimeError(f"{code}: 无法新建安装舱零件")

    if spec["shape"] == "rect":
        outer_length, outer_width, outer_depth = spec["outer"]
        inner_length, inner_width, cavity_depth = spec["cavity"]
        wall_x = (outer_length - inner_length) / 2.0
        wall_y = (outer_width - inner_width) / 2.0
        back_wall = outer_depth - cavity_depth

        back_sketch = create_rect_profile(model, outer_length, outer_width)
        back_feature = extrude_boss(
            model,
            back_sketch,
            mm(back_wall),
            direction=False,
            merge=True,
        )
        set_feature_name(back_feature, "BACK_PLATE")

        wall_specs = (
            ("WALL_TOP", 0.0, (outer_width - wall_y) / 2.0, outer_length, wall_y),
            ("WALL_BOTTOM", 0.0, -(outer_width - wall_y) / 2.0, outer_length, wall_y),
            ("WALL_LEFT", -(outer_length - wall_x) / 2.0, 0.0, wall_x, inner_width),
            ("WALL_RIGHT", (outer_length - wall_x) / 2.0, 0.0, wall_x, inner_width),
        )
        for name, cx, cy, length, width in wall_specs:
            with sketch(model, "Front Plane") as wall_sketch:
                sketch_rectangle(
                    model,
                    mm(cx),
                    mm(cy),
                    mm(length),
                    mm(width),
                )
            wall_feature = extrude_boss(
                model,
                wall_sketch,
                mm(outer_depth),
                direction=False,
                merge=True,
            )
            set_feature_name(wall_feature, name)
    else:
        outer_diameter, outer_depth = spec["outer"]
        inner_diameter, cavity_depth = spec["cavity"]
        back_wall = outer_depth - cavity_depth

        back_sketch = create_circle_profile(model, outer_diameter)
        back_feature = extrude_boss(
            model,
            back_sketch,
            mm(back_wall),
            direction=False,
            merge=True,
        )
        set_feature_name(back_feature, "BACK_PLATE")

        with sketch(model, "Front Plane") as ring_sketch:
            sketch_circle(model, 0.0, 0.0, mm(outer_diameter / 2.0))
            sketch_circle(model, 0.0, 0.0, mm(inner_diameter / 2.0))
        ring_feature = extrude_boss(
            model,
            ring_sketch,
            mm(outer_depth),
            direction=False,
            merge=True,
        )
        set_feature_name(ring_feature, "CIRCULAR_WALL")

    model.ForceRebuild3(False)
    if not set_document_appearance(model, spec["color"]):
        raise RuntimeError(f"{code}: 外观写入失败")
    appearance = verify_appearance(model, spec["color"])

    if not session.save(model, str(native_path)):
        raise RuntimeError(f"{code}: SLDPRT保存失败")
    if not session.export(model, str(step_path)):
        raise RuntimeError(f"{code}: STEP导出失败")

    measurements = collect_geometry_measurements(model)
    evidence = {
        "component": code,
        "name": spec["name"],
        "revision": "smart-v01",
        "model_class": "removable_open_installation_tray",
        "parameters": spec,
        "solidworks_measurements": measurements,
        "appearance_verification": appearance,
        "cover_status": "not_modeled_pending_real_connector_and_fastener_measurement",
        "outputs": {"native": str(native_path), "step": str(step_path)},
    }
    evidence_path.write_text(
        json.dumps(evidence, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )

    report, report_path = run_review(
        model,
        review_dir,
        basename=stem,
        views=("isometric", "front", "back", "top", "right"),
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
    }


def ensure_coordinate_anchor(session: SolidWorksSession) -> Path:
    """创建仅用于避免首组件固定原点的1 mm隐藏坐标锚点。"""
    if ANCHOR_PATH.exists():
        return ANCHOR_PATH
    model = session.new_part()
    if model is None:
        raise RuntimeError("无法创建装配坐标锚点")
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_rectangle(model, 0.0, 0.0, mm(1.0), mm(1.0))
    feature = extrude_boss(
        model,
        sketch_ref,
        mm(1.0),
        direction=False,
        merge=True,
    )
    set_feature_name(feature, "COORDINATE_ANCHOR")
    if not session.save(model, str(ANCHOR_PATH)):
        raise RuntimeError("装配坐标锚点保存失败")
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return ANCHOR_PATH


def apply_transform_data(component, data, sw=None) -> bool:
    requested = tuple(float(value) for value in data)

    def transform_matches() -> bool:
        current = get_com_member(component, "Transform2")
        if current is None:
            return False
        actual = tuple(float(value) for value in get_com_member(current, "ArrayData"))
        return len(actual) == len(requested) and max(
            abs(left - right) for left, right in zip(actual, requested)
        ) < 1e-8

    transform = get_com_member(component, "Transform2")
    if transform is None:
        raise RuntimeError(f"组件没有Transform2: {component.Name2}")
    transform.ArrayData = VARIANT(
        pythoncom.VT_ARRAY | pythoncom.VT_R8,
        requested,
    )
    try:
        component.SetTransformAndSolve2(transform)
        if transform_matches():
            return True
    except Exception:
        pass
    try:
        component.Transform2 = transform
        if transform_matches():
            return True
    except Exception:
        pass

    if sw is not None:
        try:
            math_utility = get_com_member(sw, "GetMathUtility")
            created = math_utility.CreateTransform(
                VARIANT(pythoncom.VT_ARRAY | pythoncom.VT_R8, requested)
            )
            if created is not None:
                try:
                    component.SetTransformAndSolve2(created)
                except Exception:
                    component.Transform2 = created
                if transform_matches():
                    return True
        except Exception:
            pass
    return False


def transform_x(tx_mm, ty_mm, tz_mm, angle_deg=0.0):
    angle = math.radians(angle_deg)
    c = math.cos(angle)
    s = math.sin(angle)
    return (
        1.0, 0.0, 0.0,
        0.0, c, -s,
        0.0, s, c,
        mm(tx_mm), mm(ty_mm), mm(tz_mm),
        1.0,
        0.0, 0.0, 0.0,
    )


def transform_y(tx_mm, ty_mm, tz_mm, angle_deg=0.0):
    angle = math.radians(angle_deg)
    c = math.cos(angle)
    s = math.sin(angle)
    return (
        c, 0.0, s,
        0.0, 1.0, 0.0,
        -s, 0.0, c,
        mm(tx_mm), mm(ty_mm), mm(tz_mm),
        1.0,
        0.0, 0.0, 0.0,
    )


def load_reference_transforms() -> dict:
    data = json.loads(REFERENCE_TRANSFORMS_PATH.read_text(encoding="utf-8"))
    mapping = {}
    for item in data["components"]:
        name = item["name"].lower()
        if name.startswith("frame-"):
            mapping["FRAME"] = item["transform_array"]
        elif name.startswith("right arm-"):
            mapping["RIGHT_ARM"] = item["transform_array"]
        elif name.startswith("part1-"):
            mapping["LEFT_ARM"] = item["transform_array"]
    missing = {"FRAME", "RIGHT_ARM", "LEFT_ARM"}.difference(mapping)
    if missing:
        raise RuntimeError(f"参考装配位姿缺失: {sorted(missing)}")
    return mapping


def add_at_transform(assembly, session, path: Path, transform, label: str):
    component = add_component(
        assembly,
        str(path),
        x=0.0,
        y=0.0,
        z=0.0,
        sw=session.sw,
    )
    if component is None:
        raise RuntimeError(f"添加组件失败: {label} / {path}")
    if not apply_transform_data(component, transform, sw=session.sw):
        raise RuntimeError(f"组件位姿写入失败: {label}")
    return component


def create_smart_assembly(
    session: SolidWorksSession,
    housing_results: dict[str, dict],
) -> dict:
    code = "A01"
    stem = "A01_Smart_Glasses_Integration_v01"
    native_path = NATIVE_DIR / f"{stem}.SLDASM"
    step_path = STEP_DIR / f"{stem}.step"
    evidence_path = DOCS_DIR / "A01_cad_spec.json"
    review_dir = REVIEW_DIR / code

    for title in (native_path.stem, native_path.name):
        try:
            session.sw.CloseDoc(title)
        except Exception:
            pass
    for path in (native_path, step_path, evidence_path):
        if path.exists():
            path.unlink()

    assembly = session.new_assembly()
    if assembly is None:
        raise RuntimeError("A01: 无法新建智能眼镜装配体")

    reference_transforms = load_reference_transforms()
    inventory = []

    # SolidWorks fixes the first inserted component at the assembly origin.
    # Reuse the verified camera tray as a hidden coordinate anchor so every
    # visible component can receive the reference-assembly transform.
    anchor_path = Path(housing_results["G01"]["native"])
    anchor = add_component(
        assembly,
        str(anchor_path),
        x=0.0,
        y=0.0,
        z=0.0,
        sw=session.sw,
    )
    if anchor is None:
        raise RuntimeError("A01: 坐标锚点添加失败")
    try:
        anchor.Visible = 0
    except Exception:
        pass
    inventory.append(
        {
            "label": "G99_HIDDEN_COORDINATE_ANCHOR",
            "component": str(anchor.Name2),
            "path": str(anchor_path),
        }
    )

    for label, path in BASE_COMPONENTS.items():
        component = add_at_transform(
            assembly,
            session,
            path,
            reference_transforms[label],
            label,
        )
        inventory.append({"label": label, "component": str(component.Name2), "path": str(path)})

    placements = {
        "G01": transform_y(-131.0, 10.0, -110.0, 90.0),
        "E02": transform_y(-133.0, 10.0, -110.0, 90.0),
        "G02": transform_x(-78.0, 10.0, 48.0, 180.0),
        "E04": transform_x(-78.0, 10.0, 36.0, 180.0),
        "G03": transform_x(-70.0, 10.0, -130.0, 0.0),
        "E05": transform_x(-70.0, 10.0, -129.0, 0.0),
        "G04": transform_x(-46.5, 12.0, -124.0, 0.0),
        "E06": transform_x(-46.5, 12.0, -123.5, 0.0),
    }

    for label in ("G01", "G02", "G03", "G04"):
        path = Path(housing_results[label]["native"])
        component = add_at_transform(
            assembly,
            session,
            path,
            placements[label],
            label,
        )
        inventory.append({"label": label, "component": str(component.Name2), "path": str(path)})

    for label in ("E02", "E04", "E05", "E06"):
        path = ELECTRONICS[label]
        component = add_at_transform(
            assembly,
            session,
            path,
            placements[label],
            label,
        )
        inventory.append({"label": label, "component": str(component.Name2), "path": str(path)})

    assembly.ClearSelection2(True)
    assembly.ForceRebuild3(False)

    interference_count = None
    interference_error = None
    try:
        interference = get_com_member(assembly, "InterferenceDetection")
        interference.TreatSubAssembliesAsComponents = False
        interference.TreatCoincidenceAsInterference = False
        get_com_member(interference, "Done")
        interference_count = int(get_com_member(interference, "GetInterferenceCount"))
    except Exception as exc:
        interference_error = str(exc)

    if not session.save(assembly, str(native_path)):
        raise RuntimeError("A01: SLDASM保存失败")
    if not session.export(assembly, str(step_path)):
        raise RuntimeError("A01: STEP导出失败")

    component_inventory = get_components(assembly, top_level_only=False)
    evidence = {
        "component": "A01",
        "name": "Smart Glasses Electronics Integration v01",
        "revision": "smart-v01",
        "model_class": "layout_reference_assembly",
        "design_plan": str(PLAN_PATH),
        "inserted_components": inventory,
        "component_inventory": component_inventory,
        "interference_count": interference_count,
        "interference_error": interference_error,
        "assumptions": [
            "电子舱采用平面法兰与源曲面镜腿接触，实物打印后需软垫或曲面拟合。",
            "安装腔按 refined-v02 布局模型包络设计；实物到货后仍需复测连接器、排线和焊点突出量。",
            "电池和电源保护模块尚未加入装配。",
        ],
        "outputs": {"native": str(native_path), "step": str(step_path)},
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
        expected_outputs=[str(native_path), str(step_path), str(evidence_path)],
    )
    title = str(get_com_member(assembly, "GetTitle"))
    session.sw.CloseDoc(title)

    return {
        "code": "A01",
        "native": str(native_path),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "top_level_component_count": len(inventory),
        "interference_count": interference_count,
        "interference_error": interference_error,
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
    for code, path in BASE_COMPONENTS.items():
        artifacts.append(
            {
                "component": code,
                "kind": "source_base_copy",
                "path": str(path),
                "size_bytes": path.stat().st_size,
                "sha256": sha256(path),
            }
        )
    if ANCHOR_PATH.exists():
        artifacts.append(
            {
                "component": "G99_ANCHOR_HIDDEN",
                "kind": "assembly_dependency",
                "path": str(ANCHOR_PATH),
                "size_bytes": ANCHOR_PATH.stat().st_size,
                "sha256": sha256(ANCHOR_PATH),
            }
        )

    manifest = {
        "status": "generated",
        "revision": "smart-v01",
        "model_purpose": "wearable_layout_reference",
        "source_files_preserved": True,
        "design_plan": str(PLAN_PATH),
        "solidworks_write_mode": "serial_com",
        "results": results,
        "artifacts": artifacts,
    }
    MANIFEST_PATH.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )


def main() -> int:
    ensure_dirs()
    required = list(BASE_COMPONENTS.values()) + list(ELECTRONICS.values())
    missing = [str(path) for path in required if not path.exists()]
    if missing:
        print(f"缺少输入文件: {missing}", flush=True)
        return 2

    requested = set(sys.argv[1:]) if len(sys.argv) > 1 else {"G01", "G02", "G03", "G04", "A01"}
    allowed = {"G01", "G02", "G03", "G04", "A01"}
    unknown = requested.difference(allowed)
    if unknown:
        print(f"未知构建目标: {sorted(unknown)}", flush=True)
        return 2

    existing_results = {}
    if MANIFEST_PATH.exists():
        existing_manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
        existing_results = {
            result["code"]: result for result in existing_manifest.get("results", [])
        }

    session = SolidWorksSession(visible=True)
    housing_results = {
        code: existing_results[code]
        for code in ("G01", "G02", "G03", "G04")
        if code in existing_results
    }
    try:
        for code in ("G01", "G02", "G03", "G04"):
            if code not in requested:
                continue
            print(f"[BUILD] {code} {HOUSINGS[code]['name']}", flush=True)
            result = create_housing(session, code, HOUSINGS[code])
            housing_results[code] = result
            existing_results[code] = result
            print(
                f"[OK] {code} review={result['review_status']} "
                f"envelope={result['measured_envelope_mm']}",
                flush=True,
            )

        if "A01" in requested:
            missing_housings = [
                code for code in ("G01", "G02", "G03", "G04")
                if code not in housing_results
            ]
            if missing_housings:
                raise RuntimeError(f"A01缺少安装舱: {missing_housings}")
            print("[BUILD] A01 Smart Glasses Integration", flush=True)
            assembly_result = create_smart_assembly(session, housing_results)
            existing_results["A01"] = assembly_result
            print(
                f"[OK] A01 review={assembly_result['review_status']} "
                f"components={assembly_result['top_level_component_count']} "
                f"interference={assembly_result['interference_count']}",
                flush=True,
            )

        results = [
            existing_results[code]
            for code in ("G01", "G02", "G03", "G04", "A01")
            if code in existing_results
        ]
        write_manifest(results)
        print(f"[DONE] {MANIFEST_PATH}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
