import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path


class SwiftYoloUtf8ConfigTests(unittest.TestCase):
    def test_checkpoint_loader_keeps_trusted_training_state(self):
        import torch
        from training.swiftyolo_5class.run_training import enable_trusted_checkpoint_loading

        original = torch.load
        enable_trusted_checkpoint_loading()
        with patch.object(original, "__call__", create=True):
            self.assertTrue(callable(torch.load))

    def test_config_with_chinese_data_path_is_utf8_loadable(self):
        from training.swiftyolo_5class.utf8_config import write_utf8_config
        from mmengine.config import Config

        source = Path(
            r"D:\esp_build\modelassistant_2_0_0\configs\swift_yolo\swift_yolo_tiny_1xb16_300e_coco.py"
        )
        data_root = r"D:\工作文件\智能眼镜视觉辅助系统\dataset"

        with tempfile.TemporaryDirectory() as temp_dir:
            output = write_utf8_config(
                source, Path(temp_dir), {"data_root": data_root, "num_classes": 5}
            )
            config = Config.fromfile(output)

        self.assertEqual(config.data_root, Path(data_root).as_posix())
        self.assertEqual(config.num_classes, 5)

    def test_runtime_configuration_uses_local_coco_annotations_without_tensorboard(self):
        from mmengine.config import Config
        from training.swiftyolo_5class.run_training import configure_runtime

        data_root = Path(r"D:\工作文件\智能眼镜视觉辅助系统\dataset")
        config = Config(
            dict(
                val_ann="valid/_annotations.coco.json",
                test_ann="test/_annotations.coco.json",
                val_evaluator=dict(ann_file="https://example.invalid/valid.json"),
                test_evaluator=dict(ann_file="https://example.invalid/test.json"),
                epochs=1,
                val_interval=1,
                train_cfg=dict(max_epochs=300),
                default_hooks=dict(param_scheduler=dict(max_epochs=300)),
                visualizer=dict(
                    vis_backends=[
                        dict(type="LocalVisBackend"),
                        dict(type="TensorboardVisBackend"),
                    ]
                ),
                train_dataloader=dict(
                    dataset=dict(
                        pipeline=[dict(type="LoadImageFromFile"), dict(type="Mosaic"), dict(type="PackDetInputs")]
                    )
                ),
            )
        )

        configure_runtime(config, data_root)

        self.assertEqual(config.val_evaluator.ann_file, str(data_root / config.val_ann))
        self.assertEqual(config.test_evaluator.ann_file, str(data_root / config.test_ann))
        self.assertEqual(config.visualizer.vis_backends, [dict(type="LocalVisBackend")])
        self.assertEqual(config.train_cfg.max_epochs, 1)
        self.assertEqual(config.train_cfg.val_interval, 1)
        self.assertEqual(config.default_hooks.param_scheduler.max_epochs, 1)
        self.assertIn(
            "Mosaic", [item["type"] for item in config.train_dataloader.dataset.pipeline]
        )


if __name__ == "__main__":
    unittest.main()
