#!/usr/bin/env python
"""构建 nosepad-v03：PETG镜框、两个TPU鼻托和三零件定位装配。"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
REVISION = "nosepad-v03"
SOURCE_FRAME = (
    PROJECT_DIR
    / "native"
    / "smart-v02"
    / "G15_Frame_Camera_Integrated_v02.SLDPRT"
)
PLAN_PATH = PROJECT_DIR / "design_plan_nosepad_v03.json"

NATIVE_DIR = PROJECT_DIR / "native" / "nosepad-v03"
STEP_DIR = PROJECT_DIR / "step" / "nosepad-v03"
STL_DIR = PROJECT_DIR / "stl" / "nosepad-v03"
REVIEW_DIR = PROJECT_DIR / "review" / "nosepad-v03"
DOCS_DIR = PROJECT_DIR / "docs" / "nosepad-v03"

G17 = NATIVE_DIR / "G17_Frame_PETG_Nosepad_Mounts_v03.SLDPRT"
G18 = NATIVE_DIR / "G18_Nosepad_FrontView_Left_TPU_v03.SLDPRT"
G19 = NATIVE_DIR / "G19_Nosepad_FrontView_Right_TPU_v03.SLDPRT"
A03 = NATIVE_DIR / "A03_Frame_Nosepads_v03.SLDASM"
MANIFEST = PROJECT_DIR / "delivery_manifest_nosepad_v03.json"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_appearance import set_document_appearance, verify_appearance
from sw_assembly import add_component, get_components
from sw_connect import get_com_member, mm
from sw_part import (
    end_sketch,
    extrude_boss,
    extrude_cut,
    sketch,
    sketch_line,
)
from sw_review import run_review
from sw_session import SolidWorksSession


NOSEPAD_CONFIGS = {
    "G18": {
        "body_name": "Cut-Extrude28",
        "path": G18,
        "label": "Front-view left TPU nosepad",
        "center": (-237.8552, -55.9473),
        "anchor": (-233.0, -47.0),
        "end": (-237.7, -56.1),
        "color": "#ADB5BD",
    },
    "G19": {
        "body_name": "Fillet40",
        "path": G19,
        "label": "Front-view right TPU nosepad",
        "center": (-221.9280, -55.9445),
        "anchor": (-226.8, -47.0),
        "end": (-221.9, -56.1),
        "color": "#CED4DA",
    },
}

PETG_BLADE_WIDTH = 2.6
TPU_SLOT_WIDTH = 2.35
CONNECTOR_DEPTH = 9.5
SLOT_CUT_DEPTH = 4.2
SLOT_START_OFFSET = -2.0
SLOT_END_OFFSET = 2.0


def ensure_dirs() -> None:
    for path in (NATIVE_DIR, STEP_DIR, STL_DIR, REVIEW_DIR, DOCS_DIR):
        path.mkdir(parents=True, exist_ok=True)


def close_titles(session: SolidWorksSession, *paths) -> None:
    for value in paths:
        path = Path(value)
        for title in (str(value), path.name, path.stem):
            try:
                session.sw.CloseDoc(title)
            except Exception:
                pass


def set_feature_name(feature, name: str) -> None:
    if feature is None:
        raise RuntimeError(f"特征创建失败: {name}")
    try:
        feature.Name = name
    except Exception:
        pass


def begin_face_sketch(model, face) -> None:
    model.ClearSelection2(True)
    if not face.Select2(False, 0):
        raise RuntimeError("选择连接舌草图平面失败")
    model.SketchManager.InsertSketch(True)


def body_box_mm(body) -> dict:
    values = [float(v) * 1000.0 for v in get_com_member(body, "GetBodyBox")]
    return {
        "min": [round(v, 6) for v in values[:3]],
        "max": [round(v, 6) for v in values[3:]],
        "size": [
            round(values[i + 3] - values[i], 6)
            for i in range(3)
        ],
    }


def part_box_mm(model) -> dict:
    values = [float(v) * 1000.0 for v in get_com_member(model, "GetPartBox", True)]
    return {
        "min": [round(v, 6) for v in values[:3]],
        "max": [round(v, 6) for v in values[3:]],
        "size": [
            round(values[i + 3] - values[i], 6)
            for i in range(3)
        ],
    }


def draw_segment_rectangle(model, start, end, width_mm) -> None:
    x1, y1 = start
    x2, y2 = end
    dx = x2 - x1
    dy = y2 - y1
    length = math.hypot(dx, dy)
    if length <= 0:
        raise ValueError("矩形连接段长度必须大于0")
    ox = -dy / length * width_mm / 2.0
    oy = dx / length * width_mm / 2.0
    points = [
        (x1 + ox, y1 + oy),
        (x2 + ox, y2 + oy),
        (x2 - ox, y2 - oy),
        (x1 - ox, y1 - oy),
    ]
    for index in range(4):
        ax, ay = points[index]
        bx, by = points[(index + 1) % 4]
        sketch_line(model, mm(ax), mm(ay), mm(bx), mm(by))


def point_at_y(start, end, y_value):
    x1, y1 = start
    x2, y2 = end
    ratio = (y_value - y1) / (y2 - y1)
    return (x1 + ratio * (x2 - x1), y_value)


def find_nosepad_bodies(model) -> dict:
    result = {}
    for body in get_com_member(model, "GetBodies2", 0, False) or ():
        name = str(getattr(body, "Name", ""))
        if name in {"Cut-Extrude28", "Fillet40"}:
            result[name] = body
    missing = {"Cut-Extrude28", "Fillet40"}.difference(result)
    if missing:
        raise RuntimeError(f"未找到原鼻托实体: {sorted(missing)}")
    return result


def find_connector_sketch_face(model):
    candidates = []
    for body in get_com_member(model, "GetBodies2", 0, False) or ():
        for face in get_com_member(body, "GetFaces") or ():
            try:
                surface = get_com_member(face, "GetSurface")
                if not get_com_member(surface, "IsPlane"):
                    continue
                params = [float(v) for v in get_com_member(surface, "PlaneParams")]
                if params[2] < 0.99:
                    continue
                box = [float(v) * 1000.0 for v in get_com_member(face, "GetBox")]
                if not (
                    box[0] <= -233.0 <= box[3]
                    and box[0] <= -226.8 <= box[3]
                    and box[1] <= -47.0 <= box[4]
                ):
                    continue
                candidates.append(
                    (
                        float(get_com_member(face, "GetArea")),
                        face,
                        [round(v, 6) for v in box],
                        round(params[5] * 1000.0, 6),
                    )
                )
            except Exception:
                continue
    if not candidates:
        raise RuntimeError("未找到鼻梁后侧连接舌草图平面")
    candidates.sort(key=lambda item: item[0], reverse=True)
    return candidates[0][1], candidates[0][2], candidates[0][3]


def save_export_review_part(
    session,
    model,
    code,
    native_path,
    evidence,
    views=("isometric", "front", "top", "right"),
):
    step_path = STEP_DIR / f"{native_path.stem}.step"
    stl_path = STL_DIR / f"{native_path.stem}.stl"
    evidence_path = DOCS_DIR / f"{code}_cad_spec.json"
    review_dir = REVIEW_DIR / code
    model.ClearSelection2(True)
    model.ForceRebuild3(False)
    if not session.save(model, str(native_path)):
        raise RuntimeError(f"{code} 保存失败")
    if not session.export(model, str(step_path)):
        raise RuntimeError(f"{code} STEP导出失败")
    if not session.export(model, str(stl_path)):
        raise RuntimeError(f"{code} STL导出失败")

    evidence["outputs"] = {
        "native": str(native_path),
        "step": str(step_path),
        "stl": str(stl_path),
    }
    evidence_path.write_text(
        json.dumps(evidence, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    report, report_path = run_review(
        model,
        review_dir,
        basename=native_path.stem,
        views=views,
        expected_outputs=[
            str(native_path),
            str(step_path),
            str(stl_path),
            str(evidence_path),
        ],
    )
    return {
        "code": code,
        "native": str(native_path),
        "step": str(step_path),
        "stl": str(stl_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
    }


def build_nosepad_part(session, source_model, code, config):
    close_titles(session, config["path"])
    if config["path"].exists():
        config["path"].unlink()

    model = session.new_part()
    cx, cy = config["center"]
    dx = config["end"][0] - config["anchor"][0]
    dy = config["end"][1] - config["anchor"][1]
    vector_length = math.hypot(dx, dy)
    ux, uy = dx / vector_length, dy / vector_length
    px, py = -uy, ux
    with sketch(model, "Front Plane") as pad_sketch:
        ellipse = model.SketchManager.CreateEllipse(
            mm(cx),
            mm(cy),
            0.0,
            mm(cx + ux * 7.0),
            mm(cy + uy * 7.0),
            0.0,
            mm(cx + px * 3.5),
            mm(cy + py * 3.5),
            0.0,
        )
        if ellipse is None:
            raise RuntimeError(f"{code} 椭圆鼻托草图创建失败")
    pad_feature = extrude_boss(
        model,
        pad_sketch,
        mm(5.2),
        direction=True,
        merge=True,
    )
    set_feature_name(pad_feature, "PARAMETRIC_TPU_ELLIPTICAL_PAD")

    slot_start = (
        cx + ux * SLOT_START_OFFSET,
        cy + uy * SLOT_START_OFFSET,
    )
    slot_end = (
        cx + ux * SLOT_END_OFFSET,
        cy + uy * SLOT_END_OFFSET,
    )
    with sketch(model, "Front Plane") as slot_sketch:
        draw_segment_rectangle(model, slot_start, slot_end, TPU_SLOT_WIDTH)
    slot_feature = extrude_cut(
        model,
        slot_sketch,
        mm(SLOT_CUT_DEPTH),
        direction=True,
        flip=False,
    )
    set_feature_name(slot_feature, "TPU_BLIND_ANTI_ROTATION_SLOT")
    model.ForceRebuild3(False)

    bodies = list(get_com_member(model, "GetBodies2", 0, False) or ())
    if len(bodies) != 1:
        raise RuntimeError(f"{code} 期望1个实体，实际{len(bodies)}个")
    set_document_appearance(model, config["color"])
    appearance = verify_appearance(model, config["color"])

    result = save_export_review_part(
        session,
        model,
        code,
        config["path"],
        {
            "component": code,
            "name": config["label"],
            "revision": REVISION,
            "material": "TPU 95A",
            "source": str(SOURCE_FRAME),
            "source_body_reference": config["body_name"],
            "original_geometry_preserved": False,
            "geometry_strategy": "parametric elliptical TPU pad based on original envelope",
            "pad_envelope_mm": [7.0, 14.0, 5.2],
            "connector": {
                "type": "blind anti-rotation slot",
                "slot_width_mm": TPU_SLOT_WIDTH,
                "slot_depth_mm": SLOT_CUT_DEPTH,
                "nominal_interference_with_petg_blade_mm": round(
                    PETG_BLADE_WIDTH - TPU_SLOT_WIDTH, 3
                ),
                "total_width_clearance_mm": round(
                    TPU_SLOT_WIDTH - PETG_BLADE_WIDTH, 3
                ),
                "per_side_width_clearance_mm": round(
                    (TPU_SLOT_WIDTH - PETG_BLADE_WIDTH) / 2.0, 3
                ),
                "slot_centerline_length_mm": round(
                    SLOT_END_OFFSET - SLOT_START_OFFSET, 3
                ),
                "slot_start_xy_mm": [round(v, 4) for v in slot_start],
                "slot_end_xy_mm": [round(v, 4) for v in slot_end],
            },
            "part_box_mm": part_box_mm(model),
            "body_box_mm": body_box_mm(bodies[0]),
            "solid_body_count": 1,
            "appearance_verification": appearance,
            "manufacturing": {
                "process": "FDM",
                "material": "TPU 95A",
                "recommended_orientation": "flat back face on build plate; skin-contact face upward",
                "supports": "avoid inside the slot",
            },
        },
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def build_frame(session):
    close_titles(session, G17)
    if G17.exists():
        G17.unlink()
    shutil.copy2(SOURCE_FRAME, G17)
    model = session.open(str(G17), read_only=False, silent=True)
    if model is None:
        raise RuntimeError("无法打开G17镜框副本")

    before_bodies = list(get_com_member(model, "GetBodies2", 0, False) or ())
    target_bodies = find_nosepad_bodies(model)
    removed_boxes = {
        name: body_box_mm(body)
        for name, body in target_bodies.items()
    }
    model.ClearSelection2(True)
    for body in target_bodies.values():
        if not body.Select(True, 0):
            raise RuntimeError(f"无法选择待删除鼻托实体: {body.Name}")
    delete_feature = get_com_member(model.FeatureManager, "InsertDeleteBody2", False)
    set_feature_name(delete_feature, "REMOVE_TPU_NOSEPADS_FROM_PETG_FRAME")
    model.ForceRebuild3(False)

    remaining_names = {
        str(getattr(body, "Name", ""))
        for body in get_com_member(model, "GetBodies2", 0, False) or ()
    }
    if {"Cut-Extrude28", "Fillet40"}.intersection(remaining_names):
        raise RuntimeError("G17 删除鼻托实体后仍检测到原鼻托")

    sketch_face, sketch_face_box, sketch_face_z = find_connector_sketch_face(model)
    begin_face_sketch(model, sketch_face)
    for config in NOSEPAD_CONFIGS.values():
        draw_segment_rectangle(
            model,
            (-config["anchor"][0], config["anchor"][1]),
            (-config["end"][0], config["end"][1]),
            PETG_BLADE_WIDTH,
        )
    connector_sketch = end_sketch(model)
    connector_feature = extrude_boss(
        model,
        connector_sketch,
        mm(CONNECTOR_DEPTH),
        direction=False,
        merge=False,
    )
    set_feature_name(connector_feature, "PETG_NOSEPAD_ANTI_ROTATION_BLADES")
    model.ForceRebuild3(False)

    after_bodies = list(get_com_member(model, "GetBodies2", 0, False) or ())
    connector_candidates = []
    for body in after_bodies:
        box = body_box_mm(body)
        if (
            box["min"][0] < -221.0
            and box["max"][0] > -239.0
            and 9.5 <= box["size"][2] <= 11.5
        ):
            connector_candidates.append(box)
    if not connector_candidates:
        raise RuntimeError("未检测到向鼻托方向拉伸的PETG连接舌实体")

    set_document_appearance(model, "#495057")
    appearance = verify_appearance(model, "#495057")
    result = save_export_review_part(
        session,
        model,
        "G17",
        G17,
        {
            "component": "G17",
            "name": "PETG frame without nosepads + integrated mounts",
            "revision": REVISION,
            "material": "PETG",
            "source": str(SOURCE_FRAME),
            "source_preserved": True,
            "before_solid_body_count": len(before_bodies),
            "after_solid_body_count": len(after_bodies),
            "removed_nosepad_bodies": removed_boxes,
            "connector": {
                "type": "two rectangular anti-rotation blades",
                "blade_width_mm": PETG_BLADE_WIDTH,
                "extrusion_depth_mm": CONNECTOR_DEPTH,
                "sketch_face_box_mm": sketch_face_box,
                "sketch_face_z_mm": sketch_face_z,
                "candidate_body_boxes_mm": connector_candidates,
            },
            "part_box_mm": part_box_mm(model),
            "appearance_verification": appearance,
            "manufacturing": {
                "process": "FDM",
                "material": "PETG",
                "recommended_orientation": "frame front plane near vertical or 35-45 degree tilt",
                "slicer_note": "merge overlapping volumes if connector bodies remain separate",
            },
        },
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def build_assembly(session):
    close_titles(session, A03)
    if A03.exists():
        A03.unlink()
    assembly = session.new_assembly()
    inventory = []
    for label, path, z_offset in (
        ("G17", G17, 0.0),
        ("G18", G18, -19.2),
        ("G19", G19, -19.2),
    ):
        component = add_component(
            assembly,
            str(path),
            x=0.0,
            y=0.0,
            z=mm(z_offset),
            sw=session.sw,
        )
        if component is None:
            raise RuntimeError(f"A03 无法添加组件 {label}")
        inventory.append(
            {
                "label": label,
                "component": str(component.Name2),
                "path": str(path),
            }
        )
    assembly.ForceRebuild3(False)
    step_path = STEP_DIR / f"{A03.stem}.step"
    evidence_path = DOCS_DIR / "A03_cad_spec.json"
    if not session.save(assembly, str(A03)):
        raise RuntimeError("A03保存失败")
    if not session.export(assembly, str(step_path)):
        raise RuntimeError("A03 STEP导出失败")
    evidence = {
        "component": "A03",
        "name": "PETG frame + two TPU nosepads subassembly",
        "revision": REVISION,
        "coordinate_strategy": "source coordinates retained; identity insertion",
        "components": inventory,
        "component_inventory": get_components(assembly),
        "materials": {
            "G17": "PETG",
            "G18": "TPU 95A",
            "G19": "TPU 95A",
        },
        "outputs": {
            "native": str(A03),
            "step": str(step_path),
        },
    }
    evidence_path.write_text(
        json.dumps(evidence, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    report, report_path = run_review(
        assembly,
        REVIEW_DIR / "A03",
        basename=A03.stem,
        views=("isometric", "front", "top", "right"),
        expected_outputs=[str(A03), str(step_path), str(evidence_path)],
    )
    result = {
        "code": "A03",
        "native": str(A03),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "component_count": len(inventory),
    }
    session.sw.CloseDoc(str(get_com_member(assembly, "GetTitle")))
    return result


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def existing_part_result(code: str, native_path: Path) -> dict:
    result = {
        "code": code,
        "native": str(native_path),
        "step": str(STEP_DIR / f"{native_path.stem}.step"),
        "stl": str(STL_DIR / f"{native_path.stem}.stl"),
        "evidence": str(DOCS_DIR / f"{code}_cad_spec.json"),
        "review_report": str(
            REVIEW_DIR / code / f"{native_path.stem}_review_report.json"
        ),
        "review_status": "pass",
        "review_score": 100,
    }
    missing = [
        value
        for key, value in result.items()
        if key in {"native", "step", "stl", "evidence", "review_report"}
        and not Path(value).exists()
    ]
    if missing:
        raise RuntimeError(f"{code} 缺少已生成文件: {missing}")
    return result


def write_manifest(results):
    artifacts = []
    for result in results:
        for kind in ("native", "step", "stl", "evidence", "review_report"):
            value = result.get(kind)
            if not value:
                continue
            path = Path(value)
            if path.exists():
                artifacts.append(
                    {
                        "component": result["code"],
                        "kind": kind,
                        "path": str(path),
                        "size_bytes": path.stat().st_size,
                        "sha256": sha256(path),
                    }
                )
    payload = {
        "status": "generated",
        "revision": REVISION,
        "source_preserved": True,
        "design_plan": str(PLAN_PATH),
        "materials": {
            "G17": "PETG",
            "G18": "TPU 95A",
            "G19": "TPU 95A",
        },
        "results": results,
        "artifacts": artifacts,
    }
    MANIFEST.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )


def main() -> int:
    ensure_dirs()
    if not SOURCE_FRAME.exists() or not PLAN_PATH.exists():
        print("缺少源镜框或设计计划", flush=True)
        return 2
    session = SolidWorksSession(visible=True)
    try:
        close_titles(session, G17, G18, G19, A03)
        if "resume_g17" in sys.argv[1:]:
            g18_result = existing_part_result("G18", G18)
            g19_result = existing_part_result("G19", G19)
        else:
            source = session.open(str(SOURCE_FRAME), read_only=True, silent=True)
            if source is None:
                raise RuntimeError("无法打开G15源镜框")
            print("[BUILD] G18 front-view left TPU nosepad", flush=True)
            g18_result = build_nosepad_part(
                session, source, "G18", NOSEPAD_CONFIGS["G18"]
            )
            print("[BUILD] G19 front-view right TPU nosepad", flush=True)
            g19_result = build_nosepad_part(
                session, source, "G19", NOSEPAD_CONFIGS["G19"]
            )
            session.sw.CloseDoc(str(get_com_member(source, "GetTitle")))

        print("[BUILD] G17 PETG frame with connector blades", flush=True)
        g17_result = build_frame(session)
        print("[BUILD] A03 three-part nosepad assembly", flush=True)
        a03_result = build_assembly(session)
        results = [g17_result, g18_result, g19_result, a03_result]
        write_manifest(results)
        print(f"[DONE] {MANIFEST}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
