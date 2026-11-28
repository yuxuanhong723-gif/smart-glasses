"""Minimal mmcv.ops fallback for Swift-YOLO training with mmcv-lite.

ModelAssistant's YOLOv5-style model uses NMS for evaluation.  MMDetection
imports additional optional vision operators while building its registry, even
though this model never instantiates them.  This startup-only compatibility
layer supplies pure-PyTorch NMS and explicit placeholders for those optional
operators.  It is enabled only by the training command's PYTHONPATH.
"""

import sys
import types
import importlib.abc
import importlib.util

import torch
from torch import nn
from torchvision.ops import nms as _torchvision_nms


def nms(boxes, scores, iou_threshold, offset=0, score_threshold=0, max_num=-1):
    valid = scores > score_threshold
    valid_indices = torch.nonzero(valid, as_tuple=False).flatten()
    boxes = boxes[valid]
    scores = scores[valid]
    kept = _torchvision_nms(boxes, scores, iou_threshold)
    if max_num > 0:
        kept = kept[:max_num]
    original_indices = valid_indices[kept]
    dets = torch.cat((boxes[kept], scores[kept, None]), dim=1)
    return dets, original_indices


def batched_nms(boxes, scores, idxs, nms_cfg, class_agnostic=False):
    if boxes.numel() == 0:
        return torch.cat((boxes, scores[:, None]), dim=1), boxes.new_empty((0,), dtype=torch.long)
    cfg = dict(nms_cfg or {})
    # MMCV uses this only to select the compiled operation.  This shim always
    # provides standard hard NMS, so the selector must not reach ``nms``.
    cfg.pop('type', None)
    iou_threshold = cfg.pop('iou_threshold', cfg.pop('iou_thr', 0.5))
    if class_agnostic:
        boxes_for_nms = boxes
    else:
        offset = (boxes.max() - boxes.min() + 1).detach()
        boxes_for_nms = boxes + idxs.to(boxes)[:, None] * offset
    _, keep = nms(boxes_for_nms, scores, iou_threshold, **cfg)
    dets = torch.cat((boxes[keep], scores[keep, None]), dim=1)
    return dets, keep


class _UnavailableOp(nn.Module):
    def __init__(self, *args, **kwargs):
        super().__init__()

    def forward(self, *args, **kwargs):
        raise RuntimeError('This optional mmcv operator is not used by Swift-YOLO training.')


def _unavailable_function(*args, **kwargs):
    raise RuntimeError('This optional mmcv operator is not used by Swift-YOLO training.')


class _OpsModule(types.ModuleType):
    def __getattr__(self, name):
        if name.startswith('__'):
            raise AttributeError(name)
        if name in {'nms', 'batched_nms'}:
            return globals()[name]
        if name and name[0].isupper():
            return _UnavailableOp
        return _unavailable_function


ops = _OpsModule('mmcv.ops')
ops.nms = nms
ops.batched_nms = batched_nms
ops.__path__ = []
sys.modules['mmcv.ops'] = ops

nms_module = types.ModuleType('mmcv.ops.nms')
nms_module.nms = nms
nms_module.batched_nms = batched_nms
nms_module.soft_nms = _unavailable_function
nms_module.nms_match = _unavailable_function
sys.modules['mmcv.ops.nms'] = nms_module


class _OptionalOpsFinder(importlib.abc.MetaPathFinder, importlib.abc.Loader):
    """Provide importable placeholder modules for optional mmcv extension ops."""

    def find_spec(self, fullname, path=None, target=None):
        if fullname.startswith('mmcv.ops.') and fullname not in sys.modules:
            return importlib.util.spec_from_loader(fullname, self)
        return None

    def create_module(self, spec):
        return _OpsModule(spec.name)

    def exec_module(self, module):
        return None


sys.meta_path.insert(0, _OptionalOpsFinder())


def _log_image_decode_failure():
    """Add the image path to MMDetection's otherwise context-free decode error."""
    try:
        from mmcv.transforms.loading import LoadImageFromFile
    except Exception:
        return

    original_transform = LoadImageFromFile.transform

    def transform_with_path(self, results):
        try:
            return original_transform(self, results)
        except Exception as exc:
            print(f"[IMAGE_DECODE_FAILURE] path={results.get('img_path')} error={exc}", flush=True)
            raise

    LoadImageFromFile.transform = transform_with_path


_log_image_decode_failure()
