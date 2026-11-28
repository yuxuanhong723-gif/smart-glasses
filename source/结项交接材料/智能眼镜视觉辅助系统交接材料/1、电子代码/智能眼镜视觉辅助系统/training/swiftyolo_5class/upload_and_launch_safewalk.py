"""Resume SafeWalk archive upload, then unpack and launch remote training.

用途：
  将本地打包的 SafeWalk 两分类数据集归档断点续传到远端 GPU 服务器，
  校验字节数后解包，并以 nohup 后台启动 Swift-YOLO 训练。
  全程将状态（connecting/uploading/unpacking/training_started/failed）
  写入本地状态 JSON，便于外部进程监控。

运行环境/依赖：
  需要 paramiko（SSH/SFTP）。远端为 AutoDL 主机，密码通过
  环境变量 TRAIN_SSH_PASSWORD 提供。

用法示例（设置环境变量后运行）：
    $env:SAFEWALK_ARCHIVE = "D:\\...\\pedestrian_vehicle_2class_safewalk_clean.tar.gz"
    $env:SAFEWALK_STATUS  = "D:\\...\\upload_status.json"
    $env:TRAIN_SSH_PASSWORD = "***"
    py upload_and_launch_safewalk.py
"""

import json
import os
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

import paramiko


HOST = "connect.bjb1.seetacloud.com"
PORT = 25976
USER = "root"
REMOTE_ROOT = "/root/autodl-tmp"
REMOTE_ARCHIVE = f"{REMOTE_ROOT}/pedestrian_vehicle_2class_safewalk_clean.tar.gz"
REMOTE_DATASET = f"{REMOTE_ROOT}/pedestrian_vehicle_2class_safewalk_clean"
REMOTE_WORKDIR = f"{REMOTE_ROOT}/grove_v2_2class_safewalk_clean"
REMOTE_LOG = f"{REMOTE_ROOT}/grove_v2_2class_safewalk_clean.log"


def now():
    """返回本地时区的 ISO 时间字符串（秒级精度），用于状态时间戳。"""
    return datetime.now(timezone.utc).astimezone().isoformat(timespec="seconds")


def write_status(path, **values):
    """把带时间戳的状态快照写入 JSON 文件（供外部进程轮询）。

    Args:
        path: 状态 JSON 路径。
        **values: 状态字段（state/total_bytes/error 等）。
    """
    payload = {"updated_at": now(), **values}
    path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")


def run(ssh, command):
    """在远端执行命令并返回 stdout（非零退出码时抛错）。

    Args:
        ssh: 已连接的 paramiko.SSHClient。
        command: 远端 shell 命令字符串。

    Returns:
        stdout 文本（去空白）。失败时抛 RuntimeError。
    """
    _, stdout, stderr = ssh.exec_command(command)
    out = stdout.read().decode("utf-8", "replace").strip()
    err = stderr.read().decode("utf-8", "replace").strip()
    code = stdout.channel.recv_exit_status()
    if code:
        raise RuntimeError(f"Remote command failed ({code}): {err or out}")
    return out


def main():
    """主流程：断点续传归档 → 校验 → 解包 → 后台启动训练。"""
    # 从环境变量读取本地归档、状态文件与远端密码
    archive = Path(os.environ["SAFEWALK_ARCHIVE"])
    status_path = Path(os.environ["SAFEWALK_STATUS"])
    password = os.environ["TRAIN_SSH_PASSWORD"]
    total = archive.stat().st_size
    write_status(status_path, state="connecting", total_bytes=total)

    ssh = paramiko.SSHClient()
    ssh.set_missing_host_key_policy(paramiko.AutoAddPolicy())
    ssh.connect(HOST, port=PORT, username=USER, password=password, timeout=30, banner_timeout=30, auth_timeout=30)
    try:
        sftp = ssh.open_sftp()
        # 查询远端已上传字节数，实现断点续传
        try:
            remote_size = sftp.stat(REMOTE_ARCHIVE).st_size
        except OSError:
            remote_size = 0
        # 远端已有文件比本地还大（版本不一致）→ 删除重新上传
        if remote_size > total:
            sftp.remove(REMOTE_ARCHIVE)
            remote_size = 0

        # 从已上传位置继续追加写入，每 8 MiB 更新一次进度状态
        started = time.monotonic()
        last_mark = remote_size
        write_status(status_path, state="uploading", local_bytes=remote_size, total_bytes=total, remote_path=REMOTE_ARCHIVE)
        with archive.open("rb") as source:
            source.seek(remote_size)
            with sftp.open(REMOTE_ARCHIVE, "ab") as target:
                while True:
                    block = source.read(8 * 1024 * 1024)
                    if not block:
                        break
                    target.write(block)
                    remote_size += len(block)
                    if remote_size - last_mark >= 8 * 1024 * 1024:
                        elapsed = max(time.monotonic() - started, 0.001)
                        write_status(status_path, state="uploading", local_bytes=remote_size, total_bytes=total, bytes_per_second=(remote_size - last_mark) / elapsed)
                        last_mark = remote_size
                        started = time.monotonic()
        sftp.close()
        # 上传完成后用远端 stat 校验字节数一致
        verified = int(run(ssh, f"stat -c %s {REMOTE_ARCHIVE}"))
        if verified != total:
            raise RuntimeError(f"Upload verification mismatch: local={total}, remote={verified}")
        # 解包归档到 REMOTE_ROOT
        write_status(status_path, state="unpacking", local_bytes=total, total_bytes=total)
        run(ssh, f"mkdir -p {REMOTE_DATASET} && tar -xzf {REMOTE_ARCHIVE} -C {REMOTE_ROOT}")
        # 用 nohup 后台启动训练，输出重定向到日志，echo $! 返回 PID
        write_status(status_path, state="launching_training", local_bytes=total, total_bytes=total)
        command = " ".join([
            f"cd {REMOTE_ROOT};",
            "export PYTHONPATH=/root/autodl-tmp:/root/autodl-tmp/training/swiftyolo_5class/vendor/yapf_shim:/root/autodl-tmp/training/swiftyolo_5class/vendor/mmcv_ops_shim;",
            f"mkdir -p {REMOTE_WORKDIR};",
            "nohup /root/miniconda3/bin/python training/swiftyolo_5class/run_training.py configs/swift_yolo/swift_yolo_tiny_1xb16_300e_coco.py",
            f"--work-dir {REMOTE_WORKDIR} --amp",
            "--cfg-options",
            "load_from=/root/autodl-tmp/pretrained_grove_v2_5class_epoch75.pth",
            "num_classes=2",
            f"data_root={REMOTE_DATASET}",
            "train_data=train/images/ val_data=valid/images/",
            "height=192 width=192 imgsz='(192,192)' batch=16 workers=4 val_batch=16 val_workers=4",
            "epochs=200 val_interval=1 train_cfg.max_epochs=200 default_hooks.param_scheduler.max_epochs=200",
            "optim_wrapper.optimizer.lr=0.001",
            f"> {REMOTE_LOG} 2>&1 < /dev/null & echo $!",
        ])
        pid = run(ssh, command)
        write_status(status_path, state="training_started", local_bytes=total, total_bytes=total, remote_workdir=REMOTE_WORKDIR, remote_log=REMOTE_LOG, training_pid=pid)
        print(f"Training started: PID {pid}")
    except Exception as exc:
        # 任何失败都写入 failed 状态，便于外部进程感知
        write_status(status_path, state="failed", total_bytes=total, error=str(exc))
        raise
    finally:
        ssh.close()


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise
