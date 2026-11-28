"""Query the current SafeWalk two-class dataset status over SSH.

用途：
  通过 SSH 在远端 GPU 服务器上运行一段内嵌 Python 脚本，汇总
  SafeWalk 两分类数据集的三个版本（v2_reviewed / v2 / clean）的
  状态：每个分片的 COCO 标注统计（图片数/标注数/按类框数/按类图片数/
  标注文件 SHA-256），以及是否正在运行训练相关进程。

运行环境/依赖：
  需要 paramiko（SSH）。远端密码通过环境变量 TRAIN_SSH_PASSWORD 提供。

用法示例：
    $env:TRAIN_SSH_PASSWORD = "***"
    py remote_dataset_status.py
"""

import json
import os

import paramiko


HOST = "connect.bjb1.seetacloud.com"
PORT = 25976
USER = "root"


# 远端内嵌 Python 脚本（经 SSH stdin 传入执行）：
# 汇总数据集状态并以单行 JSON 输出，便于本机解析。
REMOTE_SCRIPT = r'''/root/miniconda3/bin/python - <<'PY'
import hashlib
import json
import subprocess
from pathlib import Path

# 待查询的三个数据集版本（按优先级排列）
roots = [
    Path('/root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2_reviewed'),
    Path('/root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2'),
    Path('/root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean'),
]

def locate_annotation(root, split):
    """按候选路径顺序定位指定分片的标注文件，找不到返回 None。"""
    candidates = [
        root / split / '_annotations.coco.json',
        root / split / 'annotations.json',
        root / 'annotations' / f'instances_{split}.json',
    ]
    for path in candidates:
        if path.is_file():
            return path
    return None

# 扫描是否正在运行的训练相关进程（train/runner/swiftyolo/safewalk）
process_scan = subprocess.run(
    ['bash', '-lc', "pgrep -af 'train|runner|swiftyolo|safewalk' || true"],
    capture_output=True,
    text=True,
    check=False,
)
result = {'datasets': [], 'matching_processes': process_scan.stdout.splitlines()}
for root in roots:
    item = {'path': str(root), 'exists': root.is_dir(), 'splits': {}}
    if root.is_dir():
        for split in ('train', 'valid', 'test'):
            ann_path = locate_annotation(root, split)
            split_item = {'annotation': str(ann_path) if ann_path else None}
            if ann_path:
                raw = ann_path.read_bytes()
                data = json.loads(raw)
                # 类别 ID → 名称映射，用于按类别统计
                cats = {c['id']: c['name'] for c in data.get('categories', [])}
                ann_counts = {}
                image_ids = {}
                for ann in data.get('annotations', []):
                    name = cats.get(ann.get('category_id'), str(ann.get('category_id')))
                    ann_counts[name] = ann_counts.get(name, 0) + 1
                    image_ids.setdefault(name, set()).add(ann.get('image_id'))
                split_item.update({
                    'images_total': len(data.get('images', [])),
                    'annotations_total': len(data.get('annotations', [])),
                    'boxes_by_class': ann_counts,
                    'images_by_class': {k: len(v) for k, v in image_ids.items()},
                    # 标注文件哈希，便于对比远端与本地是否一致
                    'sha256': hashlib.sha256(raw).hexdigest(),
                })
            item['splits'][split] = split_item
        # 附带加载构建审计类 JSON（存在时），失败则记录读取错误
        for name in ('build_summary.json', 'openimages_source_manifest.json', 'manual_review_audit.json'):
            p = root / name
            if p.is_file():
                try:
                    item[name] = json.loads(p.read_text(encoding='utf-8'))
                except Exception as exc:
                    item[name] = {'read_error': str(exc)}
    result['datasets'].append(item)
print(json.dumps(result, ensure_ascii=False))
PY'''


def main():
    """连接远端执行数据集状态汇总脚本，并打印格式化 JSON 结果。"""
    client = paramiko.SSHClient()
    client.set_missing_host_key_policy(paramiko.AutoAddPolicy())
    client.connect(
        HOST,
        port=PORT,
        username=USER,
        password=os.environ["TRAIN_SSH_PASSWORD"],
        timeout=30,
        banner_timeout=30,
        auth_timeout=30,
    )
    try:
        _, stdout, stderr = client.exec_command(REMOTE_SCRIPT, timeout=120)
        output = stdout.read().decode("utf-8", "replace")
        error = stderr.read().decode("utf-8", "replace")
        code = stdout.channel.recv_exit_status()
        # 远端脚本非零退出视为失败，直接抛出错误输出
        if code:
            raise SystemExit(error or output)
        print(json.dumps(json.loads(output), ensure_ascii=False, indent=2))
    finally:
        client.close()


if __name__ == "__main__":
    main()
