import json
from pathlib import Path

import pythoncom
import win32com.client


A01 = Path(
    r"D:\codex\projects\智能眼镜\mechanical\smart-glasses-integration"
    r"\native\smart-v01\A01_Smart_Glasses_Integration_v01.SLDASM"
)
OUT = A01.parents[2] / "a01_applied_transforms.json"


def call_or_value(obj, name):
    value = getattr(obj, name)
    if callable(value):
        try:
            return value()
        except Exception:
            return value
    return value


pythoncom.CoInitialize()
sw = win32com.client.GetActiveObject("SldWorks.Application")
errors = win32com.client.VARIANT(pythoncom.VT_BYREF | pythoncom.VT_I4, 0)
warnings = win32com.client.VARIANT(pythoncom.VT_BYREF | pythoncom.VT_I4, 0)
model = sw.OpenDoc6(str(A01), 2, 1, "", errors, warnings)
if model is None:
    raise RuntimeError(f"无法打开 {A01}")

items = []
for component in model.GetComponents(False) or []:
    transform = call_or_value(component, "Transform2")
    array = list(call_or_value(transform, "ArrayData")) if transform else None
    try:
        box = list(component.GetBox(False, False))
    except Exception:
        box = None
    items.append(
        {
            "name": str(call_or_value(component, "Name2")),
            "transform_array": array,
            "box_m": box,
        }
    )

OUT.write_text(
    json.dumps({"source": str(A01), "components": items}, ensure_ascii=False, indent=2),
    encoding="utf-8",
)
print(OUT)
