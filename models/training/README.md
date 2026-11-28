# 电脑端模型训练（学习代码）

这部分在电脑上用 **Python** 运行；它不在 ESP32-S3 上运行。当前没有真实数据集时，请只阅读代码和目录约定，不要执行训练命令。

## 目录约定

```text
data/corridor-v01/
├─ images/
│  ├─ train/
│  ├─ val/
│  └─ test/
└─ labels/
   ├─ train/
   ├─ val/
   └─ test/
```

每张图片对应一个同名 `.txt` 标注文件。每一行格式为：

```text
类别编号 中心x 中心y 宽 高
```

其中坐标均被归一化到 0–1。类别编号固定为 `0=person`、`1=obstacle`。

## 学习顺序

1. 读 [corridor.yaml](corridor.yaml)：了解模型在哪里找图片、类别叫什么。
2. 读 [train_model.py](train_model.py)：了解训练的输入、输出和参数。
3. 读 [evaluate_model.py](evaluate_model.py)：了解为什么要用独立测试集。
4. 有真实数据和 Python 环境后，再安装 `ultralytics` 并执行脚本。

## 从训练到眼镜

Python 训练会产生电脑端模型，例如 `.pt`。部署到 ESP32-S3 时，不直接把 `.pt` 文件复制到开发板；应使用 Espressif 的 `esp-detection` / ESP-DL 工具链导出、量化为 `.espdl`，并使用它生成的 ESP-IDF 示例工程。

官方 ESP-Detection 已提供训练、量化和部署的整合流程；本项目的 `firmware/corridor_assist` 用于学习“检测结果怎样变成风险提醒”，不伪造具体模型 API。
