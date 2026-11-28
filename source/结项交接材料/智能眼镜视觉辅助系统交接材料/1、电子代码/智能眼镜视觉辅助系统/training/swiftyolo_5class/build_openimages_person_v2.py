"""Build a traceable Open Images MIAP person augmentation for SafeWalk.

The baseline dataset is never modified. Open Images additions are placed in the
training split only; validation and test are copied byte-for-byte via hardlinks.
Large Open Images CSV files are streamed and only selected rows are cached.

用途：
  为 SafeWalk 两分类（行人/车辆）数据集构建可追溯的 Open Images 行人增强：
  从 Open Images MIAP 行人标注筛选候选图片 → 并行分块读取官方大 CSV
  提取车辆框与元数据 → 下载图片 → 去重（SHA-256/dHash）→ 按面积档配比
  选入 train 分片，并生成完整审计清单。

运行环境/依赖：
  需要 Pillow（PIL）；其余为 Python 标准库。
  需要网络访问 Open Images 存储桶与官方 CSV。在云端主机执行。

用法示例：
    /root/miniconda3/bin/python build_openimages_person_v2.py \
        --baseline /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2 \
        --output /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2_reviewed_plus_oi \
        --cache /root/autodl-tmp/oi_cache \
        --large 2000 --medium 1400 --small 600
"""

from __future__ import annotations

import argparse
import base64
import csv
import hashlib
import json
import os
import random
import shutil
import tempfile
import urllib.request
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Iterable

from PIL import Image, ImageOps


MIAP_BOXES_URL = (
    "https://storage.googleapis.com/openimages/open_images_extended_miap/"
    "open_images_extended_miap_boxes_train.csv"
)
OI_BOXES_URL = "https://storage.googleapis.com/openimages/v6/oidv6-train-annotations-bbox.csv"
OI_METADATA_URL = (
    "https://storage.googleapis.com/openimages/2018_04/train/"
    "train-images-boxable-with-rotation.csv"
)
OI_CLASSES_URL = "https://storage.googleapis.com/openimages/v5/class-descriptions-boxable.csv"
OI_IMAGE_URL = "https://open-images-dataset.s3.amazonaws.com/train/{image_id}.jpg"
PERSON_MID = "/m/01g317"
VEHICLE_NAMES = {"Car", "Bus", "Truck", "Van", "Taxi", "Ambulance"}
REJECT_NAMES = {"Bicycle", "Motorcycle"}
CATEGORIES = [
    {"id": 0, "name": "pedestrian", "supercategory": "obstacle"},
    {"id": 1, "name": "vehicle", "supercategory": "obstacle"},
]
IMAGE_SUFFIXES = {".jpg", ".jpeg", ".png", ".bmp", ".webp"}


def area_bin(area: float) -> str:
    """把归一化面积映射到分档（large/medium/small），用于配额控制。

    Args:
        area: 归一化框面积（0~1）。

    Returns:
        分档名："large"（>=0.15）/ "medium"（>=0.03）/ "small"。
    """
    if area >= 0.15:
        return "large"
    if area >= 0.03:
        return "medium"
    return "small"


def valid_normalized_box(row: dict[str, str]) -> bool:
    """校验一行的归一化 bbox 是否合法（0<=xmin<xmax<=1 且面积>0）。

    Args:
        row: Open Images CSV 行（含 XMin/XMax/YMin/YMax 键）。

    Returns:
        True 表示 bbox 合法。
    """
    try:
        xmin, xmax = float(row["XMin"]), float(row["XMax"])
        ymin, ymax = float(row["YMin"]), float(row["YMax"])
    except (KeyError, TypeError, ValueError):
        return False
    return 0 <= xmin < xmax <= 1 and 0 <= ymin < ymax <= 1 and (xmax - xmin) * (ymax - ymin) > 0


def is_real_single_person(row: dict[str, str]) -> bool:
    """判断是否为一个「真实、非群组、非描绘」的单人标注。

    过滤条件：类别为行人 MID、置信度为 1、非 IsGroupOf、
    非 IsDepiction（插画/渲染图）、bbox 合法。

    Args:
        row: MIAP 行人标注 CSV 行。

    Returns:
        True 表示符合真实单人条件。
    """
    depiction = row.get("IsDepictionOf", row.get("IsDepiction", "0"))
    return (
        row.get("LabelName") == PERSON_MID
        and row.get("Confidence", "1") == "1"
        and row.get("IsGroupOf", "0") != "1"
        and depiction != "1"
        and valid_normalized_box(row)
    )


