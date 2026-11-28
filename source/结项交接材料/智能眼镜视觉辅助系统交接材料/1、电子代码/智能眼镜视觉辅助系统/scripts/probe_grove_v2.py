"""Query Grove Vision AI V2 over SSCMA AT protocol.

用途：
  通过 SSCMA AT 协议与 Grove Vision AI V2 交互：
  默认查询设备状态（AT+STAT?）、当前模型信息（AT+MODEL?）并
  触发一次推理（AT+INVOKE=1,0,0）。可选地先把模型元数据写入
  设备信息（AT+INFO）——支持三种预设（rollback 回退模型 /
  official 官方恢复模型 / safewalk 两分类模型）。

运行环境/依赖：
  需要 pyserial（serial）。串口波特率 921600。

用法示例：
    py probe_grove_v2.py --port COM19
    py probe_grove_v2.py --port COM19 --configure-safewalk
"""

import argparse
import base64
import json
import time

import serial


def read_for(port: serial.Serial, seconds: float) -> str:
    """持续读取串口 seconds 秒，返回累计的文本输出。

    Args:
        port: 已打开的串口。
        seconds: 读取窗口时长（秒）。

    Returns:
        UTF-8 解码后的累计输出（非法字节以替换符替代）。
    """
    deadline = time.monotonic() + seconds
    data = bytearray()
    while time.monotonic() < deadline:
        chunk = port.read(max(port.in_waiting, 1))
        if chunk:
            data.extend(chunk)
    return data.decode("utf-8", errors="replace")


def main() -> None:
    """主流程：构造 AT 命令序列，逐条发送并打印设备响应。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", required=True)
    parser.add_argument("--configure-rollback", action="store_true")
    parser.add_argument("--configure-official", action="store_true")
    parser.add_argument("--configure-safewalk", action="store_true")
    args = parser.parse_args()
    with serial.Serial(args.port, 921600, timeout=0.05, write_timeout=5) as port:
        port.reset_input_buffer()
        # 基础命令：查询设备状态
        commands = [(b"AT+STAT?\r", 2)]
        # 若指定了任一配置项，先把对应模型的元数据通过 AT+INFO 写入设备
        if args.configure_rollback or args.configure_official or args.configure_safewalk:
            # 默认：已验证的回退模型（SafeWalk YOLOv8n 224 W8A16）
            metadata = {
                "name": "SafeWalk YOLOv8n 224 W8A16",
                "version": "1.0.0",
                "category": "Object Detection",
                "model_type": "TFLite",
                "algorithm": "YOLO",
                "description": "Validated rollback model",
                "classes": ["pedestrian", "vehicle", "obstacle"],
                "size": "2772496",
                "isCustom": True,
            }
            if args.configure_official:
                # Seeed 官方恢复模型（Person Detection）
                metadata = {
                    "uuid": "f2b99229ba108c82de9379c4b6ad6354",
                    "name": "Person Detection",
                    "version": "1.0.0",
                    "category": "Object Detection",
                    "model_type": "TFLite",
                    "algorithm": "Swift-YOLO Nano Power By SSCMA",
                    "description": "Official Seeed Grove Vision AI V2 recovery model",
                    "classes": ["person"],
                    "devices": "we2",
                    "size": "1683536",
                    "author": "Seeed Studio",
                    "checksum": "md5:f2b99229ba108c82de9379c4b6ad6354",
                    "license": "MIT",
                }
            if args.configure_safewalk:
                # SafeWalk 两分类模型（192 INT8/Vela）
                metadata = {
                    "uuid": "ff7804c0325f813995ad576a134709e8",
                    "name": "SafeWalk Pedestrian Vehicle 192 INT8",
                    "version": "1.0.0",
                    "category": "Object Detection",
                    "model_type": "TFLite",
                    "algorithm": "Swift-YOLO Tiny Power By SSCMA",
                    "description": "SafeWalk two-class reviewed v2, best epoch 176, 192 INT8/Vela",
                    "classes": ["pedestrian", "vehicle"],
                    "devices": "we2",
                    "size": "1074080",
                    "author": "SafeWalk",
                    "checksum": "md5:2d089c2de3ecdbb03f08aa48f6792d0d",
                }
            # 元数据 → 紧凑 JSON → Base64，塞进 AT+INFO="..."
            encoded = base64.b64encode(json.dumps(metadata, separators=(",", ":")).encode()).decode()
            commands.append((f'AT+INFO="{encoded}"\r'.encode(), 3))
        # 追加：查询模型信息 + 触发一次推理
        commands.extend(((b"AT+MODEL?\r", 2), (b"AT+INVOKE=1,0,0\r", 10)))
        for command, wait in commands:
            print(f"> {command.decode().strip()}", flush=True)
            port.write(command)
            port.flush()
            print(read_for(port, wait).strip(), flush=True)


if __name__ == "__main__":
    main()
