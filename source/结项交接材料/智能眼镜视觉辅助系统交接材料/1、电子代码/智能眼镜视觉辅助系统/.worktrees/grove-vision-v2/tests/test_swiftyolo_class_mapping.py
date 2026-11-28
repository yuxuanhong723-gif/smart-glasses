import unittest


class ClassMappingTest(unittest.TestCase):
    def test_rod_categories_are_mapped_to_the_five_deployment_classes(self):
        from training.swiftyolo_5class.class_mapping import CLASS_NAMES, remap_category

        self.assertEqual(CLASS_NAMES, ["pedestrian", "vehicle", "trashbin", "stairs", "pole"])
        self.assertEqual(remap_category(3), 0)
        self.assertEqual(remap_category(0), 1)
        self.assertEqual(remap_category(2), 1)
        self.assertEqual(remap_category(9), 2)
        self.assertEqual(remap_category(4), 3)
        self.assertEqual(remap_category(6), 4)
        self.assertIsNone(remap_category(7))
