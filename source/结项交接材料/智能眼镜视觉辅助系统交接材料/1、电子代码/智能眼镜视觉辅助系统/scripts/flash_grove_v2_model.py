"""Flash a Vela TFLite model to Grove Vision AI V2 via Seeed's XMODEM flow.

用途：
  通过 Seeed 的 XMODEM 流程，把 Vela 编译后的 TFLite 模型烧录到
  Grove Vision AI V2 的存储区：先进入 Bootloader，再发送地址配置帧
  与模型数据帧（128 字节一块，CRC16/XMODEM 校验），最后应答重启提示。

运行环境/依赖：
  需要 pyserial（serial）。模型必须是 Vela 生成的 TFLite
  （文件偏移 4 处为 b"TFL3" 标识）。

用法示例：
    py flash_grove_v2_model.py --port COM19 --model model_vela.tflite --address 0x400000
"""

from __future__ import annotations

import argparse
import hashlib
import sys
import time
from pathlib import Path

import serial


# XMODEM 协议控制字节
SOH = 0x01
EOT = 0x04
ACK = 0x06
NAK = 0x15
CAN = 0x18
CRC_MODE = 0x43
FILLER = 0x1A
BLOCK_SIZE = 128


def crc16_xmodem(data: bytes) -> int:
    """计算 XMODEM 标准 CRC16（多项式 0x1021，初值 0）。

    Args:
        data: 需要计算校验和的字节串。

    Returns:
        16 位 CRC 值。
    """
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def read_byte(port: serial.Serial, timeout: float) -> int:
    """在超时内读取单字节（返回 int），超时抛 TimeoutError。

    Args:
        port: 已打开的串口。
        timeout: 超时秒数。

    Returns:
        读到的字节值（0~255）。
    """
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = port.read(1)
        if value:
            return value[0]
    raise TimeoutError(f"等待设备响应超时（{timeout:.0f} 秒）")


def read_until_text(port: serial.Serial, marker: bytes, timeout: float) -> bytes:
    """读取串口直到出现指定文本标记（用于等待设备提示）。

    Args:
        port: 已打开的串口。
        marker: 要匹配的字节串。
        timeout: 超时秒数。

    Returns:
        从开始到标记出现的全部接收字节。

    Raises:
        TimeoutError: 超时未收到标记（附带末尾输出便于排查）。
    """
    deadline = time.monotonic() + timeout
    received = bytearray()
    while time.monotonic() < deadline:
        chunk = port.read(max(port.in_waiting, 1))
        if chunk:
            received.extend(chunk)
            if marker in received:
                return bytes(received)
    tail = bytes(received[-300:]).decode("utf-8", errors="replace")
    raise TimeoutError(f"未收到设备提示 {marker!r}，末尾输出：{tail}")


def enter_bootloader(port: serial.Serial) -> None:
    """通过 RTS 电平翻转 + 持续发送 '1' 进入 V2 Bootloader。

    触发设备打印 "Xmodem download and burn FW image" 菜单后，
    再发送一次 '1' 确认进入 XMODEM 接收模式。
    """
    port.setRTS(False)
    time.sleep(0.1)
    port.setRTS(True)
    port.reset_input_buffer()
    marker = b"Xmodem download and burn FW image"
    deadline = time.monotonic() + 15
    received = bytearray()
    # 循环发送 '1' 直到在输出中看到引导菜单标记
    while time.monotonic() < deadline and marker not in received:
        port.write(b"1")
        port.flush()
        time.sleep(0.01)
        chunk = port.read(port.in_waiting)
        if chunk:
            received.extend(chunk)
    if marker not in received:
        tail = bytes(received[-300:]).decode("utf-8", errors="replace")
        raise TimeoutError(f"无法进入 V2 Bootloader，末尾输出：{tail}")
    # 选择 XMODEM 下载分支并清空输入缓冲
    port.write(b"1")
    port.flush()
    time.sleep(0.1)
    port.reset_input_buffer()


def wait_flash_complete(port: serial.Serial, reset: bytes) -> None:
    """等待设备询问是否结束传输并重启，然后发送应答字节。

    Args:
        port: 已打开的串口。
        reset: 应答字节（b"n"=不重启 / b"y"=重启）。
    """
    marker = b"Do you want to end file transmission and reboot system"
    read_until_text(port, marker, 15)
    port.write(reset)
    port.flush()


