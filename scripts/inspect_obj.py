"""Inspect an OBJ mesh and write a compact JSON report.

Usage:
    python inspect_obj.py input.obj report.json
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
import trimesh


def mesh_summary(name: str, mesh: trimesh.Trimesh) -> dict:
    extents = np.asarray(mesh.extents, dtype=float)
    edge_counts = np.bincount(mesh.edges_unique_inverse)
    boundary_edges = int(np.count_nonzero(edge_counts == 1))
    non_manifold_edges = int(np.count_nonzero(edge_counts > 2))
    return {
        "name": name,
        "vertices": int(len(mesh.vertices)),
        "faces": int(len(mesh.faces)),
        "extents": [round(float(value), 4) for value in extents],
        "watertight": bool(mesh.is_watertight),
        "winding_consistent": bool(mesh.is_winding_consistent),
        "boundary_edges": boundary_edges,
        "non_manifold_edges": non_manifold_edges,
        "euler_number": int(mesh.euler_number),
        "volume_if_watertight": (
            round(float(abs(mesh.volume)), 4) if mesh.is_watertight else None
        ),
    }


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: inspect_obj.py input.obj report.json")

    source = Path(sys.argv[1]).resolve()
    destination = Path(sys.argv[2]).resolve()
    # Processing merges coincident vertices and normalizes face data, which is
    # required before watertightness has practical meaning for 3D printing.
    loaded = trimesh.load(source, force="scene", process=True)

    if isinstance(loaded, trimesh.Trimesh):
        geometries = {"mesh": loaded}
    else:
        geometries = dict(loaded.geometry)

    summaries = [
        mesh_summary(name, mesh)
        for name, mesh in geometries.items()
        if isinstance(mesh, trimesh.Trimesh)
    ]

    bounds_min = np.min(
        np.vstack([np.asarray(mesh.bounds[0]) for mesh in geometries.values()]),
        axis=0,
    )
    bounds_max = np.max(
        np.vstack([np.asarray(mesh.bounds[1]) for mesh in geometries.values()]),
        axis=0,
    )
    overall_extents = bounds_max - bounds_min

    report = {
        "source": str(source),
        "source_size_bytes": source.stat().st_size,
        "geometry_count": len(summaries),
        "total_vertices": sum(item["vertices"] for item in summaries),
        "total_faces": sum(item["faces"] for item in summaries),
        "bounds_min": [round(float(value), 4) for value in bounds_min],
        "bounds_max": [round(float(value), 4) for value in bounds_max],
        "overall_extents_obj_units": [
            round(float(value), 4) for value in overall_extents
        ],
        "watertight_geometry_count": sum(item["watertight"] for item in summaries),
        "non_watertight_geometry_count": sum(
            not item["watertight"] for item in summaries
        ),
        "geometries": summaries,
    }
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(
        json.dumps(report, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(json.dumps({key: value for key, value in report.items() if key != "geometries"},
                     ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