def normalized_box(row: dict[str, str]) -> list[float]:
    """提取行的归一化 bbox 为 [XMin, XMax, YMin, YMax]。

    Args:
        row: Open Images CSV 行。

    Returns:
        归一化坐标列表（float）。
    """
    return [float(row[k]) for k in ("XMin", "XMax", "YMin", "YMax")]


def deterministic_rank(image_id: str, seed: int) -> str:
    """为候选图片生成确定性排序键（种子+ID 的 SHA-256 摘要）。

    保证同一种子下排序稳定、可复现，便于分批选取。

    Args:
        image_id: Open Images ImageID。
        seed: 随机种子。

    Returns:
        十六进制排序键字符串。
    """
    return hashlib.sha256(f"{seed}:{image_id}".encode()).hexdigest()


def select_candidates(
    rows: Iterable[dict[str, str]], quotas: dict[str, int], seed: int, reserve_factor: float
) -> tuple[dict[str, list[list[float]]], dict]:
    """从 MIAP 行人标注中筛选候选图片并按面积档预留配额。

    分组过滤：剔除含描绘（IsDepiction）、含群组（IsGroupOf）的图片；
    每图只保留真实单人框，且人数不超过 3。候选按面积档分组，
    每个档位按确定性排序选取（配额 × reserve_factor）作为预留。

    Args:
        rows: MIAP 行人标注行迭代器。
        quotas: 各面积档目标数量（large/medium/small）。
        seed: 确定性排序种子。
        reserve_factor: 预留倍率（因后续去重/下载失败会淘汰，需多留）。

    Returns:
        (selected, audit)：selected 为 {image_id: [归一化框,...]}，
        audit 为候选统计与各档拒绝原因计数。
    """
    # 按 ImageID 归组，一次拿到一张图片的全部行人标注
    grouped: dict[str, list[dict[str, str]]] = defaultdict(list)
    for row in rows:
        grouped[row["ImageID"]].append(row)

    pools: dict[str, list[tuple[str, list[list[float]]]]] = defaultdict(list)
    rejected = Counter()
    for image_id, image_rows in grouped.items():
        # 含「描绘」（插画/渲染）或「群组」标注的图片整体剔除
        if any(r.get("IsDepictionOf", r.get("IsDepiction", "0")) == "1" for r in image_rows):
            rejected["contains_depiction"] += 1
            continue
        if any(r.get("IsGroupOf", "0") == "1" for r in image_rows):
            rejected["contains_group"] += 1
            continue
        # 只保留真实单人框，无有效框或人数>3 的图片剔除
        boxes = [normalized_box(r) for r in image_rows if is_real_single_person(r)]
        if not boxes:
            rejected["no_valid_person"] += 1
            continue
        if len(boxes) > 3:
            rejected["more_than_three_people"] += 1
            continue
        # 按最大框面积分档入池
        biggest = max((xmax - xmin) * (ymax - ymin) for xmin, xmax, ymin, ymax in boxes)
        pools[area_bin(biggest)].append((image_id, boxes))

    # 每个面积档按确定性排序，选够 配额×reserve_factor 的框数即停
    selected: dict[str, list[list[float]]] = {}
    selected_boxes = Counter()
    for bin_name, quota in quotas.items():
        if quota <= 0:
            continue
        pool = sorted(pools[bin_name], key=lambda item: deterministic_rank(item[0], seed))
        reserve_target = max(quota, int(quota * reserve_factor))
        for image_id, boxes in pool:
            selected[image_id] = boxes
            selected_boxes[bin_name] += len(boxes)
            if selected_boxes[bin_name] >= reserve_target:
                break
    audit = {
        "candidate_images": len(grouped),
        "eligible_images_by_bin": {k: len(v) for k, v in pools.items()},
        "reserved_images": len(selected),
        "reserved_person_boxes_by_bin": dict(selected_boxes),
        "miap_rejections": dict(rejected),
    }
    return selected, audit


def open_url_csv(url: str):
    """以流式方式打开远端 CSV（带 UA 头），返回 (响应, DictReader)。

    Args:
        url: CSV 的完整 URL。

    Returns:
        (HTTPResponse, csv.DictReader) 元组；调用方负责关闭 response。
    """
    request = urllib.request.Request(url, headers={"User-Agent": "SafeWalk-dataset-builder/1.0"})
    response = urllib.request.urlopen(request, timeout=120)
    import io

    return response, csv.DictReader(io.TextIOWrapper(response, encoding="utf-8", newline=""))


