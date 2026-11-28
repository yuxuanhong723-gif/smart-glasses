"""Build a five-class COCO dataset from the immutable ROD YOLO dataset."""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
from pathlib import Path

from PIL import Image

from training.swiftyolo_5class.class_mapping import CLASS_NAMES, remap_category


def remap_yolo_lines(lines: list[str]) -> list[tuple[int, float, float, float, float]]:
    """Keep supported YOLO records and return deployment ids with normalized boxes."""
    boxes: list[tuple[int, float, float, float, float]] = []
    for raw_line in lines:
        fields = raw_line.split()
        if len(fields) < 5 or len(fields) % 2 == 0:
            raise ValueError(f"Malformed YOLO label: {raw_line!r}")
        category_id = remap_category(int(fields[0]))
        if category_id is not None:
            values = [float(value) for value in fields[1:]]
            if len(values) == 4:
                x_center, y_center, width, height = values
            else:
                x_points = values[0::2]
                y_points = values[1::2]
                x_min, x_max = min(x_points), max(x_points)
                y_min, y_max = min(y_points), max(y_points)
                x_center = (x_min + x_max) / 2
                y_center = (y_min + y_max) / 2
                width = x_max - x_min
                height = y_max - y_min
            boxes.append((category_id, x_center, y_center, width, height))
    return boxes


def training_split_for(image_name: str) -> str:
    """Use a stable 80/20 hash split when ROD has no train directory content."""
    bucket = int(hashlib.sha256(image_name.encode("utf-8")).hexdigest()[:8], 16) % 10
    return "train" if bucket < 8 else "valid"


def _categories() -> list[dict]:
    return [{"id": index, "name": name, "supercategory": "obstacle"} for index, name in enumerate(CLASS_NAMES)]


def _image_for_label(images_dir: Path, label_path: Path) -> Path | None:
    for suffix in (".jpg", ".jpeg", ".png", ".JPG", ".JPEG", ".PNG"):
        candidate = images_dir / f"{label_path.stem}{suffix}"
        if candidate.exists():
            return candidate
    return None


def build_split(source_split: Path, destination_split: Path, image_name_filter=None) -> dict:
    """Copy supported images and write one COCO annotation file for a split."""
    images_dir = source_split / "images"
    labels_dir = source_split / "labels"
    output_images = destination_split / "images"
    output_images.mkdir(parents=True, exist_ok=True)

    document = {"images": [], "annotations": [], "categories": _categories()}
    annotation_id = 1
    image_id = 1
    skipped_missing_image = 0

    for label_path in sorted(labels_dir.glob("*.txt")):
        boxes = remap_yolo_lines(label_path.read_text(encoding="utf-8").splitlines())
        if not boxes:
            continue
        image_path = _image_for_label(images_dir, label_path)
        if image_path is None:
            skipped_missing_image += 1
            continue
        if image_name_filter is not None and not image_name_filter(image_path.name):
            continue
        with Image.open(image_path) as image:
            width, height = image.size
        destination_image = output_images / image_path.name
        if not destination_image.exists():
            shutil.copy2(image_path, destination_image)
        document["images"].append({"id": image_id, "file_name": f"images/{image_path.name}", "width": width, "height": height})
        for category_id, x_center, y_center, box_width, box_height in boxes:
            width_pixels = box_width * width
            height_pixels = box_height * height
            x_min = (x_center * width) - (width_pixels / 2)
            y_min = (y_center * height) - (height_pixels / 2)
            document["annotations"].append({
                "id": annotation_id,
                "image_id": image_id,
                "category_id": category_id,
                "bbox": [x_min, y_min, width_pixels, height_pixels],
                "area": width_pixels * height_pixels,
                "iscrowd": 0,
            })
            annotation_id += 1
        image_id += 1

    annotation_path = destination_split / "_annotations.coco.json"
    annotation_path.write_text(json.dumps(document, ensure_ascii=False), encoding="utf-8")
    return {"split": source_split.name, "images": len(document["images"]), "annotations": len(document["annotations"]), "skipped_missing_image": skipped_missing_image}


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    train_labels = list((args.source / "train" / "labels").glob("*.txt"))
    if train_labels:
        summary = [
            build_split(args.source / "train", args.output / "train"),
            build_split(args.source / "valid", args.output / "valid"),
        ]
    else:
        source_valid = args.source / "valid"
        summary = [
            build_split(source_valid, args.output / "train", lambda name: training_split_for(name) == "train"),
            build_split(source_valid, args.output / "valid", lambda name: training_split_for(name) == "valid"),
        ]
    summary.append(build_split(args.source / "test", args.output / "test"))
    (args.output / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
