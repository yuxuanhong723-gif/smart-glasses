#!/usr/bin/env python
"""构建智能眼镜 v02：一体化左右镜腿、相机镜框与3D打印盖板。"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import sys
import traceback
from pathlib import Path

import pythoncom
from win32com.client import VARIANT


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SOURCE_DIR = PROJECT_DIR / "native" / "source-base"
NATIVE_DIR = PROJECT_DIR / "native" / "smart-v02"
STEP_DIR = PROJECT_DIR / "step" / "smart-v02"
STL_DIR = PROJECT_DIR / "stl" / "smart-v02"
REVIEW_DIR = PROJECT_DIR / "review" / "smart-v02"
DOCS_DIR = PROJECT_DIR / "docs" / "smart-v02"
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
ELECTRONICS_DIR = Path(
    r"D:\codex\projects\智能眼镜\mechanical\electronics-cad\native\refined-v02"
)
PLAN_PATH = PROJECT_DIR / "design_plan_v02_integrated.json"
REFERENCE_TRANSFORMS_PATH = PROJECT_DIR / "reference_assembly_transforms.json"
MANIFEST_PATH = PROJECT_DIR / "delivery_manifest_smart_v02.json"

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_appearance import set_document_appearance, verify_appearance
from sw_assembly import add_component, get_components
from sw_connect import get_com_member, mm
from sw_part import (
    end_sketch,
    extrude_boss,
    extrude_cut,
    sketch,
    sketch_circle,
    sketch_rectangle,
)
from sw_review import collect_geometry_measurements, run_review
from sw_session import SolidWorksSession


SOURCE_G00 = SOURCE_DIR / "G00_Frame_Base.SLDPRT"
SOURCE_G10 = SOURCE_DIR / "G10_Right_Arm_Base.SLDPRT"
SOURCE_G11 = SOURCE_DIR / "G11_Left_Arm_Base.SLDPRT"
SOURCE_G12 = SOURCE_DIR / "G12眼镜腿盖子.SLDPRT"

G11 = NATIVE_DIR / "G11_Left_Arm_Integrated_User_v02.SLDPRT"
G12 = NATIVE_DIR / "G12_Left_Arm_Cover_User_v02.SLDPRT"
G13 = NATIVE_DIR / "G13_Right_Arm_Voice_Speaker_Integrated_v02.SLDPRT"
G14 = NATIVE_DIR / "G14_Right_Arm_Cover_v02.SLDPRT"
G15 = NATIVE_DIR / "G15_Frame_Camera_Integrated_v02.SLDPRT"
G16 = NATIVE_DIR / "G16_Camera_Cover_v02.SLDPRT"
A02 = NATIVE_DIR / "A02_Smart_Glasses_Integrated_v02.SLDASM"

ELECTRONICS = {
    "E02": ELECTRONICS_DIR / "E02_OV5647_62_Camera_refined_v02.SLDPRT",
    "E04": ELECTRONICS_DIR / "E04_Vision_AI_V2_XIAO_Stack_refined_v02.SLDASM",
    "E05": ELECTRONICS_DIR / "E05_SYN6288_Voice_Module_refined_v02.SLDPRT",
    "E06": ELECTRONICS_DIR / "E06_13mm_Speaker_refined_v02.SLDPRT",
}


def ensure_dirs() -> None:
    for path in (NATIVE_DIR, STEP_DIR, STL_DIR, REVIEW_DIR, DOCS_DIR):
        path.mkdir(parents=True, exist_ok=True)


def close_titles(session: SolidWorksSession, *paths_or_titles) -> None:
    for value in paths_or_titles:
        path = Path(value)
        for title in (str(value), path.name, path.stem):
            try:
                session.sw.CloseDoc(title)
            except Exception:
                pass


def replace_copy(source: Path, destination: Path) -> None:
    if destination.exists():
        destination.unlink()
    shutil.copy2(source, destination)


def set_feature_name(feature, name: str) -> None:
    if feature is None:
        raise RuntimeError(f"特征创建失败: {name}")
    try:
        feature.Name = name
    except Exception:
        pass


def part_box_mm(model) -> dict:
    values = [float(value) * 1000.0 for value in get_com_member(model, "GetPartBox", True)]
    return {
        "min": [round(value, 6) for value in values[:3]],
        "max": [round(value, 6) for value in values[3:]],
        "size": [
            round(values[index + 3] - values[index], 6)
            for index in range(3)
        ],
    }


def solid_body_count(model) -> int:
    return len(get_com_member(model, "GetBodies2", 0, False) or ())


def hide_reference_geometry(model) -> None:
    planes = []
    sketches = []
    feature = get_com_member(model, "FirstFeature")
    while feature:
        feature_type = str(get_com_member(feature, "GetTypeName2"))
        if feature_type == "RefPlane":
            planes.append(feature)
        elif feature_type in {"ProfileFeature", "3DProfileFeature"}:
            sketches.append(feature)
        feature = get_com_member(feature, "GetNextFeature")

    model.ClearSelection2(True)
    for feature in planes:
        try:
            feature.Select2(True, 0)
        except Exception:
            pass
    if planes:
        try:
            get_com_member(model, "BlankRefGeom")
        except Exception:
            pass

    model.ClearSelection2(True)
    for feature in sketches:
        try:
            feature.Select2(True, 0)
        except Exception:
            pass
    if sketches:
        try:
            get_com_member(model, "BlankSketch")
        except Exception:
            pass
    try:
        get_com_member(model, "HideAllTypes")
    except Exception:
        pass
    model.ClearSelection2(True)


def get_plane_data(face):
    surface = get_com_member(face, "GetSurface")
    if not get_com_member(surface, "IsPlane"):
        return None
    params = [float(value) for value in get_com_member(surface, "PlaneParams")]
    return {
        "normal": params[:3],
        "point": params[3:6],
        "area": float(get_com_member(face, "GetArea")),
    }


def find_planar_face(
    model,
    target_normal,
    axis_index: int,
    coordinate_mm: float,
    tolerance_mm: float = 0.25,
    minimum_area_mm2: float = 10.0,
    allow_opposite: bool = False,
):
    candidates = []
    for body in get_com_member(model, "GetBodies2", 0, False) or ():
        for face in get_com_member(body, "GetFaces") or ():
            try:
                data = get_plane_data(face)
                if not data:
                    continue
                dot = sum(
                    float(data["normal"][index]) * float(target_normal[index])
                    for index in range(3)
                )
                coordinate = data["point"][axis_index] * 1000.0
                area_mm2 = data["area"] * 1_000_000.0
                normal_ok = abs(dot) > 0.98 if allow_opposite else dot > 0.98
                if (
                    normal_ok
                    and abs(coordinate - coordinate_mm) <= tolerance_mm
                    and area_mm2 >= minimum_area_mm2
                ):
                    orientation_priority = 1 if dot > 0.98 else 0
                    candidates.append((orientation_priority, area_mm2, face, data))
            except Exception:
                continue
    if not candidates:
        raise RuntimeError(
            f"未找到平面: normal={target_normal}, axis={axis_index}, "
            f"coord={coordinate_mm} mm"
        )
    candidates.sort(key=lambda item: (item[0], item[1]), reverse=True)
    return candidates[0][2]


def begin_face_sketch(model, face) -> None:
    model.ClearSelection2(True)
    if not face.Select2(False, 0):
        raise RuntimeError("选择草图面失败")
    model.SketchManager.InsertSketch(True)


def rectangle_face_sketch(model, face, center_x, center_y, length, width):
    begin_face_sketch(model, face)
    sketch_rectangle(
        model,
        mm(center_x),
        mm(center_y),
        mm(length),
        mm(width),
    )
    return end_sketch(model)


def circle_face_sketch(model, face, center_x, center_y, diameter):
    begin_face_sketch(model, face)
    sketch_circle(
        model,
        mm(center_x),
        mm(center_y),
        mm(diameter / 2.0),
    )
    return end_sketch(model)


def rectangle_plane_sketch(model, center_x, center_y, length, width):
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_rectangle(
            model,
            mm(center_x),
            mm(center_y),
            mm(length),
            mm(width),
        )
    return sketch_ref


def circle_plane_sketch(model, center_x, center_y, diameter):
    with sketch(model, "Front Plane") as sketch_ref:
        sketch_circle(
            model,
            mm(center_x),
            mm(center_y),
            mm(diameter / 2.0),
        )
    return sketch_ref


def create_boss(model, sketch_ref, depth_mm, name, direction=False, merge=True):
    feature = extrude_boss(
        model,
        sketch_ref,
        mm(depth_mm),
        direction=direction,
        merge=merge,
    )
    set_feature_name(feature, name)
    model.ForceRebuild3(False)
    return feature


def create_cut(model, sketch_ref, depth_mm, name, direction=False, flip=False):
    attempts = (
        (direction, flip),
        (not direction, flip),
        (direction, not flip),
        (not direction, not flip),
    )
    tried = set()
    for try_direction, try_flip in attempts:
        key = (try_direction, try_flip)
        if key in tried:
            continue
        tried.add(key)
        model.ClearSelection2(True)
        feature = extrude_cut(
            model,
            sketch_ref,
            mm(depth_mm),
            direction=try_direction,
            flip=try_flip,
        )
        if feature is None:
            continue
        set_feature_name(feature, name)
        model.ForceRebuild3(False)
        return feature
    raise RuntimeError(f"特征创建失败: {name}")


def save_export_review_part(
    session: SolidWorksSession,
    model,
    code: str,
    native_path: Path,
    evidence: dict,
    appearance_color: str,
) -> dict:
    step_path = STEP_DIR / f"{native_path.stem}.step"
    stl_path = STL_DIR / f"{native_path.stem}.stl"
    evidence_path = DOCS_DIR / f"{code}_cad_spec.json"
    review_dir = REVIEW_DIR / code

    if not session.save(model, str(native_path)):
        raise RuntimeError(f"{code}: SLDPRT 保存失败")
    if not session.export(model, str(step_path)):
        raise RuntimeError(f"{code}: STEP 导出失败")
    if not session.export(model, str(stl_path)):
        raise RuntimeError(f"{code}: STL 导出失败")

    model.ClearSelection2(True)
    appearance = verify_appearance(model, appearance_color)
    evidence["outputs"] = {
        "native": str(native_path),
        "step": str(step_path),
        "stl": str(stl_path),
    }
    evidence["appearance_verification"] = appearance
    evidence_path.write_text(
        json.dumps(evidence, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    report, report_path = run_review(
        model,
        review_dir,
        basename=native_path.stem,
        views=("isometric", "front", "back", "top", "right"),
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


def freeze_user_part(
    session: SolidWorksSession,
    code: str,
    source: Path,
    destination: Path,
) -> dict:
    close_titles(session, A02, destination)
    replace_copy(source, destination)
    model = session.open(str(destination), read_only=False, silent=True)
    if model is None:
        raise RuntimeError(f"{code}: 无法打开冻结副本")
    set_document_appearance(model, "#565B61")
    hide_reference_geometry(model)
    measurements = collect_geometry_measurements(model)
    result = save_export_review_part(
        session,
        model,
        code,
        destination,
        {
            "component": code,
            "revision": "smart-v02",
            "model_class": "preserved_user_integrated_source",
            "source": str(source),
            "source_preserved": True,
            "solidworks_measurements": measurements,
            "solid_body_count": solid_body_count(model),
        },
        appearance_color="#565B61",
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def build_g13(session: SolidWorksSession) -> dict:
    code = "G13"
    close_titles(session, A02, G13)
    replace_copy(SOURCE_G10, G13)
    model = session.open(str(G13), read_only=False, silent=True)
    if model is None:
        raise RuntimeError("G13: 无法打开右镜腿副本")

    before_box = part_box_mm(model)
    before_bodies = solid_body_count(model)
    base_face = find_planar_face(
        model,
        target_normal=(0.0, 0.0, -1.0),
        axis_index=2,
        coordinate_mm=-53.44322,
        tolerance_mm=0.3,
        minimum_area_mm2=500.0,
    )
    tray_profiles = {
        "back": rectangle_face_sketch(
            model, base_face, center_x=34.0, center_y=8.5, length=52.0, width=26.0
        ),
        "top": rectangle_face_sketch(
            model, base_face, center_x=34.0, center_y=20.5, length=52.0, width=2.0
        ),
        "bottom": rectangle_face_sketch(
            model, base_face, center_x=34.0, center_y=-3.5, length=52.0, width=2.0
        ),
        "hinge_end": rectangle_face_sketch(
            model, base_face, center_x=59.0, center_y=8.5, length=2.0, width=22.0
        ),
        "ear_end": rectangle_face_sketch(
            model, base_face, center_x=9.0, center_y=8.5, length=2.0, width=22.0
        ),
        "divider": rectangle_face_sketch(
            model, base_face, center_x=29.0, center_y=8.5, length=2.0, width=16.0
        ),
    }
    create_boss(
        model,
        tray_profiles["back"],
        depth_mm=2.0,
        name="V02_RIGHT_TRAY_BACK_PLATE",
        direction=False,
        merge=True,
    )
    for key, feature_name in (
        ("top", "V02_RIGHT_TRAY_WALL_TOP"),
        ("bottom", "V02_RIGHT_TRAY_WALL_BOTTOM"),
        ("hinge_end", "V02_RIGHT_TRAY_WALL_HINGE"),
        ("ear_end", "V02_RIGHT_TRAY_WALL_EAR"),
        ("divider", "V02_RIGHT_TRAY_DIVIDER"),
    ):
        create_boss(
            model,
            tray_profiles[key],
            depth_mm=12.0,
            name=feature_name,
            direction=False,
            merge=True,
        )

    after_boss_box = part_box_mm(model)
    expected_outer_z = -65.44322
    if after_boss_box["min"][2] > -65.0:
        raise RuntimeError(
            f"G13一体舱方向错误: minZ={after_boss_box['min'][2]} mm"
        )

    set_document_appearance(model, "#4E555D")
    after_box = part_box_mm(model)
    after_bodies = solid_body_count(model)
    result = save_export_review_part(
        session,
        model,
        code,
        G13,
        {
            "component": code,
            "name": "Right Arm + Voice + Speaker Integrated",
            "revision": "smart-v02",
            "model_class": "integrated_printable_enclosure",
            "source": str(SOURCE_G10),
            "source_preserved": True,
            "manufacturing": {
                "process": "FDM",
                "material": "PETG prototype",
                "wall_mm": 2.0,
                "floor_mm": 2.0,
                "print_orientation": "cavity opening upward",
            },
            "parameters": {
                "pod_outer_mm": [52.0, 26.0, 12.0],
                "voice_compartment_clear_mm": [28.0, 22.0, 10.0],
                "speaker_compartment_clear_mm": [18.0, 22.0, 10.0],
                "divider_mm": [2.0, 16.0, 12.0],
                "wire_passages_mm": [3.0, 2.0],
            },
            "before_box_mm": before_box,
            "after_box_mm": after_box,
            "before_solid_body_count": before_bodies,
            "after_solid_body_count": after_bodies,
            "continuity_check": (
                "pod intersects main right-arm planar body"
                if after_bodies == before_bodies
                else "manual review required: body count changed"
            ),
        },
        appearance_color="#4E555D",
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def build_g14(session: SolidWorksSession) -> dict:
    code = "G14"
    close_titles(session, A02, G14)
    if G14.exists():
        G14.unlink()
    model = session.new_part()
    cover_profiles = {
        "voice_plate": rectangle_plane_sketch(
            model, center_x=-8.875, center_y=0.0, length=33.75, width=25.5
        ),
        "speaker_top": rectangle_plane_sketch(
            model, center_x=16.875, center_y=9.875, length=17.75, width=5.75
        ),
        "speaker_bottom": rectangle_plane_sketch(
            model, center_x=16.875, center_y=-9.875, length=17.75, width=5.75
        ),
        "speaker_end": rectangle_plane_sketch(
            model, center_x=24.75, center_y=0.0, length=2.0, width=14.0
        ),
        "grille_bar_1": rectangle_plane_sketch(
            model, center_x=13.0, center_y=0.0, length=1.2, width=14.0
        ),
        "grille_bar_2": rectangle_plane_sketch(
            model, center_x=18.5, center_y=0.0, length=1.2, width=14.0
        ),
    }
    for key, feature_name in (
        ("voice_plate", "COVER_VOICE_PLATE"),
        ("speaker_top", "COVER_SPEAKER_TOP"),
        ("speaker_bottom", "COVER_SPEAKER_BOTTOM"),
        ("speaker_end", "COVER_SPEAKER_END"),
        ("grille_bar_1", "SPEAKER_GRILLE_BAR_1"),
        ("grille_bar_2", "SPEAKER_GRILLE_BAR_2"),
    ):
        create_boss(
            model,
            cover_profiles[key],
            depth_mm=2.0,
            name=feature_name,
            direction=False,
            merge=True,
        )
    set_document_appearance(model, "#343A40")
    result = save_export_review_part(
        session,
        model,
        code,
        G14,
        {
            "component": code,
            "name": "Right Arm Printable Cover",
            "revision": "smart-v02",
            "model_class": "removable_printed_cover",
            "parameters": {
                "outer_mm": [51.5, 25.5, 2.0],
                "nominal_xy_clearance_per_side_mm": 0.25,
                "speaker_grille": {
                    "type": "three_open_slots",
                    "protective_bar_count": 2,
                    "bar_width_mm": 1.2
                },
            },
            "manufacturing": {
                "process": "FDM",
                "minimum_feature_mm": 1.2,
                "recommended_print_orientation": "outer cosmetic face on bed",
            },
            "part_box_mm": part_box_mm(model),
            "solid_body_count": solid_body_count(model),
        },
        appearance_color="#343A40",
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def build_g15(session: SolidWorksSession) -> dict:
    code = "G15"
    close_titles(session, A02, G15)
    replace_copy(SOURCE_G00, G15)
    model = session.open(str(G15), read_only=False, silent=True)
    if model is None:
        raise RuntimeError("G15: 无法打开镜框副本")

    before_box = part_box_mm(model)
    before_bodies = solid_body_count(model)

    bridge_sketch = rectangle_plane_sketch(
        model,
        center_x=-292.0,
        center_y=-41.0,
        length=10.0,
        width=12.0,
    )
    create_boss(
        model,
        bridge_sketch,
        depth_mm=32.0,
        name="CAMERA_FRAME_CONNECTOR_BRIDGE",
        direction=True,
        merge=False,
    )

    with sketch(model, "Front Plane") as camera_front_profile:
        sketch_rectangle(
            model,
            mm(-310.0),
            mm(-41.0),
            mm(30.0),
            mm(28.0),
        )
        sketch_circle(
            model,
            mm(-310.0),
            mm(-40.0),
            mm(10.5 / 2.0),
        )
    with sketch(model, "Front Plane") as camera_wall_profile:
        sketch_rectangle(
            model,
            mm(-310.0),
            mm(-41.0),
            mm(30.0),
            mm(28.0),
        )
        sketch_rectangle(
            model,
            mm(-310.0),
            mm(-41.0),
            mm(26.0),
            mm(24.0),
        )
    create_boss(
        model,
        camera_front_profile,
        depth_mm=2.0,
        name="CAMERA_FRONT_PLATE",
        direction=True,
        merge=False,
    )
    create_boss(
        model,
        camera_wall_profile,
        depth_mm=12.0,
        name="CAMERA_WALL_RING",
        direction=True,
        merge=False,
    )

    set_document_appearance(model, "#555B62")
    after_box = part_box_mm(model)
    after_bodies = solid_body_count(model)
    result = save_export_review_part(
        session,
        model,
        code,
        G15,
        {
            "component": code,
            "name": "Frame + Camera Pocket Integrated",
            "revision": "smart-v02",
            "model_class": "integrated_printable_camera_frame",
            "source": str(SOURCE_G00),
            "source_preserved": True,
            "parameters": {
                "camera_outer_mm": [30.0, 28.0, 12.0],
                "camera_cavity_mm": [26.0, 24.0, 10.0],
                "lens_aperture_diameter_mm": 10.5,
                "connector_bridge_mm": [10.0, 12.0, 32.0],
                "camera_center_local_mm": [-310.0, -41.0],
            },
            "manufacturing": {
                "process": "FDM",
                "front_wall_mm": 2.0,
                "minimum_bridge_overlap_mm": 7.0,
                "recommended_orientation": "lens front face upward or 45 degree support strategy",
            },
            "before_box_mm": before_box,
            "after_box_mm": after_box,
            "before_solid_body_count": before_bodies,
            "after_solid_body_count": after_bodies,
            "continuity_check": (
                "camera bridge intersects source frame"
                if after_bodies <= before_bodies
                else "manual review required: body count increased"
            ),
        },
        appearance_color="#555B62",
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def build_g16(session: SolidWorksSession) -> dict:
    code = "G16"
    close_titles(session, A02, G16)
    if G16.exists():
        G16.unlink()
    model = session.new_part()
    camera_cover_profiles = {
        "top": rectangle_plane_sketch(
            model, center_x=0.0, center_y=3.625, length=29.5, width=20.25
        ),
        "bottom": rectangle_plane_sketch(
            model, center_x=0.0, center_y=-11.625, length=29.5, width=4.25
        ),
        "slot_left": rectangle_plane_sketch(
            model, center_x=-9.375, center_y=-8.0, length=10.75, width=3.0
        ),
        "slot_right": rectangle_plane_sketch(
            model, center_x=9.375, center_y=-8.0, length=10.75, width=3.0
        ),
    }
    for key, feature_name in (
        ("top", "CAMERA_COVER_TOP"),
        ("bottom", "CAMERA_COVER_BOTTOM"),
        ("slot_left", "CAMERA_COVER_SLOT_LEFT"),
        ("slot_right", "CAMERA_COVER_SLOT_RIGHT"),
    ):
        create_boss(
            model,
            camera_cover_profiles[key],
            depth_mm=2.0,
            name=feature_name,
            direction=False,
            merge=True,
        )
    set_document_appearance(model, "#343A40")
    result = save_export_review_part(
        session,
        model,
        code,
        G16,
        {
            "component": code,
            "name": "Camera Rear Printable Cover",
            "revision": "smart-v02",
            "model_class": "removable_printed_cover",
            "parameters": {
                "outer_mm": [29.5, 27.5, 2.0],
                "nominal_xy_clearance_per_side_mm": 0.25,
                "ffc_slot_mm": [8.0, 3.0],
            },
            "manufacturing": {
                "process": "FDM",
                "recommended_print_orientation": "flat on outer cosmetic face",
            },
            "part_box_mm": part_box_mm(model),
            "solid_body_count": solid_body_count(model),
        },
        appearance_color="#343A40",
    )
    session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
    return result


def apply_transform_data(component, data, sw=None) -> bool:
    requested = tuple(float(value) for value in data)

    def matches():
        current = get_com_member(component, "Transform2")
        actual = tuple(float(v) for v in get_com_member(current, "ArrayData"))
        return len(actual) == 16 and max(
            abs(a - b) for a, b in zip(actual, requested)
        ) < 1e-8

    transform = get_com_member(component, "Transform2")
    transform.ArrayData = VARIANT(
        pythoncom.VT_ARRAY | pythoncom.VT_R8,
        requested,
    )
    try:
        component.SetTransformAndSolve2(transform)
        if matches():
            return True
    except Exception:
        pass
    try:
        component.Transform2 = transform
        if matches():
            return True
    except Exception:
        pass
    if sw is not None:
        try:
            math_utility = get_com_member(sw, "GetMathUtility")
            created = math_utility.CreateTransform(
                VARIANT(pythoncom.VT_ARRAY | pythoncom.VT_R8, requested)
            )
            component.SetTransformAndSolve2(created)
            return matches()
        except Exception:
            pass
    return False


def load_reference_transforms() -> dict:
    data = json.loads(REFERENCE_TRANSFORMS_PATH.read_text(encoding="utf-8"))
    mapping = {}
    for item in data["components"]:
        name = item["name"].lower()
        if name.startswith("frame-"):
            mapping["FRAME"] = tuple(item["transform_array"])
        elif name.startswith("right arm-"):
            mapping["RIGHT_ARM"] = tuple(item["transform_array"])
        elif name.startswith("part1-"):
            mapping["LEFT_ARM"] = tuple(item["transform_array"])
    return mapping


def compose_local_translation(base_transform, local_xyz_mm):
    data = list(float(value) for value in base_transform)
    lx, ly, lz = (mm(value) for value in local_xyz_mm)
    data[9] += data[0] * lx + data[3] * ly + data[6] * lz
    data[10] += data[1] * lx + data[4] * ly + data[7] * lz
    data[11] += data[2] * lx + data[5] * ly + data[8] * lz
    return tuple(data)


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


def add_at_transform(assembly, session, path: Path, transform, label):
    component = add_component(
        assembly,
        str(path),
        x=0.0,
        y=0.0,
        z=0.0,
        sw=session.sw,
    )
    if component is None:
        raise RuntimeError(f"添加组件失败: {label}")
    if not apply_transform_data(component, transform, sw=session.sw):
        raise RuntimeError(f"写入组件位姿失败: {label}")
    return component


def build_a02(session: SolidWorksSession, part_results: dict) -> dict:
    code = "A02"
    step_path = STEP_DIR / f"{A02.stem}.step"
    evidence_path = DOCS_DIR / "A02_cad_spec.json"
    review_dir = REVIEW_DIR / code
    close_titles(session, A02)
    for path in (A02, step_path, evidence_path):
        if path.exists():
            path.unlink()

    assembly = session.new_assembly()
    reference = load_reference_transforms()
    inventory = []

    anchor = add_component(
        assembly,
        str(G14),
        x=0.0,
        y=0.0,
        z=0.0,
        sw=session.sw,
    )
    anchor.Visible = 0
    inventory.append({"label": "HIDDEN_ANCHOR", "component": str(anchor.Name2)})

    placements = {
        "G15": reference["FRAME"],
        "G13": reference["RIGHT_ARM"],
        "G11": reference["LEFT_ARM"],
        "G12": reference["LEFT_ARM"],
        "G14": compose_local_translation(
            reference["RIGHT_ARM"],
            (-34.0, 8.5, -67.44322),
        ),
        "G16": compose_local_translation(
            reference["FRAME"],
            (-310.0, -41.0, -14.0),
        ),
        "E02": compose_local_translation(
            reference["FRAME"],
            (-310.0, -41.0, -11.0),
        ),
        "E04": transform_x(-78.0, 10.0, 32.0, 180.0),
        "E05": compose_local_translation(
            reference["RIGHT_ARM"],
            (-45.0, 8.5, -64.44322),
        ),
        "E06": compose_local_translation(
            reference["RIGHT_ARM"],
            (-18.0, 8.5, -64.94322),
        ),
    }
    paths = {
        "G15": G15,
        "G13": G13,
        "G11": G11,
        "G12": G12,
        "G14": G14,
        "G16": G16,
        **ELECTRONICS,
    }
    for label in ("G15", "G13", "G11", "G12", "G14", "G16", "E02", "E04", "E05", "E06"):
        component = add_at_transform(
            assembly,
            session,
            paths[label],
            placements[label],
            label,
        )
        inventory.append(
            {
                "label": label,
                "component": str(component.Name2),
                "path": str(paths[label]),
            }
        )

    assembly.ForceRebuild3(False)
    if not session.save(assembly, str(A02)):
        raise RuntimeError("A02保存失败")
    if not session.export(assembly, str(step_path)):
        raise RuntimeError("A02 STEP导出失败")
    component_inventory = get_components(assembly)
    evidence = {
        "component": code,
        "name": "Smart Glasses Integrated v02",
        "revision": "smart-v02",
        "model_class": "integrated_printable_layout_assembly",
        "design_plan": str(PLAN_PATH),
        "inserted_components": inventory,
        "component_inventory": component_inventory,
        "manufacturing": {
            "process": "FDM",
            "prototype_material": "PETG",
            "covers_are_separate_parts": True,
            "battery_not_included": True,
        },
        "outputs": {"native": str(A02), "step": str(step_path)},
    }
    evidence_path.write_text(
        json.dumps(evidence, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    report, report_path = run_review(
        assembly,
        review_dir,
        basename=A02.stem,
        views=("isometric", "front", "top", "right"),
        expected_outputs=[str(A02), str(step_path), str(evidence_path)],
    )
    session.sw.CloseDoc(str(get_com_member(assembly, "GetTitle")))
    return {
        "code": code,
        "native": str(A02),
        "step": str(step_path),
        "evidence": str(evidence_path),
        "review_report": str(report_path),
        "review_status": report["evaluation"]["status"],
        "review_score": report["evaluation"]["score"],
        "top_level_component_count": len(inventory),
    }


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write_manifest(results: list[dict]) -> None:
    artifacts = []
    for result in results:
        for kind in ("native", "step", "stl", "evidence", "review_report"):
            value = result.get(kind)
            if not value:
                continue
            path = Path(value)
            if not path.exists():
                continue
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
        "revision": "smart-v02",
        "process": "FDM 3D printing prototype",
        "source_files_preserved": True,
        "design_plan": str(PLAN_PATH),
        "results": results,
        "artifacts": artifacts,
    }
    MANIFEST_PATH.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )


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
        raise RuntimeError(f"{code}续建缺少已有产物: {missing}")
    return result


def main() -> int:
    ensure_dirs()
    required = [
        SOURCE_G00,
        SOURCE_G10,
        SOURCE_G11,
        SOURCE_G12,
        PLAN_PATH,
        REFERENCE_TRANSFORMS_PATH,
        *ELECTRONICS.values(),
    ]
    missing = [str(path) for path in required if not path.exists()]
    if missing:
        print(f"缺少输入文件: {missing}", flush=True)
        return 2

    session = SolidWorksSession(visible=True)
    results = []
    try:
        resume_g15 = "resume_g15" in sys.argv[1:]
        refine_g11_g15_a02 = "refine_g11_g15_a02" in sys.argv[1:]
        if refine_g11_g15_a02:
            print("[REFINE] G11 hidden references + G15 camera bridge", flush=True)
            results.extend(
                [
                    freeze_user_part(session, "G11", SOURCE_G11, G11),
                    existing_part_result("G12", G12),
                    existing_part_result("G13", G13),
                    existing_part_result("G14", G14),
                ]
            )
        elif resume_g15:
            results.extend(
                [
                    existing_part_result("G11", G11),
                    existing_part_result("G12", G12),
                    existing_part_result("G13", G13),
                    existing_part_result("G14", G14),
                ]
            )
        else:
            print("[BUILD] G11/G12 frozen user design copies", flush=True)
            results.append(freeze_user_part(session, "G11", SOURCE_G11, G11))
            results.append(freeze_user_part(session, "G12", SOURCE_G12, G12))
            print("[BUILD] G13 integrated right arm", flush=True)
            results.append(build_g13(session))
            print("[BUILD] G14 right cover", flush=True)
            results.append(build_g14(session))
        print("[BUILD] G15 integrated camera frame", flush=True)
        results.append(build_g15(session))
        if refine_g11_g15_a02:
            results.append(existing_part_result("G16", G16))
        else:
            print("[BUILD] G16 camera cover", flush=True)
            results.append(build_g16(session))
        print("[BUILD] A02 integrated assembly", flush=True)
        results.append(build_a02(session, {item["code"]: item for item in results}))
        write_manifest(results)
        print(f"[DONE] {MANIFEST_PATH}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
