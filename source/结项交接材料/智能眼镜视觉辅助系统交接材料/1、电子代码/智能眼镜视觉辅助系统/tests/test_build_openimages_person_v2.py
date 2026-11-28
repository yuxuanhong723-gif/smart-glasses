import csv
import importlib.util
from pathlib import Path

import pytest


MODULE_PATH = Path(__file__).parents[1] / "training" / "swiftyolo_5class" / "build_openimages_person_v2.py"
SPEC = importlib.util.spec_from_file_location("build_openimages_person_v2", MODULE_PATH)
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


def row(image_id, xmin, xmax, ymin, ymax, group="0", depiction="0"):
    return {
        "ImageID": image_id,
        "LabelName": module.PERSON_MID,
        "Confidence": "1",
        "XMin": str(xmin),
        "XMax": str(xmax),
        "YMin": str(ymin),
        "YMax": str(ymax),
        "IsGroupOf": group,
        "IsDepictionOf": depiction,
    }


def test_area_bins_match_design_thresholds():
    assert module.area_bin(0.15) == "large"
    assert module.area_bin(0.03) == "medium"
    assert module.area_bin(0.0299) == "small"


def test_invalid_and_depiction_boxes_are_rejected():
    assert module.is_real_single_person(row("a", 0.1, 0.6, 0.1, 0.6))
    assert not module.is_real_single_person(row("a", 0.1, 0.6, 0.1, 0.6, depiction="1"))
    assert not module.valid_normalized_box(row("a", 0.6, 0.1, 0.1, 0.6))


def test_selection_excludes_groups_depictions_and_large_crowds():
    rows = [
        row("good", 0.1, 0.7, 0.1, 0.7),
        row("group", 0.1, 0.7, 0.1, 0.7, group="1"),
        row("screen", 0.1, 0.7, 0.1, 0.7, depiction="1"),
    ]
    rows.extend(row("crowd", i / 10, i / 10 + 0.05, 0.1, 0.3) for i in range(4))
    selected, audit = module.select_candidates(rows, {"large": 1, "medium": 0, "small": 0}, 1, 1)
    assert set(selected) == {"good"}
    assert audit["miap_rejections"] == {
        "contains_group": 1,
        "contains_depiction": 1,
        "more_than_three_people": 1,
    }


def test_coco_box_and_near_duplicate():
    assert module.coco_box([0.1, 0.6, 0.2, 0.7], 100, 200) == pytest.approx([10, 40, 50, 100])
    assert module.near_duplicate(0b1010, [0b1011], 1)
    assert not module.near_duplicate(0b1010, [0b0101], 1)


def test_range_chunk_keeps_line_crossing_the_next_boundary(monkeypatch):
    payload = b"ImageID,Value\na,one\nb,two\nc,three\n"

    class Response:
        def __init__(self, data):
            self.data = data

        def __enter__(self):
            return self

        def __exit__(self, *args):
            return None

        def read(self):
            return self.data

    def fake_open(request, timeout):
        value = request.headers["Range"].removeprefix("bytes=")
        start, end = map(int, value.split("-"))
        return Response(payload[start : end + 1])

    monkeypatch.setattr(module.urllib.request, "urlopen", fake_open)
    fields = ["ImageID", "Value"]
    url = "https://example.invalid/data.csv"
    first = module._range_selected_rows(url, 0, 23, len(payload), {"a", "b", "c"}, fields, 64)
    second = module._range_selected_rows(url, 24, len(payload) - 1, len(payload), {"a", "b", "c"}, fields, 64)
    assert {row["ImageID"] for row in first + second} == {"a", "b", "c"}
