"""Render a lightweight three-view preview of an STL/OBJ using Pillow."""

from __future__ import annotations

import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
import trimesh


def rotation_matrix(rx: float, ry: float, rz: float) -> np.ndarray:
    rx, ry, rz = map(math.radians, (rx, ry, rz))
    cx, sx = math.cos(rx), math.sin(rx)
    cy, sy = math.cos(ry), math.sin(ry)
    cz, sz = math.cos(rz), math.sin(rz)
    mx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    my = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    mz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return mz @ my @ mx


def render_view(mesh: trimesh.Trimesh, angles: tuple[float, float, float],
                label: str, size: int = 620) -> Image.Image:
    image = Image.new("RGB", (size, size), "#f5f3ee")
    draw = ImageDraw.Draw(image)

    vertices = np.asarray(mesh.vertices) @ rotation_matrix(*angles).T
    faces = np.asarray(mesh.faces)
    center = (vertices[:, :2].min(axis=0) + vertices[:, :2].max(axis=0)) / 2
    span = np.ptp(vertices[:, :2], axis=0)
    scale = (size * 0.78) / max(float(span.max()), 1e-9)
    points = (vertices[:, :2] - center) * scale + size / 2
    points[:, 1] = size - points[:, 1]

    face_vertices = vertices[faces]
    normals = np.cross(
        face_vertices[:, 1] - face_vertices[:, 0],
        face_vertices[:, 2] - face_vertices[:, 0],
    )
    normal_lengths = np.linalg.norm(normals, axis=1)
    normals = normals / np.maximum(normal_lengths[:, None], 1e-9)
    light = np.array([0.25, -0.4, 0.88])
    light /= np.linalg.norm(light)
    brightness = np.clip(normals @ light, -0.2, 1.0)
    depth_order = np.argsort(face_vertices[:, :, 2].mean(axis=1))

    for face_index in depth_order:
        polygon = [tuple(points[index]) for index in faces[face_index]]
        shade = int(105 + 95 * (brightness[face_index] + 0.2) / 1.2)
        color = (30, min(95, shade // 2), min(190, shade))
        draw.polygon(polygon, fill=color)

    draw.rounded_rectangle((18, 18, 138, 54), radius=10, fill="#ffffff")
    draw.text((34, 30), label, fill="#222222")
    return image


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: render_mesh_preview.py input.stl output.png")

    source = Path(sys.argv[1])
    destination = Path(sys.argv[2])
    loaded = trimesh.load(source, force="mesh", process=True)
    if not isinstance(loaded, trimesh.Trimesh):
        raise TypeError("input did not resolve to one mesh")

    panels = [
        render_view(loaded, (90, 0, 0), "Front"),
        render_view(loaded, (0, 0, 0), "Top"),
        render_view(loaded, (62, 0, -28), "Isometric"),
    ]
    output = Image.new("RGB", (sum(panel.width for panel in panels), panels[0].height))
    x = 0
    for panel in panels:
        output.paste(panel, (x, 0))
        x += panel.width
    destination.parent.mkdir(parents=True, exist_ok=True)
    output.save(destination, quality=95)


if __name__ == "__main__":
    main()
