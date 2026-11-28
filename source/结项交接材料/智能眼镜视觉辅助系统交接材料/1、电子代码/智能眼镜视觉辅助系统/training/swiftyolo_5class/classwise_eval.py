"""Classwise AP50 evaluation for a trained Swift-YOLO two-class model on test split.

用途：
  对训练好的 Swift-YOLO 两分类模型在 valid/test 分片上执行推理，
  输出总体 mAP（coco/ 前缀指标）以及逐类别 AP50 / AP50-95，
  结果写为 JSON 供模型交付与部署决策使用。

运行环境/依赖：
  在云端训练主机执行；需要 mmengine / mmdet / sscma 训练环境，
  需要本机包含 CUDA GPU（cfg.device = "cuda"）。

用法示例（Usage (cloud)）：
    /root/miniconda3/bin/python classwise_eval.py \
        --config <workdir>/swift_yolo_*.py \
        --checkpoint <best.pth> \
        --data_root /root/autodl-tmp/pedestrian_vehicle_2class_safewalk_clean_v2_reviewed \
        --split test
"""
import argparse
import json
import os

from mmengine.config import Config
from mmengine.runner import Runner

import sscma.datasets  # noqa
import sscma.engine  # noqa
import sscma.evaluation  # noqa
import sscma.models  # noqa
import sscma.visualization  # noqa


def _patch_coco_eval_visibility():
    """Monkeypatch CocoMetric.compute_metrics to expose `coco_eval` on self.

    在 mmdet 的 CocoMetric.compute_metrics 末尾追加一行
    `self._last_coco_eval = coco_eval`，使评估后能从 metric 实例
    拿到底层 pycocotools 的 COCOeval 对象，用于逐类别提取 AP50/AP50-95。
    """
    import inspect
    import textwrap
    import mmdet.evaluation.metrics.coco_metric as cm

    # 读取原始方法源码，插入一行后重新编译回写（运行时 monkeypatch）
    src = inspect.getsource(cm.CocoMetric.compute_metrics)
    src = textwrap.dedent(src)
    patched = src.replace(
        "coco_eval.summarize()",
        "coco_eval.summarize()\n            self._last_coco_eval = coco_eval",
    )
    module_globals = vars(cm)
    namespace = dict(module_globals)
    exec(compile(patched, "<patched_compute_metrics>", "exec"), namespace)
    cm.CocoMetric.compute_metrics = namespace["compute_metrics"]


# 模块导入时即完成 monkeypatch，保证后续 Runner.test() 生效
_patch_coco_eval_visibility()


def main():
    """主入口：加载配置 → 覆盖为 test 评估 → 跑推理 → 提取并输出逐类指标。"""
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", required=True)
    ap.add_argument("--checkpoint", required=True)
    ap.add_argument("--data_root", required=True)
    ap.add_argument("--split", default="test", choices=["valid", "test"])
    ap.add_argument("--out", default=None)
    args = ap.parse_args()

    # 基于训练配置，仅覆盖数据路径与评估器，复用同一模型/结构
    cfg = Config.fromfile(args.config)
    d = cfg.val_dataloader.dataset
    d.data_root = args.data_root
    d.ann_file = f"{args.split}/_annotations.coco.json"
    d.data_prefix = {"img": f"{args.split}/images/"}
    cfg.val_evaluator.ann_file = os.path.join(args.data_root, f"{args.split}/_annotations.coco.json")
    cfg.val_evaluator.classwise = True  # 让评估器输出逐类统计
    cfg.test_dataloader = cfg.val_dataloader
    cfg.test_evaluator = cfg.val_evaluator
    cfg.test_cfg = dict(type="TestLoop")
    cfg.load_from = args.checkpoint
    cfg.work_dir = os.path.dirname(args.checkpoint) + f"/classwise_{args.split}_eval"
    cfg.launcher = "none"
    cfg.device = "cuda"

    runner = Runner.from_cfg(cfg)
    metrics = runner.test()

    # Extract per-class AP50/AP50-95 from the evaluator
    # 从评估器（经 monkeypatch）拿到 COCOeval，逐类别提取 AP50 与 AP50-95
    per_class = {}
    for metric in getattr(runner, "test_evaluator", None).metrics:
        ce = getattr(metric, "_last_coco_eval", None) if hasattr(metric, "_last_coco_eval") else None
        if ce is not None:
            import numpy as np
            prec = ce.eval["precision"]  # (iou, recall, cls, area, maxdets)
            cat_ids = metric.cat_ids
            for idx, cat_id in enumerate(cat_ids):
                cats = ce.cocoGt.loadCats(cat_id)
                nm = cats[0]["name"] if cats else str(cat_id)
                # AP50：只取 IoU=0.50 的召回曲线（prec[0, :, idx, 0, -1]），
                # 去掉 -1（无真值的填充），求平均
                ap50 = prec[0, :, idx, 0, -1]
                ap50 = ap50[ap50 > -1]
                ap50 = float(np.mean(ap50)) if ap50.size else float("nan")
                # AP50-95：对所有 IoU 阈值 (0.5~0.95) 求平均
                ap = prec[:, :, idx, 0, -1]
                ap = ap[ap > -1]
                ap50_95 = float(np.mean(ap)) if ap.size else float("nan")
                per_class[nm] = {"AP50": round(ap50, 4), "AP50_95": round(ap50_95, 4)}
            break

    print("\n===== PER-CLASS AP50 =====")
    for nm, v in per_class.items():
        print(f"  {nm}: AP50={v['AP50']}  AP50-95={v['AP50_95']}")
    print("===== OVERALL =====")
    for k in sorted(metrics):
        if k.startswith("coco/"):
            print(f"  {k} = {metrics[k]:.4f}")

    result = {
        "checkpoint": args.checkpoint,
        "split": args.split,
        "overall": {k: round(v, 4) for k, v in metrics.items() if isinstance(v, float) and ("coco/" in k or "AP" in k)},
        "per_class": per_class,
    }
    # 默认输出到 checkpoint 同目录的 classwise_<split>_metrics.json
    out = args.out or os.path.join(os.path.dirname(args.checkpoint), f"classwise_{args.split}_metrics.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump(result, f, indent=2, ensure_ascii=False)
    print(f"\nSaved -> {out}")


if __name__ == "__main__":
    main()