def _remote_size(url: str) -> int:
    """通过 HEAD 请求获取远端文件字节数（用于分块扫描）。

    Args:
        url: 文件 URL。

    Returns:
        Content-Length 字节数。
    """
    request = urllib.request.Request(url, method="HEAD", headers={"User-Agent": "SafeWalk-dataset-builder/1.0"})
    with urllib.request.urlopen(request, timeout=120) as response:
        return int(response.headers["Content-Length"])


def _range_selected_rows(
    url: str, start: int, end: int, size: int, selected_ids: set[str], fieldnames: list[str], overlap: int
) -> list[dict[str, str]]:
    """用 HTTP Range 读取 CSV 的 [start, end] 字节区间，只保留选中 ImageID 的行。

    为避免区间首尾把某一行 CSV 拦腰截断，请求端多读 overlap 字节，
    再回退到完整的换行边界。第一块跳过表头行。

    Args:
        url: CSV URL。
        start/end: 目标字节区间（含端点）。
        size: 文件总字节数。
        selected_ids: 需要保留的 ImageID 集合。
        fieldnames: CSV 列名（用于 DictReader）。
        overlap: 区间尾部多读的重叠字节数。

    Returns:
        匹配选中 ImageID 的行字典列表（可能为空）。
    """
    # 多读 overlap 字节，确保末尾行完整
    request_end = min(size - 1, end + overlap)
    request = urllib.request.Request(
        url,
        headers={
            "User-Agent": "SafeWalk-dataset-builder/1.0",
            "Range": f"bytes={start}-{request_end}",
        },
    )
    with urllib.request.urlopen(request, timeout=180) as response:
        data = response.read()
    nominal_end = end - start + 1
    # 若实际读了超出 nominal_end 的数据，回退到 nominal_end 之后的首个换行
    if request_end > end:
        newline_after_end = data.find(b"\n", nominal_end)
        if newline_after_end < 0:
            raise RuntimeError(f"CSV line exceeds overlap at byte {end}: {url}")
        data = data[: newline_after_end + 1]
    # 去掉区间开头的半行；第一个字节区间还要去掉表头行
    if start == 0:
        first_newline = data.find(b"\n")
        data = data[first_newline + 1 :]
    else:
        first_newline = data.find(b"\n")
        if first_newline < 0:
            return []
        data = data[first_newline + 1 :]
    # 逐行解析：仅收集 ImageID 命中的行（首列即 ImageID，先字节级过滤提速）
    matched = []
    for raw_line in data.splitlines():
        image_id = raw_line.split(b",", 1)[0].decode("ascii", errors="ignore")
        if image_id not in selected_ids:
            continue
        row = next(csv.DictReader([raw_line.decode("utf-8")], fieldnames=fieldnames))
        matched.append(row)
    return matched


def parallel_selected_rows(
    url: str, selected_ids: set[str], workers: int, chunk_size: int = 32 * 1024 * 1024
) -> tuple[list[str], list[dict[str, str]]]:
    """Read a large official CSV with parallel HTTP ranges and keep selected ImageIDs only.

    通过并行 HTTP Range 分段读取官方大 CSV（可能数 GB），只保留选中
    ImageID 的行，避免整文件下载到内存/磁盘。

    Args:
        url: CSV URL。
        selected_ids: 需要保留的 ImageID 集合。
        workers: 并行线程数。
        chunk_size: 每段字节数（默认 32 MiB）。

    Returns:
        (fieldnames, rows)：列名与命中行字典列表。
    """
    size = _remote_size(url)
    # 单独读取表头行推导列名
    header_request = urllib.request.Request(url, headers={"Range": "bytes=0-65535"})
    with urllib.request.urlopen(header_request, timeout=120) as response:
        header = response.read().split(b"\n", 1)[0].decode("utf-8").rstrip("\r")
    fieldnames = next(csv.reader([header]))
    # 把整个文件切分成多个字节区间，并行扫描
    chunks = [(start, min(size - 1, start + chunk_size - 1)) for start in range(0, size, chunk_size)]
    rows: list[dict[str, str]] = []
    with ThreadPoolExecutor(max_workers=workers) as executor:
        futures = {
            executor.submit(
                _range_selected_rows, url, start, end, size, selected_ids, fieldnames, 64 * 1024
            ): index
            for index, (start, end) in enumerate(chunks, 1)
        }
        for completed, future in enumerate(as_completed(futures), 1):
            rows.extend(future.result())
            if completed % 8 == 0 or completed == len(futures):
                print(f"scanned {completed}/{len(futures)} ranges from {Path(url).name}", flush=True)
    return fieldnames, rows


