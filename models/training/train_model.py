"""电脑端学习脚本：训练走廊两类目标检测模型。

运行位置：电脑 Python 环境。
运行前：已安装 ultralytics，且数据集目录符合 corridor.yaml 的约定。
本脚本产生的 .pt 模型只能在电脑端验证；ESP32-S3 部署还需 ESP-DL 量化。
"""

from pathlib import Path

from ultralytics import YOLO

ROOT = Path(__file__).resolve().parent
DATASET = ROOT / "corridor.yaml"


def main() -> None:
    # 先使用轻量预训练模型。真实部署时应再通过 ESP-Detection/ESP-DL 处理。
    model = YOLO("yolo11n.pt")

    results = model.train(
        data=str(DATASET),
        imgsz=224,  # 首轮目标：优先近距离正前方风险的稳定与速度
        epochs=100,
        batch=16,
        project=str(ROOT / "runs"),
        name="corridor-v01",
        seed=42,  # 有助于复现同一轮训练
    )
    print("训练完成：", results)


if __name__ == "__main__":
    main()
