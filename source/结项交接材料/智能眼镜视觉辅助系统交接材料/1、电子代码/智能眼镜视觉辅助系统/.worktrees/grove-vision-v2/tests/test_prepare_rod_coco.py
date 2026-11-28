import unittest


class CocoRemappingTest(unittest.TestCase):
    def test_remap_yolo_lines_discards_unmapped_boxes(self):
        from training.swiftyolo_5class.prepare_rod_coco import remap_yolo_lines

        result = remap_yolo_lines([
            "3 0.5 0.5 0.2 0.4\n",
            "7 0.5 0.5 0.2 0.4\n",
            "2 0.1 0.2 0.3 0.4\n",
        ])

        self.assertEqual(result, [(0, 0.5, 0.5, 0.2, 0.4), (1, 0.1, 0.2, 0.3, 0.4)])

    def test_remap_yolo_polygon_converts_to_enclosing_detection_box(self):
        from training.swiftyolo_5class.prepare_rod_coco import remap_yolo_lines

        result = remap_yolo_lines(["3 0.2 0.3 0.8 0.3 0.8 0.7 0.2 0.7\n"])

        category_id, x_center, y_center, width, height = result[0]
        self.assertEqual(category_id, 0)
        self.assertAlmostEqual(x_center, 0.5)
        self.assertAlmostEqual(y_center, 0.5)
        self.assertAlmostEqual(width, 0.6)
        self.assertAlmostEqual(height, 0.4)

    def test_assigns_validation_images_deterministically_when_source_train_is_empty(self):
        from training.swiftyolo_5class.prepare_rod_coco import training_split_for

        self.assertEqual(training_split_for("frame_000001.jpg"), training_split_for("frame_000001.jpg"))
        self.assertIn(training_split_for("frame_000001.jpg"), {"train", "valid"})
        assignments = {training_split_for(f"frame_{index:06d}.jpg") for index in range(100)}
        self.assertEqual(assignments, {"train", "valid"})