def send_xmodem(port: serial.Serial, data: bytes, label: str) -> None:
    """以 XMODEM-CRC 协议发送数据（128 字节一块，含块号与 CRC）。

    流程：等待接收方发出 'C'（CRC 模式握手）→ 逐块发送
    [SOH][块号][~块号][128 字节][CRC16] → 每块等 ACK（重试最多 31 次）→
    最后连发 EOT 直到收到 ACK。

    Args:
        port: 已打开的串口。
        data: 待发送的完整字节串。
        label: 日志标签（如"地址配置"/"模型写入"）。
    """
    # 等待接收方以 'C' 表示 CRC 模式握手
    while read_byte(port, 60) != CRC_MODE:
        pass
    total = (len(data) + BLOCK_SIZE - 1) // BLOCK_SIZE
    for index in range(total):
        block = (index + 1) & 0xFF  # 块号 1~255 循环
        # 不足 128 字节的末块用 0x1A 填充
        payload = data[index * BLOCK_SIZE : (index + 1) * BLOCK_SIZE].ljust(BLOCK_SIZE, bytes([FILLER]))
        crc = crc16_xmodem(payload)
        # 帧 = SOH + 块号 + 块号取反 + 数据 + CRC（高字节在前）
        packet = bytes([SOH, block, 0xFF - block]) + payload + bytes([crc >> 8, crc & 0xFF])
        for attempt in range(31):
            port.write(packet)
            port.flush()
            response = read_byte(port, 60)
            if response == ACK:
                break
            if response == CAN:
                raise RuntimeError(f"设备取消了 {label} 传输")
            if response != NAK or attempt == 30:
                raise RuntimeError(f"{label} 第 {index + 1} 块响应异常：0x{response:02X}")
        if (index + 1) % 512 == 0 or index + 1 == total:
            percent = (index + 1) * 100 / total
            print(f"{label}: {index + 1}/{total} ({percent:.1f}%)", flush=True)
    # 发送 EOT 结束传输，重试直到收到 ACK
    for _ in range(31):
        port.write(bytes([EOT]))
        port.flush()
        response = read_byte(port, 60)
        if response == ACK:
            return
        if response != NAK:
            raise RuntimeError(f"{label} 结束响应异常：0x{response:02X}")
    raise RuntimeError(f"{label} EOT 重试次数过多")


def flash(port_name: str, model_path: Path, address: int) -> None:
    """烧录主流程：校验模型 → 进入 Bootloader → 写地址配置 → 写模型数据。

    Args:
        port_name: 串口名（如 "COM19"）。
        model_path: Vela TFLite 模型路径。
        address: 烧录目标地址（默认 0x400000）。
    """
    data = model_path.read_bytes()
    if data[4:8] != b"TFL3":
        raise ValueError("模型不是有效的 TFLite 文件（缺少 TFL3 标识）")
    digest = hashlib.sha256(data).hexdigest().upper()
    print(f"模型: {model_path}")
    print(f"大小: {len(data)} bytes")
    print(f"SHA256: {digest}")
    print(f"目标: {port_name} @ 0x{address:08X}")

    with serial.Serial(port_name, 921600, timeout=0.02, write_timeout=60) as port:
        enter_bootloader(port)
        print("已进入 Grove Vision AI V2 Bootloader", flush=True)

        # 先发送地址配置帧（128 字节，含魔数/地址/结尾标记）
        config = bytearray([0xFF] * BLOCK_SIZE)
        config[0:2] = b"\xC0\x5A"  # 起始魔数
        config[2:6] = address.to_bytes(4, "little")  # 烧录地址（小端）
        config[6:10] = b"\x00\x00\x00\x00"
        config[10:12] = b"\x5A\xC0"  # 结尾魔数
        port.reset_input_buffer()
        send_xmodem(port, bytes(config), "地址配置")
        wait_flash_complete(port, b"n")  # 配置阶段不重启

        # 再发送模型数据帧
        port.reset_input_buffer()
        send_xmodem(port, data, "模型写入")
        wait_flash_complete(port, b"y")  # 数据阶段确认重启
        time.sleep(3)
        # 读取重启输出，验证设备已成功重启
        reboot_output = port.read(port.in_waiting or 1)
        print("模型写入完成，设备已请求重启", flush=True)
        if reboot_output:
            print(reboot_output.decode("utf-8", errors="replace")[-500:], flush=True)


def main() -> int:
    """命令行入口；返回 0 表示烧录成功，1 表示失败。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", required=True)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--address", type=lambda value: int(value, 0), default=0x400000)
    args = parser.parse_args()
    try:
        flash(args.port, args.model.resolve(), args.address)
        return 0
    except Exception as exc:
        print(f"烧录失败：{exc}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
