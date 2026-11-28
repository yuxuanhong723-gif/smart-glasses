#!/usr/bin/env python
"""Relocate the camera pocket to front-view right and add a brow wire channel."""

from __future__ import annotations

import array
import hashlib
import json
import shutil
import sys
import traceback
from pathlib import Path


PROJECT_DIR = Path(r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration")
SKILL_DIR = Path(r"D:\codex\skills\solidworks-automation-skill")
SOURCE = (
    PROJECT_DIR
    / "native"
    / "nosepad-v03-fitfix"
    / "G17_Frame_PETG_Nosepad_Mounts_v03_fitfix.SLDPRT"
)
PLAN = PROJECT_DIR / "design_plan_frame_routing_v04.json"
REVISION = "frame-routing-v04"

NATIVE_DIR = PROJECT_DIR / "native" / REVISION
STEP_DIR = PROJECT_DIR / "step" / REVISION
STL_DIR = PROJECT_DIR / "stl" / REVISION
DOCS_DIR = PROJECT_DIR / "docs" / REVISION
REVIEW_DIR = PROJECT_DIR / "review" / REVISION

G20 = NATIVE_DIR / "G20_Frame_RightCamera_BrowRouting_v04.SLDPRT"
G20_STEP = STEP_DIR / "G20_Frame_RightCamera_BrowRouting_v04.step"
G20_STL = STL_DIR / "G20_Frame_RightCamera_BrowRouting_v04.stl"
SPEC = DOCS_DIR / "G20_cad_spec.json"
MANIFEST = PROJECT_DIR / "delivery_manifest_frame_routing_v04.json"

FRAME_CENTER_X = -229.897021
OLD_CAMERA_CENTER = (-310.0, -41.0)
NEW_CAMERA_CENTER = (-149.794042, -41.0)
CAMERA_OUTER = (30.0, 28.0, 12.0)
CAMERA_CAVITY = (26.0, 24.0, 10.0)
LENS_APERTURE_DIAMETER = 10.5

CHANNEL_WIDTH_Z = 3.2
CHANNEL_HEIGHT_Y = 2.2
CHANNEL_Z = -25.5
END_PORT_DIAMETER = 4.0
PATH_POINTS = (
    (-160.0, -41.0, CHANNEL_Z),
    (-168.0, -41.0, CHANNEL_Z),
    (-180.0, -37.0, CHANNEL_Z),
    (-195.0, -33.0, CHANNEL_Z),
    (-215.0, -31.0, CHANNEL_Z),
    (FRAME_CENTER_X, -30.5, CHANNEL_Z),
    (-245.0, -31.0, CHANNEL_Z),
    (-265.0, -33.0, CHANNEL_Z),
    (-280.0, -37.0, CHANNEL_Z),
    (-291.0, -41.0, CHANNEL_Z),
    (-303.0, -41.0, CHANNEL_Z),
)

sys.path.insert(0, str(SKILL_DIR / "scripts"))

from sw_appearance import set_document_appearance, verify_appearance
from sw_connect import get_com_member, mm
from sw_part import extrude_boss, extrude_cut, sketch, sketch_circle, sketch_rectangle
from sw_review import run_review
from sw_session import SolidWorksSession


def ensure_dirs() -> None:
    for path in (NATIVE_DIR, STEP_DIR, STL_DIR, DOCS_DIR, REVIEW_DIR):
        path.mkdir(parents=True, exist_ok=True)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def set_feature_name(feature, name: str) -> None:
    if feature is None:
        raise RuntimeError(f"Feature creation failed: {name}")
    try:
        feature.Name = name
    except Exception:
        pass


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


def current_bodies(model):
    return list(get_com_member(model, "GetBodies2", 0, False) or ())


def delete_old_camera_bodies(model) -> dict:
    targets = {
        "CAMERA_WALL_RING",
        "CAMERA_FRONT_PLATE",
        "CAMERA_FRAME_CONNECTOR_BRIDGE",
    }
    selected = {}
    model.ClearSelection2(True)
    for body in current_bodies(model):
        name = str(getattr(body, "Name", ""))
        if name not in targets:
            continue
        selected[name] = body_box_mm(body)
        if not body.Select(True, 0):
            raise RuntimeError(f"Could not select old camera body: {name}")
    missing = sorted(targets.difference(selected))
    if missing:
        raise RuntimeError(f"Old camera bodies not found: {missing}")
    feature = get_com_member(model.FeatureManager, "InsertDeleteBody2", False)
    set_feature_name(feature, "REMOVE_OLD_LEFT_CAMERA_POCKET")
    model.ForceRebuild3(False)
    remaining = {str(getattr(body, "Name", "")) for body in current_bodies(model)}
    if targets.intersection(remaining):
        raise RuntimeError("One or more old camera bodies remain after delete-body")
    return selected


def create_boss(model, sketch_ref, depth_mm: float, name: str, merge: bool = False):
    feature = extrude_boss(
        model,
        sketch_ref,
        mm(depth_mm),
        direction=True,
        merge=merge,
    )
    set_feature_name(feature, name)
    model.ForceRebuild3(False)
    return feature


def build_right_camera_pocket(model) -> None:
    cx, cy = NEW_CAMERA_CENTER

    # Structural bridge spans from the right frame end toward the camera box.
    with sketch(model, "Front Plane") as bridge_sketch:
        sketch_rectangle(
            model,
            mm(-161.70),
            mm(-41.0),
            mm(7.2),
            mm(13.0),
        )
    create_boss(
        model,
        bridge_sketch,
        32.0,
        "RIGHT_CAMERA_FRAME_CONNECTOR_BRIDGE",
        merge=False,
    )

    with sketch(model, "Front Plane") as front_profile:
        sketch_rectangle(
            model,
            mm(cx),
            mm(cy),
            mm(CAMERA_OUTER[0]),
            mm(CAMERA_OUTER[1]),
        )
        sketch_circle(
            model,
            mm(cx),
            mm(cy + 1.0),
            mm(LENS_APERTURE_DIAMETER / 2.0),
        )
    create_boss(
        model,
        front_profile,
        2.0,
        "RIGHT_CAMERA_FRONT_PLATE",
        merge=False,
    )

    with sketch(model, "Front Plane") as wall_profile:
        sketch_rectangle(
            model,
            mm(cx),
            mm(cy),
            mm(CAMERA_OUTER[0]),
            mm(CAMERA_OUTER[1]),
        )
        sketch_rectangle(
            model,
            mm(cx),
            mm(cy),
            mm(CAMERA_CAVITY[0]),
            mm(CAMERA_CAVITY[1]),
        )
    create_boss(
        model,
        wall_profile,
        CAMERA_OUTER[2],
        "RIGHT_CAMERA_WALL_RING",
        merge=False,
    )


def create_3d_profile(model):
    x0, y0, z0 = PATH_POINTS[0]
    half_w = CHANNEL_WIDTH_Z / 2.0
    half_h = CHANNEL_HEIGHT_Y / 2.0
    # Printable D/roof profile in a plane normal to the mainly X-directed path.
    points = (
        (x0, y0 - half_h, z0 - half_w),
        (x0, y0 - half_h, z0 + half_w),
        (x0, y0 + 0.45, z0 + half_w),
        (x0, y0 + half_h, z0 + 0.55),
        (x0, y0 + half_h, z0 - 0.55),
        (x0, y0 + 0.45, z0 - half_w),
    )
    manager = model.SketchManager
    manager.Insert3DSketch(True)
    sketch_obj = manager.ActiveSketch
    if sketch_obj is None:
        raise RuntimeError("Could not start 3D profile sketch")
    sketch_name = str(getattr(sketch_obj, "Name", ""))
    if not sketch_name:
        raise RuntimeError("Could not read 3D profile sketch name")
    for index in range(len(points)):
        start = points[index]
        end = points[(index + 1) % len(points)]
        segment = manager.CreateLine(
            mm(start[0]),
            mm(start[1]),
            mm(start[2]),
            mm(end[0]),
            mm(end[1]),
            mm(end[2]),
        )
        if segment is None:
            raise RuntimeError("Could not create D-profile segment")
    manager.Insert3DSketch(True)
    feature = model.FeatureByName(sketch_name)
    set_feature_name(feature, "SKETCH_BROW_CHANNEL_D_PROFILE")
    return feature


def create_3d_path(model):
    manager = model.SketchManager
    manager.Insert3DSketch(True)
    sketch_obj = manager.ActiveSketch
    if sketch_obj is None:
        raise RuntimeError("Could not start 3D path sketch")
    sketch_name = str(getattr(sketch_obj, "Name", ""))
    if not sketch_name:
        raise RuntimeError("Could not read 3D path sketch name")
    created = 0
    for start, end in zip(PATH_POINTS, PATH_POINTS[1:]):
        segment = manager.CreateLine(
            mm(start[0]),
            mm(start[1]),
            mm(start[2]),
            mm(end[0]),
            mm(end[1]),
            mm(end[2]),
        )
        if segment is None:
            raise RuntimeError("Could not create brow routing path segment")
        created += 1
    if created != len(PATH_POINTS) - 1:
        raise RuntimeError("Incomplete brow routing path")
    manager.Insert3DSketch(True)
    feature = model.FeatureByName(sketch_name)
    set_feature_name(feature, "SKETCH_BROW_CHANNEL_PATH")
    return feature


def create_swept_channel(model):
    path = create_3d_path(model)
    model.ClearSelection2(True)
    if not path.Select2(False, 4):
        raise RuntimeError("Could not select path for sweep")

    feature = model.FeatureManager.InsertCutSwept5(
        False,  # Propagate
        True,   # Alignment
        0,      # Follow path
        True,   # Keep tangency
        False,  # Advanced smoothing
        0,      # Start matching
        0,      # End matching
        False,  # Thin body
        0.0,
        0.0,
        0,
        0,      # Path alignment
        False,  # Feature scope
        True,   # Auto-select bodies
        0.0,    # Twist angle
        True,   # Merge smooth faces
        False,  # Assembly feature scope
        True,   # Auto-select components
        False,  # Propagate to parts
        True,   # Circular profile
        mm(CHANNEL_WIDTH_Z),
        0,
    )
    if feature is None:
        raise RuntimeError("SolidWorks InsertCutSwept5 returned None")
    set_feature_name(feature, "BROW_INTERNAL_ROUND_WIRE_CHANNEL")
    model.ForceRebuild3(False)
    return feature


def create_end_port(model, x: float, y: float, name: str):
    with sketch(model, "Front Plane") as port_sketch:
        sketch_circle(
            model,
            mm(x),
            mm(y),
            mm(END_PORT_DIAMETER / 2.0),
        )
    feature = extrude_cut(
        model,
        port_sketch,
        mm(40.0),
        direction=True,
        flip=False,
    )
    if feature is None:
        raise RuntimeError(f"Could not create end port: {name}")
    set_feature_name(feature, name)
    model.ForceRebuild3(False)
    return feature


def find_feature(model, name: str):
    try:
        return model.FeatureByName(name)
    except Exception:
        return None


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
    for item in planes:
        try:
            item.Select2(True, 0)
        except Exception:
            pass
    if planes:
        try:
            get_com_member(model, "BlankRefGeom")
        except Exception:
            pass

    model.ClearSelection2(True)
    for item in sketches:
        try:
            item.Select2(True, 0)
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


def main() -> int:
    ensure_dirs()
    if not SOURCE.exists() or not PLAN.exists():
        print("Missing source G17 or design plan", flush=True)
        return 2

    source_hash_before = sha256(SOURCE)
    if G20.exists():
        G20.unlink()
    shutil.copy2(SOURCE, G20)

    session = SolidWorksSession(visible=True)
    model = None
    try:
        for title in (G20.name, G20.stem):
            try:
                session.sw.CloseDoc(title)
            except Exception:
                pass
        model = session.open(str(G20), read_only=False, silent=True)
        if model is None:
            raise RuntimeError("Could not open G20 working copy")

        before_box = part_box_mm(model)
        before_body_count = len(current_bodies(model))
        removed_camera = delete_old_camera_bodies(model)
        build_right_camera_pocket(model)
        create_swept_channel(model)
        create_end_port(model, PATH_POINTS[0][0], PATH_POINTS[0][1], "RIGHT_CAMERA_WIRE_ENTRY_PORT")

        for feature_name in (
            "RIGHT_CAMERA_FRAME_CONNECTOR_BRIDGE",
            "RIGHT_CAMERA_FRONT_PLATE",
            "RIGHT_CAMERA_WALL_RING",
            "BROW_INTERNAL_ROUND_WIRE_CHANNEL",
            "RIGHT_CAMERA_WIRE_ENTRY_PORT",
        ):
            if find_feature(model, feature_name) is None:
                raise RuntimeError(f"Missing verification feature: {feature_name}")

        model.ForceRebuild3(False)
        hide_reference_geometry(model)
        set_document_appearance(model, "#495057")
        appearance = verify_appearance(model, "#495057")
        after_bodies = current_bodies(model)
        after_box = part_box_mm(model)
        body_inventory = {
            str(getattr(body, "Name", "")): body_box_mm(body)
            for body in after_bodies
        }

        evidence = {
            "component": "G20",
            "name": "PETG frame with front-view-right camera and brow routing",
            "revision": REVISION,
            "source": str(SOURCE),
            "source_sha256_before": source_hash_before,
            "source_preserved": True,
            "side_definition": "front-view left/right",
            "layout": {
                "left": "Vision AI module",
                "right": "Voice module plus camera",
            },
            "camera": {
                "old_center_xy_mm": list(OLD_CAMERA_CENTER),
                "new_center_xy_mm": list(NEW_CAMERA_CENTER),
                "outer_mm": list(CAMERA_OUTER),
                "clear_cavity_mm": list(CAMERA_CAVITY),
                "lens_aperture_diameter_mm": LENS_APERTURE_DIAMETER,
                "removed_old_camera_body_boxes_mm": removed_camera,
            },
            "routing": {
                "profile": "round",
                "diameter_mm": CHANNEL_WIDTH_Z,
                "end_port_diameter_mm": END_PORT_DIAMETER,
                "left_exit": "sweep path breaks through the left temple end face",
                "path_points_mm": [list(point) for point in PATH_POINTS],
                "feature_names": [
                    "BROW_INTERNAL_ROUND_WIRE_CHANNEL",
                    "RIGHT_CAMERA_WIRE_ENTRY_PORT",
                ],
            },
            "before_part_box_mm": before_box,
            "after_part_box_mm": after_box,
            "before_solid_body_count": before_body_count,
            "after_solid_body_count": len(after_bodies),
            "after_body_inventory": body_inventory,
            "appearance_verification": appearance,
            "manufacturing": {
                "process": "FDM",
                "material": "PETG",
                "nominal_minimum_wall_mm": 1.2,
                "channel_support_strategy": (
                    "3.2 mm small circular tunnel; bridge-print without trapped support"
                ),
                "hardware_warning": (
                    "Stock OV5647 15-pin CSI ribbon is wider than this small "
                    "internal harness channel; validate the final cable strategy."
                ),
            },
            "outputs": {
                "native": str(G20),
                "step": str(G20_STEP),
                "stl": str(G20_STL),
            },
        }
        SPEC.write_text(
            json.dumps(evidence, ensure_ascii=False, indent=2),
            encoding="utf-8",
        )

        if not session.save(model, str(G20)):
            raise RuntimeError("Could not save G20")
        if not session.export(model, str(G20_STEP)):
            raise RuntimeError("Could not export G20 STEP")
        if not session.export(model, str(G20_STL)):
            raise RuntimeError("Could not export G20 STL")

        report, report_path = run_review(
            model,
            str(REVIEW_DIR / "G20"),
            basename=G20.stem,
            expected_outputs=[str(G20), str(G20_STEP), str(G20_STL), str(SPEC)],
        )
        source_hash_after = sha256(SOURCE)
        if source_hash_before != source_hash_after:
            raise RuntimeError("Source G17 changed during build")

        manifest = {
            "status": "generated",
            "revision": REVISION,
            "source_preserved": True,
            "source": str(SOURCE),
            "source_sha256": source_hash_after,
            "design_plan": str(PLAN),
            "review_status": report.get("evaluation", {}).get("status"),
            "review_report": str(report_path),
            "artifacts": [],
        }
        for kind, path in (
            ("native", G20),
            ("step", G20_STEP),
            ("stl", G20_STL),
            ("evidence", SPEC),
            ("review_report", Path(report_path)),
        ):
            manifest["artifacts"].append(
                {
                    "kind": kind,
                    "path": str(path),
                    "size_bytes": path.stat().st_size,
                    "sha256": sha256(path),
                }
            )
        MANIFEST.write_text(
            json.dumps(manifest, ensure_ascii=False, indent=2),
            encoding="utf-8",
        )
        print(f"[DONE] {G20}", flush=True)
        print(f"[REVIEW] {report_path}", flush=True)
        return 0
    except Exception:
        traceback.print_exc()
        return 1
    finally:
        if model is not None:
            try:
                session.sw.CloseDoc(str(get_com_member(model, "GetTitle")))
            except Exception:
                pass


if __name__ == "__main__":
    raise SystemExit(main())
