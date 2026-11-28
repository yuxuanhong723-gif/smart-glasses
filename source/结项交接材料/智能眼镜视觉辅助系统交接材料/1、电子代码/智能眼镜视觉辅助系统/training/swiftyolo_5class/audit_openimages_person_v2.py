"""Verify a SafeWalk v2 build and render every added image to audit sheets.

用途：
  校验 SafeWalk v2 数据集的 COCO 结构完整性（类别/ID 唯一性/bbox 越界/
  缺失文件/孤儿文件），并将 train 中所有新增的 Open Images（oi_ 前缀）
  图片渲染成网格化审计表（audit sheet）供人工审查。

运行环境/依赖：
  需要 Pillow（PIL）绘制审计表图片；其余为 Python 标准库。
  在云端主机执行。

用法示例：
    /root/miniconda3/bin/python audit_openimages_person_v2.py \
        --baseline /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2 \
        --dataset /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2_reviewed \
        --output /root/autodl-tmp/safewalk_openimages_v2_build/v2_reviewed_audit
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
from collections import Counter, defaultdict
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, ImageOps


EXPECTED_CATEGORIES = [(0, "pedestrian"), (1, "vehicle")]


def file_sha256(path: Path) -> str:
    """计算文件 SHA-256 摘要（分块读取，兼容大文件）。

    Args:
        path: 目标文件路径。

    Returns:
        小写十六进制 SHA-256 字符串。
    """
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def compare_split_bytes(baseline: Path, candidate: Path, split: str) -> list[str]:
    """逐字节比较两个数据集指定分片（valid/test）的文件树。

    先比较文件清单是否一致，再比较共有文件的大小与 SHA-256 内容。

    Args:
        baseline: 源数据集根目录。
        candidate: 目标数据集根目录。
        split: 分片名（"valid" / "test"）。

    Returns:
        错误信息列表；为空表示两个分片树逐字节一致。
    """
    errors = []
    for root in (baseline / split, candidate / split):
        if not root.exists():
            return [f"missing split directory: {root}"]
    baseline_files = {
        path.relative_to(baseline / split): path for path in (baseline / split).rglob("*") if path.is_file()
    }
    candidate_files = {
        path.relative_to(candidate / split): path for path in (candidate / split).rglob("*") if path.is_file()
    }
    if set(baseline_files) != set(candidate_files):
        errors.append(f"{split}: file list differs")
    for relative in sorted(set(baseline_files) & set(candidate_files)):
        left, right = baseline_files[relative], candidate_files[relative]
        if left.stat().st_size != right.stat().st_size or file_sha256(left) != file_sha256(right):
            errors.append(f"{split}: byte mismatch: {relative}")
    return errors


def validate_coco(dataset: Path, split: str, coordinate_tolerance: float = 0.01) -> tuple[dict, list[str]]:
    """校验指定分片的 COCO 标注结构完整性与标注质量。

    检查项：类别集合、图片/标注 ID 唯一性、bbox 合法性（非零面积、
    非负、不越界）、类别值、图片文件存在性、未标注图片记录、孤儿图片文件。

    Args:
        dataset: 数据集根目录。
        split: 分片名（"train" / "valid" / "test"）。
        coordinate_tolerance: 坐标越界容差（像素，默认 0.01）。

    Returns:
        (统计字典, 错误列表)：统计含 images/annotations/pedestrian/vehicle 数量。
    """
    errors = []
    annotation_path = dataset / split / "_annotations.coco.json"
    data = json.loads(annotation_path.read_text(encoding="utf-8"))
    # 类别集合必须严格等于预期的两类
    categories = sorted((row["id"], row["name"]) for row in data["categories"])
    if categories != EXPECTED_CATEGORIES:
        errors.append(f"{split}: unexpected categories {categories}")
    images = {row["id"]: row for row in data["images"]}
    if len(images) != len(data["images"]):
        errors.append(f"{split}: duplicate image ids")
    annotation_ids = [row["id"] for row in data["annotations"]]
    if len(set(annotation_ids)) != len(annotation_ids):
        errors.append(f"{split}: duplicate annotation ids")
    counts = Counter()
    referenced = set()
    for annotation in data["annotations"]:
        image = images.get(annotation["image_id"])
        if image is None:
            errors.append(f"{split}: annotation {annotation['id']} references missing image")
            continue
        x, y, width, height = annotation["bbox"]
        # bbox 必须为正面积、坐标非负、且不超出图片边界（允许容差）
        if width <= 0 or height <= 0 or x < -coordinate_tolerance or y < -coordinate_tolerance:
            errors.append(f"{split}: invalid bbox annotation {annotation['id']}")
        elif (
            x + width > image["width"] + coordinate_tolerance
            or y + height > image["height"] + coordinate_tolerance
        ):
            errors.append(f"{split}: out-of-bounds bbox annotation {annotation['id']}")
        if annotation["category_id"] not in (0, 1):
            errors.append(f"{split}: invalid category annotation {annotation['id']}")
        counts[annotation["category_id"]] += 1
        referenced.add(annotation["image_id"])
    for image in images.values():
        path = dataset / split / "images" / image["file_name"]
        if not path.is_file():
            errors.append(f"{split}: missing image {image['file_name']}")
        if image["id"] not in referenced:
            errors.append(f"{split}: unannotated image record {image['file_name']}")
    # 检查磁盘上是否存在 JSON 未列出的孤儿图片文件
    actual_files = {path.name for path in (dataset / split / "images").iterdir() if path.is_file()}
    listed_files = {row["file_name"] for row in images.values()}
    for orphan in sorted(actual_files - listed_files):
        errors.append(f"{split}: orphan image file {orphan}")
    return {
        "images": len(images),
        "annotations": len(data["annotations"]),
        "pedestrian": counts[0],
        "vehicle": counts[1],
    }, errors


def render_audit_sheets(dataset: Path, output: Path, columns: int = 6, rows: int = 5) -> dict:
    """把 train 中所有新增的 Open Images（oi_ 前缀）图片渲染成网格审计表。

    每张图片缩放填入 256x256 的格子，并用彩色框画出标注 bbox
    （行人=红色，车辆=蓝色），底部附注释栏（来源 ID/面积档/框数）。

    Args:
        dataset: 数据集根目录。
        output: 审计表输出目录（写入 JPG 与索引 CSV）。
        columns: 每张审计表的列数。
        rows: 每张审计表的行数。

    Returns:
        统计字典：sheets（张数）/ images（图片数）/ boxes（各类别框数）。
    """
    train = json.loads((dataset / "train" / "_annotations.coco.json").read_text(encoding="utf-8"))
    # 仅渲染新增的 Open Images 图片（file_name 以 oi_ 开头）
    images = [row for row in train["images"] if row["file_name"].startswith("oi_")]
    # 按 image_id 索引全部标注，便于逐图取框
    annotations = defaultdict(list)
    for annotation in train["annotations"]:
        annotations[annotation["image_id"]].append(annotation)
    # 加载 Open Images 源清单，补充面积档/框数字段到注释栏
    manifest_path = dataset / "openimages_source_manifest.csv"
    with manifest_path.open("r", encoding="utf-8-sig", newline="") as handle:
        manifest = {row["FileName"]: row for row in csv.DictReader(handle)}
    output.mkdir(parents=True, exist_ok=True)
    tile_width, tile_height, caption_height = 256, 256, 34
    per_sheet = columns * rows
    counts = Counter()
    index_rows = []
    for sheet_index in range(math.ceil(len(images) / per_sheet)):
        # 每张审计表容纳 per_sheet 张图片，居中缩放入 256x256 深色格子
        batch = images[sheet_index * per_sheet : (sheet_index + 1) * per_sheet]
        sheet = Image.new("RGB", (columns * tile_width, rows * (tile_height + caption_height)), "white")
        draw = ImageDraw.Draw(sheet)
        for position, image_row in enumerate(batch):
            source_path = dataset / "train" / "images" / image_row["file_name"]
            with Image.open(source_path) as source:
                source = ImageOps.exif_transpose(source).convert("RGB")
                source.thumbnail((tile_width, tile_height), Image.Resampling.LANCZOS)
                tile = Image.new("RGB", (tile_width, tile_height), (30, 30, 30))
                offset_x = (tile_width - source.width) // 2
                offset_y = (tile_height - source.height) // 2
                tile.paste(source, (offset_x, offset_y))
            # 原图坐标 → 缩放后瓦片坐标的换算系数
            scale_x = source.width / image_row["width"]
            scale_y = source.height / image_row["height"]
            tile_draw = ImageDraw.Draw(tile)
            for annotation in annotations[image_row["id"]]:
                x, y, width, height = annotation["bbox"]
                box = [
                    offset_x + x * scale_x,
                    offset_y + y * scale_y,
                    offset_x + (x + width) * scale_x,
                    offset_y + (y + height) * scale_y,
                ]
                # 行人（类别 0）红色框，车辆（类别 1）蓝色框
                color = (255, 70, 70) if annotation["category_id"] == 0 else (60, 150, 255)
                tile_draw.rectangle(box, outline=color, width=3)
                counts[annotation["category_id"]] += 1
            column, row = position % columns, position // columns
            paste_x, paste_y = column * tile_width, row * (tile_height + caption_height)
            sheet.paste(tile, (paste_x, paste_y))
            # 注释栏：ImageID + 面积档 + 行人/车辆框数
            meta = manifest.get(image_row["file_name"], {})
            caption = f"{image_row['file_name'][3:19]}  {meta.get('AreaBin', '?')}  P{meta.get('PersonBoxes', '?')} V{meta.get('VehicleBoxes', '?')}"
            draw.text((paste_x + 4, paste_y + tile_height + 6), caption, fill="black", font=ImageFont.load_default())
            index_rows.append(
                {"sheet": sheet_index, "position": position, "file_name": image_row["file_name"], **meta}
            )
        sheet.save(output / f"openimages_audit_{sheet_index:03d}.jpg", quality=90)
    # 输出审计表索引 CSV，便于回溯每张图片在哪个 sheet 的哪个位置
    with (output / "audit_sheet_index.csv").open("w", encoding="utf-8-sig", newline="") as handle:
        fields = list(index_rows[0].keys()) if index_rows else ["sheet", "position", "file_name"]
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        writer.writerows(index_rows)
    return {"sheets": math.ceil(len(images) / per_sheet), "images": len(images), "boxes": dict(counts)}


def main() -> None:
    """主入口：校验 COCO 结构 + 对比 valid/test 逐字节 + 渲染审计表。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    errors = []
    split_stats = {}
    # 依次校验 train/valid/test 三个分片的 COCO 结构
    for split in ("train", "valid", "test"):
        split_stats[split], split_errors = validate_coco(args.dataset, split)
        errors.extend(split_errors)
    # valid/test 必须与 baseline 逐字节一致（reviewed 只改 train）
    byte_errors = compare_split_bytes(args.baseline, args.dataset, "valid")
    byte_errors.extend(compare_split_bytes(args.baseline, args.dataset, "test"))
    errors.extend(byte_errors)
    sheet_stats = render_audit_sheets(args.dataset, args.output / "sheets")
    report = {
        "status": "pass" if not errors else "fail",
        "split_stats": split_stats,
        "valid_test_byte_identical": not byte_errors,
        "audit_sheets": sheet_stats,
        "errors": errors,
    }
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "verification_audit.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    print(json.dumps(report, ensure_ascii=False, indent=2))
    if errors:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
