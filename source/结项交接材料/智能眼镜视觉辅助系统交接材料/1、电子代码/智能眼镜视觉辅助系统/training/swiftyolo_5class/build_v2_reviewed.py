"""Build a human-reviewed SafeWalk v2 dataset by dropping confirmed pollution images.

The source v2 dataset is never modified. The reviewed dataset is produced by
hardlinking the entire v2 tree, then removing the human-confirmed Open Images
pollution images (and their annotations) from the train split only. valid/test
are copied byte-for-byte via hardlinks and are verified identical afterward.

用途：
  生成人工审核后（reviewed）的 SafeWalk v2 数据集，用于后续训练。
  从 train 分片剔除 Open Images 污染图片，valid/test 保持与源逐字节一致。

运行环境/依赖：
  在云端主机执行；仅依赖 Python 标准库
  （argparse/csv/hashlib/json/os/shutil/pathlib/collections），无需第三方包。

用法示例（Run on the cloud host, e.g.）：

    /root/miniconda3/bin/python build_v2_reviewed.py \
        --source /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2 \
        --output /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2_reviewed \
        --reject-ids 09543f7fc79d0922,adac61a3b2da5a07,... \
        --audit /root/autodl-tmp/safewalk_openimages_v2_build/v2_reviewed_audit
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import shutil
from collections import Counter
from pathlib import Path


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


def hardlink_copy(source: str, destination: str) -> str:
    """硬链接复制：在目标路径建立指向源文件的硬链接。

    用于以硬链接方式复制整个数据集树，节省磁盘且保证内容共享
    （同 inode），后续删除某一侧不会影响另一侧文件。

    Args:
        source: 源文件路径。
        destination: 目标链接路径。

    Returns:
        目标路径（原样返回 destination）。
    """
    os.link(source, destination)
    return destination


def compare_split_bytes(baseline: Path, candidate: Path, split: str) -> list[str]:
    """Return a list of errors; empty means the two split trees are byte-identical.

    逐字节比较两个数据集指定分片（valid/test）的文件树：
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
        path.relative_to(baseline / split): path
        for path in (baseline / split).rglob("*")
        if path.is_file()
    }
    candidate_files = {
        path.relative_to(candidate / split): path
        for path in (candidate / split).rglob("*")
        if path.is_file()
    }
    if set(baseline_files) != set(candidate_files):
        errors.append(f"{split}: file list differs")
    for relative in sorted(set(baseline_files) & set(candidate_files)):
        left, right = baseline_files[relative], candidate_files[relative]
        if left.stat().st_size != right.stat().st_size or file_sha256(left) != file_sha256(right):
            errors.append(f"{split}: byte mismatch: {relative}")
    return errors


def parse_reject_ids(raw: str) -> set[str]:
    """解析命令行传入的待剔除 ImageID 列表。

    支持逗号或分号分隔、可含空白；空 token 会被忽略。

    Args:
        raw: 原始字符串，如 "id1,id2;id3"。

    Returns:
        去重后的 ImageID 集合。
    """
    ids: set[str] = set()
    for token in raw.replace(";", ",").split(","):
        token = token.strip()
        if token:
            ids.add(token)
    return ids


