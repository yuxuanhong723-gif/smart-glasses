import unittest


class MmcvOpsShimTests(unittest.TestCase):
    def test_uses_torchvision_cuda_nms_backend(self):
        from sitecustomize import _torchvision_nms

        self.assertTrue(callable(_torchvision_nms))

    def test_batched_nms_accepts_mmcv_type_field(self):
        import torch
        from mmcv.ops import batched_nms

        boxes = torch.tensor([[0.0, 0.0, 10.0, 10.0], [1.0, 1.0, 9.0, 9.0]])
        scores = torch.tensor([0.9, 0.8])
        labels = torch.tensor([0, 0])

        detections, kept = batched_nms(boxes, scores, labels, dict(type="nms", iou_threshold=0.5))

        self.assertEqual(len(kept), 1)
        self.assertEqual(detections.shape, (1, 5))


if __name__ == "__main__":
    unittest.main()