def download_small(url: str, destination: Path) -> None:
    """下载小文件到本地（若已存在且非空则跳过）。

    先下载到临时文件再原子重命名，避免半成品污染缓存。

    Args:
        url: 文件 URL。
        destination: 本地缓存路径。
    """
    if destination.exists() and destination.stat().st_size > 0:
        return
    destination.parent.mkdir(parents=True, exist_ok=True)
    with urllib.request.urlopen(url, timeout=120) as source, tempfile.NamedTemporaryFile(
        dir=destination.parent, delete=False
    ) as tmp:
        shutil.copyfileobj(source, tmp)
        tmp_path = Path(tmp.name)
    tmp_path.replace(destination)


def load_miap(path: Path) -> list[dict[str, str]]:
    """读取 MIAP 行人标注 CSV（全量载入，文件不大）。

    Args:
        path: CSV 路径。

    Returns:
        行字典列表。
    """
    with path.open("r", encoding="utf-8", newline="") as handle:
        return list(csv.DictReader(handle))


def load_class_map(path: Path) -> dict[str, str]:
    """读取 Open Images 类别映射（LabelName MID → 类别名）。

    Args:
        path: class-descriptions CSV 路径。

    Returns:
        {MID: 类别名} 字典。
    """
    with path.open("r", encoding="utf-8", newline="") as handle:
        return {row[0]: row[1] for row in csv.reader(handle) if len(row) >= 2}


def stream_selected_boxes(
    selected_ids: set[str], class_names: dict[str, str], cache_path: Path, workers: int
) -> tuple[dict[str, list[tuple[str, list[float]]]], set[str], dict]:
    """扫描 Open Images 车辆框 CSV，收集选中图片的车辆框与污染标记。

    命中 REJECT_NAMES（自行车/摩托车）的图片被标记为「污染」，
    其 ImageID 会从后续候选中剔除；VEHICLE_NAMES 的合法框按图收集。
    首次运行把命中行缓存到本地 CSV，之后可直接复用。

    Args:
        selected_ids: 需要保留的 ImageID 集合。
        class_names: {MID: 类别名} 映射。
        cache_path: 命中行缓存 CSV 路径。
        workers: 并行扫描线程数。

    Returns:
        (mapped, rejected_ids, counts)：
        mapped 为 {image_id: [(类别名, 归一化框),...]}，
        rejected_ids 为含污染类别的 ImageID 集合，
        counts 为各类别框数与污染计数。
    """
    mapped: dict[str, list[tuple[str, list[float]]]] = defaultdict(list)
    rejected_ids: set[str] = set()
    counts = Counter()
    # 命中缓存则从缓存读取，否则并行扫描远程 CSV
    if cache_path.exists():
        source = cache_path.open("r", encoding="utf-8", newline="")
        reader = csv.DictReader(source)
        response = None
    else:
        fieldnames, rows_to_cache = parallel_selected_rows(OI_BOXES_URL, selected_ids, workers)
        reader = rows_to_cache
        response = None
        cache_path.parent.mkdir(parents=True, exist_ok=True)
        source = None
    try:
        if cache_path.exists():
            rows_to_cache = []
        for row in reader:
            image_id = row.get("ImageID", "")
            if image_id not in selected_ids:
                continue
            name = class_names.get(row.get("LabelName", ""), "")
            if name in REJECT_NAMES:
                # 含自行车/摩托车的图片整体标记为污染
                rejected_ids.add(image_id)
                counts[f"reject_{name.lower()}"] += 1
            elif (
                name in VEHICLE_NAMES
                and row.get("IsGroupOf", "0") != "1"
                and row.get("IsDepiction", "0") != "1"
                and valid_normalized_box(row)
            ):
                mapped[image_id].append((name, normalized_box(row)))
                counts[f"vehicle_{name.lower()}"] += 1
        # 首次扫描时把命中行写入缓存，供下次直接复用
        if source is None:
            fieldnames = fieldnames if rows_to_cache else ["ImageID"]
            with cache_path.open("w", encoding="utf-8", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=fieldnames)
                writer.writeheader()
                writer.writerows(rows_to_cache)
    finally:
        if source is not None:
            source.close()
        if response is not None:
            response.close()
    return mapped, rejected_ids, dict(counts)