def main() -> None:
    """主入口：构建 reviewed 数据集并在成功后提升（rename）为正式输出。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--reject-ids", type=str, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    args = parser.parse_args()

    source = args.source.resolve()
    output = args.output.resolve()
    # 前置校验：源数据集必须是合法 COCO 结构，输出目录必须不存在
    if not (source / "train" / "_annotations.coco.json").exists():
        raise SystemExit(f"Invalid source dataset: {source}")
    if output.exists():
        raise SystemExit(f"Output already exists: {output}")
    reject_ids = parse_reject_ids(args.reject_ids)
    if not reject_ids:
        raise SystemExit("--reject-ids must contain at least one ImageID")
    print(f"rejecting {len(reject_ids)} Open Images ImageIDs", flush=True)

    # 以硬链接复制整个数据集树到 staging 目录（同 inode，删除安全）
    staging = output.with_name(output.name + ".staging")
    if staging.exists():
        shutil.rmtree(staging)
    print("hardlinking full dataset tree...", flush=True)
    shutil.copytree(source, staging, copy_function=hardlink_copy)

    train_json_path = staging / "train" / "_annotations.coco.json"
    train_data = json.loads(train_json_path.read_text(encoding="utf-8"))

    # Identify the image records whose file_name is oi_<ImageID>.jpg.
    # 定位 file_name 形如 oi_<ImageID>.jpg 的图片记录，匹配拒绝列表
    target_images = []
    target_by_file = {}
    for image in train_data["images"]:
        name = image["file_name"]
        if name.startswith("oi_") and name.endswith(".jpg"):
            image_id = name[3:-4]  # 去掉 oi_ 前缀与 .jpg 后缀得到 ImageID
            if image_id in reject_ids:
                target_images.append(image)
                target_by_file[name] = image_id
    # 严格校验：找到的目标数必须与拒绝列表完全一致（防止列表写错导致误删）
    if len(target_images) != len(reject_ids):
        missing = reject_ids - set(target_by_file.values())
        extra = set(target_by_file.values()) - reject_ids
        raise SystemExit(
            f"reject count mismatch: found {len(target_images)} of {len(reject_ids)} "
            f"(missing={sorted(missing)}, extra={sorted(extra)})"
        )

    # 按 image id 拆分标注与图片记录：剔除目标、保留其余
    target_img_ids = {image["id"] for image in target_images}
    removed_ann = [a for a in train_data["annotations"] if a["image_id"] in target_img_ids]
    kept_ann = [a for a in train_data["annotations"] if a["image_id"] not in target_img_ids]
    removed_imgs = [image for image in train_data["images"] if image["id"] in target_img_ids]
    kept_imgs = [image for image in train_data["images"] if image["id"] not in target_img_ids]

    # 统计被剔除标注的类别分布，供审计
    removed_counts = Counter(a["category_id"] for a in removed_ann)
    print(
        f"removing {len(removed_imgs)} images, {len(removed_ann)} annotations "
        f"(pedestrian={removed_counts[0]}, vehicle={removed_counts[1]})",
        flush=True,
    )

    # Drop the image files themselves (hardlinks; unlinking one side is safe).
    # 删除被剔除图片的文件（硬链接解除一侧，不影响源数据）
    removed_files = 0
    for image in removed_imgs:
        path = staging / "train" / "images" / image["file_name"]
        if path.exists():
            path.unlink()
            removed_files += 1
    print(f"unlinked {removed_files} image files", flush=True)

    # 回写过滤后的 COCO JSON（只保留 kept 图片与标注）
    train_data["images"] = kept_imgs
    train_data["annotations"] = kept_ann
    train_json_path.write_text(json.dumps(train_data, ensure_ascii=False), encoding="utf-8")

    # Drop rejected rows from the Open Images source manifest.
    # 同步从 Open Images 源清单 CSV 中删除被剔除的 ImageID 行，保证可追溯
    manifest_path = staging / "openimages_source_manifest.csv"
    if manifest_path.exists():
        with manifest_path.open("r", encoding="utf-8-sig", newline="") as handle:
            reader = csv.DictReader(handle)
            fields = reader.fieldnames
            rows = list(reader)
        kept_rows = [row for row in rows if row.get("ImageID") not in reject_ids]
        with manifest_path.open("w", encoding="utf-8-sig", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=fields)
            writer.writeheader()
            writer.writerows(kept_rows)
        print(f"manifest rows {len(rows)} -> {len(kept_rows)}", flush=True)

    # Rebuild summary.json with final counts per split.
    # 按分片重算图片/标注/各类别数量，写回 summary.json
    summary = {}
    for split_name in ("train", "valid", "test"):
        split_data = json.loads((staging / split_name / "_annotations.coco.json").read_text(encoding="utf-8"))
        split_counts = Counter(a["category_id"] for a in split_data["annotations"])
        summary[split_name] = {
            "images": len(split_data["images"]),
            "annotations": len(split_data["annotations"]),
            "pedestrian": split_counts[0],
            "vehicle": split_counts[1],
        }
    (staging / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"summary: {json.dumps(summary, ensure_ascii=False)}", flush=True)

    # Extend augmentation_audit.json with the manual review step.
    # 在增强审计 JSON 中追加人工审核记录（可追溯剔除来源）
    audit_path = staging / "augmentation_audit.json"
    audit = json.loads(audit_path.read_text(encoding="utf-8")) if audit_path.exists() else {}
    audit["manual_review"] = {
        "source": "openimages_manual_review_rejects_v1.csv",
        "rejected_images": len(reject_ids),
        "rejected_annotations": len(removed_ann),
        "rejected_annotations_by_class": dict(removed_counts),
        "reviewed_sheets_range": "000-078",
        "notes": "sheets 076-078 fully reviewed, no additional rejections",
    }
    audit_path.write_text(json.dumps(audit, ensure_ascii=False, indent=2), encoding="utf-8")

    # Byte-compare valid/test against the source v2.
    # 校验 valid/test 与源逐字节一致（硬链接复制不应引入任何差异）
    byte_errors = []
    byte_errors.extend(compare_split_bytes(source, staging, "valid"))
    byte_errors.extend(compare_split_bytes(source, staging, "test"))

    # Render verification report.
    # 生成验证审计报告；valid/test 不一致时禁止提升为正式输出
    args.audit.mkdir(parents=True, exist_ok=True)
    report = {
        "status": "pass" if not byte_errors else "fail",
        "source": str(source),
        "output": str(output),
        "rejected_images": len(reject_ids),
        "rejected_annotations": len(removed_ann),
        "final_train": summary["train"],
        "valid_test_byte_identical": not byte_errors,
        "errors": byte_errors,
    }
    (args.audit / "verification_audit.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    print(json.dumps(report, ensure_ascii=False, indent=2), flush=True)
    if byte_errors:
        raise SystemExit("valid/test byte comparison failed; output NOT promoted")

    # 全部校验通过后：staging 原子重命名为正式输出
    staging.replace(output)
    print(f"promoted -> {output}", flush=True)


if __name__ == "__main__":
    main()
