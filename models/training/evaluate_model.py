"""电脑端学习脚本：仅用独立测试集评价已训练模型。"""

from pathlib import Path

from ultralytics import YOLO

ROOT = Path(__file__).resolve().parent
MODEL = ROOT / "runs" / "corridor-v01" / "weights" / "best.pt"
DATASET = ROOT / "corridor.yaml"


def main() -> None:
    model = YOLO(str(MODEL))
    # split="test" 防止拿训练集分数冒充真实效果。
    metrics = model.val(data=str(DATASET), split="test", imgsz=224)
    print("mAP50-95:", metrics.box.map)
    print("mAP50:", metrics.box.map50)
    print("precision:", metrics.box.mp)
    print("recall:", metrics.box.mr)


if __name__ == "__main__":
    main()