def stream_selected_metadata(
    selected_ids: set[str], cache_path: Path, workers: int
) -> dict[str, dict[str, str]]:
    """扫描 Open Images 图片元数据 CSV，取选中图片的授权/来源信息。

    Args:
        selected_ids: 需要保留的 ImageID 集合。
        cache_path: 命中行缓存 CSV 路径。
        workers: 并行扫描线程数。

    Returns:
        {ImageID: 元数据行字典}；含 License/Author/URL 等字段。
    """
    if cache_path.exists():
        with cache_path.open("r", encoding="utf-8", newline="") as handle:
            return {row["ImageID"]: row for row in csv.DictReader(handle)}
    fieldnames, selected = parallel_selected_rows(OI_METADATA_URL, selected_ids, workers)
    cache_path.parent.mkdir(parents=True, exist_ok=True)
    fieldnames = fieldnames if selected else ["ImageID"]
    with cache_path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(selected)
    return {row["ImageID"]: row for row in selected}


def sha256_file(path: Path) -> str:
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


def dhash(path: Path) -> int:
    """计算图片的感知哈希 dHash（64 位差分哈希）。

    流程：EXIF 纠正 → 灰度 → 缩放到 9x8 → 逐像素比较横向相邻亮度，
    每一位表示「左侧是否比右侧亮」。用于近似重复检测。

    Args:
        path: 图片路径。

    Returns:
        64 位整数哈希。
    """
    with Image.open(path) as image:
        gray = ImageOps.exif_transpose(image).convert("L").resize((9, 8), Image.Resampling.LANCZOS)
        pixels = list(gray.getdata())
    value = 0
    for y in range(8):
        for x in range(8):
            value = (value << 1) | (pixels[y * 9 + x] > pixels[y * 9 + x + 1])
    return value


def near_duplicate(value: int, known: list[int], max_distance: int) -> bool:
    """判断某 dHash 与已知哈希集合中任一哈希的海明距离是否 ≤ max_distance。

    Args:
        value: 待检查的 dHash。
        known: 已知 dHash 列表。
        max_distance: 允许的最大海明距离。

    Returns:
        True 表示存在近似重复。
    """
    return any((value ^ other).bit_count() <= max_distance for other in known)


def baseline_hashes(baseline: Path, cache_path: Path) -> tuple[set[str], list[int]]:
    """预计算基线数据集全部图片的 SHA-256 与 dHash（带缓存）。

    Args:
        baseline: 基线数据集根目录。
        cache_path: 哈希结果缓存 JSON 路径。

    Returns:
        (sha256 集合, dhash 列表)，用于后续精确/近似去重。
    """
    if cache_path.exists():
        data = json.loads(cache_path.read_text(encoding="utf-8"))
        return set(data["sha256"]), [int(value, 16) for value in data["dhash"]]
    paths = [
        path
        for split in ("train", "valid", "test")
        for path in (baseline / split / "images").iterdir()
        if path.suffix.lower() in IMAGE_SUFFIXES
    ]
    sha_values, dhash_values = [], []
    for index, path in enumerate(paths, 1):
        sha_values.append(sha256_file(path))
        dhash_values.append(dhash(path))
        if index % 500 == 0:
            print(f"hashed baseline {index}/{len(paths)}", flush=True)
    cache_path.write_text(
        json.dumps({"sha256": sha_values, "dhash": [f"{value:016x}" for value in dhash_values]}),
        encoding="utf-8",
    )
    return set(sha_values), dhash_values


def download_image(image_id: str, destination: Path) -> tuple[str, str | None]:
    """下载一张 Open Images 图片（先临时文件再原子重命名）。

    单张下载失败只记录错误字符串，不中断整体流程。

    Args:
        image_id: Open Images ImageID。
        destination: 本地缓存路径。

    Returns:
        (image_id, None) 成功；或 (image_id, 错误描述) 失败。
    """
    if destination.exists() and destination.stat().st_size > 0:
        return image_id, None
    request = urllib.request.Request(OI_IMAGE_URL.format(image_id=image_id), headers={"User-Agent": "SafeWalk/1.0"})
    try:
        with urllib.request.urlopen(request, timeout=90) as source, tempfile.NamedTemporaryFile(
            dir=destination.parent, delete=False
        ) as tmp:
            shutil.copyfileobj(source, tmp)
            tmp_path = Path(tmp.name)
        # verify() 校验文件是否为有效图片，避免坏图入库
        with Image.open(tmp_path) as image:
            image.verify()
        tmp_path.replace(destination)
        return image_id, None
    except Exception as exc:  # individual failures are recorded and skipped
        try:
            tmp_path.unlink(missing_ok=True)
        except UnboundLocalError:
            pass
        return image_id, f"{type(exc).__name__}: {exc}"


def hardlink_copy(source: str, destination: str) -> str:
    """硬链接复制：在目标路径建立指向源文件的硬链接。

    Args:
        source: 源文件路径。
        destination: 目标链接路径。

    Returns:
        目标路径（原样返回 destination）。
    """
    os.link(source, destination)
    return destination


def coco_box(normalized: list[float], width: int, height: int) -> list[float]:
    """把归一化 bbox [XMin,XMax,YMin,YMax] 转成 COCO [x,y,w,h] 像素框。

    Args:
        normalized: 归一化坐标列表。
        width: 图片像素宽度。
        height: 图片像素高度。

    Returns:
        COCO 格式的像素 bbox 列表。
    """
    xmin, xmax, ymin, ymax = normalized
    return [xmin * width, ymin * height, (xmax - xmin) * width, (ymax - ymin) * height]


def build_dataset(args: argparse.Namespace) -> dict:
    """完整构建流程：候选筛选 → 车辆框/元数据扫描 → 下载 → 去重 → 组装 COCO。

    各步骤的中间结果均落到 cache 目录（可复用）；最终把增强写入
    新数据集的 train 分片，valid/test 通过硬链接保持与 baseline 一致，
    并输出 summary.json / augmentation_audit.json / 源清单 CSV。

    Args:
        args: argparse 命名空间（--baseline/--output/--cache/配额/种子等）。

    Returns:
        审计字典（selection/openimages_box_scan/接受拒绝统计等）。
    """
    baseline = args.baseline.resolve()
    output = args.output.resolve()
    cache = args.cache.resolve()
    # 前置校验：基线数据集必须合法、输出不存在、且禁止处理第一人称数据集
    if not (baseline / "train" / "_annotations.coco.json").exists():
        raise SystemExit(f"Invalid baseline: {baseline}")
    if output.exists():
        raise SystemExit(f"Output already exists: {output}")
    if "firstperson" in str(baseline).lower() or "firstperson" in str(output).lower():
        raise SystemExit("First-person datasets are explicitly excluded from this build")
    cache.mkdir(parents=True, exist_ok=True)
    # 下载小体积的 MIAP 标注与类别映射（带缓存）
    download_small(MIAP_BOXES_URL, cache / "miap_boxes_train.csv")
    download_small(OI_CLASSES_URL, cache / "class-descriptions-boxable.csv")

    # 第 1 步：按面积档配额从 MIAP 选候选，并落盘供审计
    quotas = {"large": args.large, "medium": args.medium, "small": args.small}
    candidates, selection_audit = select_candidates(
        load_miap(cache / "miap_boxes_train.csv"), quotas, args.seed, args.reserve_factor
    )
    (cache / "candidate_selection.json").write_text(
        json.dumps({"boxes": candidates, "audit": selection_audit}, indent=2), encoding="utf-8"
    )
    # 第 2 步：扫描官方车辆框 CSV，剔除含自行车/摩托车的污染图片
    class_names = load_class_map(cache / "class-descriptions-boxable.csv")
    vehicle_boxes, contaminated, box_audit = stream_selected_boxes(
        set(candidates), class_names, cache / "selected_openimages_boxes.csv", args.workers
    )
    eligible_ids = set(candidates) - contaminated
    # 第 3 步：扫描元数据并按 CC-BY 许可过滤（可追溯授权）
    metadata = stream_selected_metadata(eligible_ids, cache / "selected_image_metadata.csv", args.workers)
    license_ok = {
        image_id
        for image_id, row in metadata.items()
        if "creativecommons.org/licenses/by/" in row.get("License", "").lower()
    }
    eligible_ids &= license_ok

    # 第 4 步：并行下载图片（单张失败仅记录，不中断）
    image_cache = cache / "images"
    image_cache.mkdir(exist_ok=True)
    failures: dict[str, str] = {}
    with ThreadPoolExecutor(max_workers=args.workers) as executor:
        futures = {
            executor.submit(download_image, image_id, image_cache / f"{image_id}.jpg"): image_id
            for image_id in sorted(eligible_ids)
        }
        for index, future in enumerate(as_completed(futures), 1):
            image_id, error = future.result()
            if error:
                failures[image_id] = error
            if index % 250 == 0:
                print(f"downloaded {index}/{len(futures)} failures={len(failures)}", flush=True)

    # 第 5 步：加载基线哈希，对每张候选做「尺寸 → 精确重复 → 近似重复 → 配额」过滤
    known_sha, known_dhash = baseline_hashes(baseline, cache / "baseline_hashes.json")
    accepted: list[dict] = []
    rejection = Counter()
    accepted_by_bin = Counter()
    accepted_boxes_by_bin = Counter()
    targets = quotas.copy()
    # 确定性顺序遍历候选，保证可复现
    ordered = sorted(eligible_ids, key=lambda image_id: deterministic_rank(image_id, args.seed))
    for image_id in ordered:
        if image_id in failures:
            rejection["download_failure"] += 1
            continue
        path = image_cache / f"{image_id}.jpg"
        try:
            with Image.open(path) as image:
                image = ImageOps.exif_transpose(image)
                width, height = image.size
            if width < args.min_dimension or height < args.min_dimension:
                rejection["image_too_small"] += 1
                continue
            sha = sha256_file(path)
            fingerprint = dhash(path)
        except Exception:
            rejection["invalid_image"] += 1
            continue
        if sha in known_sha:
            rejection["exact_duplicate"] += 1
            continue
        if near_duplicate(fingerprint, known_dhash, args.dhash_distance):
            rejection["near_duplicate"] += 1
            continue
        boxes = candidates[image_id]
        biggest = max((xmax - xmin) * (ymax - ymin) for xmin, xmax, ymin, ymax in boxes)
        bin_name = area_bin(biggest)
        if accepted_boxes_by_bin[bin_name] >= targets[bin_name]:
            rejection["quota_filled"] += 1
            continue
        # 通过全部过滤：接受该图，并把哈希并入已知集合防后续重复
        accepted.append(
            {
                "image_id": image_id,
                "width": width,
                "height": height,
                "sha256": sha,
                "dhash": f"{fingerprint:016x}",
                "area_bin": bin_name,
                "person_boxes": boxes,
                "vehicle_boxes": vehicle_boxes.get(image_id, []),
            }
        )
        accepted_by_bin[bin_name] += 1
        accepted_boxes_by_bin[bin_name] += len(boxes)
        known_sha.add(sha)
        known_dhash.append(fingerprint)
        # 各面积档配额均满足即提前停止
        if all(accepted_boxes_by_bin[name] >= target for name, target in targets.items()):
            break

    # 第 6 步：以硬链接复制基线整树到 staging，组装增强后的 train COCO
    staging = output.with_name(output.name + ".staging")
    if staging.exists():
        shutil.rmtree(staging)
    shutil.copytree(baseline, staging, copy_function=hardlink_copy)
    train_json_path = staging / "train" / "_annotations.coco.json"
    train_json_path.unlink()
    train_data = json.loads((baseline / "train" / "_annotations.coco.json").read_text(encoding="utf-8"))
    train_data["categories"] = CATEGORIES
    # 新图片/标注 ID 从基线最大值后递增，避免冲突
    next_image_id = max((row["id"] for row in train_data["images"]), default=0) + 1
    next_annotation_id = max((row["id"] for row in train_data["annotations"]), default=0) + 1
    manifest_rows = []
    for item in accepted:
        image_id = item["image_id"]
        file_name = f"oi_{image_id}.jpg"
        # 硬链接图片到 train/images（命名带 oi_ 前缀以便溯源）
        os.link(image_cache / f"{image_id}.jpg", staging / "train" / "images" / file_name)
        train_data["images"].append(
            {"id": next_image_id, "file_name": file_name, "width": item["width"], "height": item["height"]}
        )
        # 行人框（类别 0）逐框写入标注
        for normalized in item["person_boxes"]:
            bbox = coco_box(normalized, item["width"], item["height"])
            train_data["annotations"].append(
                {"id": next_annotation_id, "image_id": next_image_id, "category_id": 0,
                 "bbox": bbox, "area": bbox[2] * bbox[3], "iscrowd": 0}
            )
            next_annotation_id += 1
        # 车辆框（类别 1）逐框写入标注
        for source_name, normalized in item["vehicle_boxes"]:
            bbox = coco_box(normalized, item["width"], item["height"])
            train_data["annotations"].append(
                {"id": next_annotation_id, "image_id": next_image_id, "category_id": 1,
                 "bbox": bbox, "area": bbox[2] * bbox[3], "iscrowd": 0}
            )
            next_annotation_id += 1
        # 每张图片生成一条可追溯的源清单（授权/作者/哈希/框数）
        meta = metadata[image_id]
        manifest_rows.append(
            {
                "ImageID": image_id,
                "FileName": file_name,
                "License": meta.get("License", ""),
                "Author": meta.get("Author", ""),
                "Title": meta.get("Title", ""),
                "OriginalLandingURL": meta.get("OriginalLandingURL", ""),
                "OriginalURL": meta.get("OriginalURL", ""),
                "SHA256": item["sha256"],
                "AreaBin": item["area_bin"],
                "PersonBoxes": len(item["person_boxes"]),
                "VehicleBoxes": len(item["vehicle_boxes"]),
            }
        )
        next_image_id += 1
    train_json_path.write_text(json.dumps(train_data, ensure_ascii=False), encoding="utf-8")
    # 写出 Open Images 源清单 CSV（含 BOM，便于 Excel 打开）
    with (staging / "openimages_source_manifest.csv").open("w", encoding="utf-8-sig", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(manifest_rows[0].keys()) if manifest_rows else ["ImageID"])
        writer.writeheader()
        writer.writerows(manifest_rows)

    # 汇总最终标注类别分布与增强审计信息
    category_counts = Counter(row["category_id"] for row in train_data["annotations"])
    audit = {
        "baseline": str(baseline),
        "output": str(output),
        "explicitly_excluded": "all first-person datasets",
        "selection": selection_audit,
        "openimages_box_scan": box_audit,
        "contaminated_images_rejected": len(contaminated),
        "metadata_found": len(metadata),
        "license_eligible": len(license_ok),
        "download_failures": failures,
        "accepted_new_images": len(accepted),
        "accepted_new_images_by_bin": dict(accepted_by_bin),
        "accepted_new_person_boxes_by_bin": dict(accepted_boxes_by_bin),
        "build_rejections": dict(rejection),
        "final_train_images": len(train_data["images"]),
        "final_train_annotations": len(train_data["annotations"]),
        "final_train_pedestrian": category_counts[0],
        "final_train_vehicle": category_counts[1],
        "sources": {
            "miap_boxes": MIAP_BOXES_URL,
            "openimages_boxes": OI_BOXES_URL,
            "openimages_metadata": OI_METADATA_URL,
            "class_descriptions": OI_CLASSES_URL,
        },
    }
    # 重算各分片汇总（train 用组装后的数据，valid/test 沿用基线）
    summary = {}
    for split_name in ("train", "valid", "test"):
        split_data = train_data if split_name == "train" else json.loads(
            (baseline / split_name / "_annotations.coco.json").read_text(encoding="utf-8")
        )
        split_counts = Counter(row["category_id"] for row in split_data["annotations"])
        summary[split_name] = {
            "images": len(split_data["images"]),
            "annotations": len(split_data["annotations"]),
            "pedestrian": split_counts[0],
            "vehicle": split_counts[1],
        }
    # 写出 summary.json 与增强审计，最后原子重命名提升为正式输出
    (staging / "summary.json").unlink(missing_ok=True)
    (staging / "summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    (staging / "augmentation_audit.json").write_text(
        json.dumps(audit, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    staging.replace(output)
    return audit


def parse_args() -> argparse.Namespace:
    """解析命令行参数（基线/输出/缓存路径、配额、种子、去重阈值等）。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--large", type=int, default=2000)
    parser.add_argument("--medium", type=int, default=1400)
    parser.add_argument("--small", type=int, default=600)
    parser.add_argument("--reserve-factor", type=float, default=2.0)
    parser.add_argument("--seed", type=int, default=20260802)
    parser.add_argument("--workers", type=int, default=12)
    parser.add_argument("--min-dimension", type=int, default=224)
    parser.add_argument("--dhash-distance", type=int, default=4)
    return parser.parse_args()


if __name__ == "__main__":
    result = build_dataset(parse_args())
    print(json.dumps(result, ensure_ascii=False, indent=2))
