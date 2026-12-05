#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
玩客云上的串口 → HTTP 桥接（Python 标准库，零第三方依赖，不需要 pyserial）

UNO R3 的 USB 线插到玩客云 USB 口后，CH340 会生成 /dev/ttyUSB0，
本脚本用 termios 以 9600 8N1 原始模式读取，解析温湿度行并 POST 到本机
dht_server.py（默认 http://127.0.0.1:8080/env/params）。

能识别两种 UNO 端固件输出：
    DATA,<seq>,<temp>,<hum>,<sum>                 UNO_Serial_Upload.ino（推荐，60 秒一条）
    OK   T=23 C  H=30 %   DP1=230  DP2=300      HardwareCheck.ino（自检固件，2 秒一条）

⚠ 上报节流：自检固件 2 秒一条，若不节流一天会写 4 万多条，24h 曲线也会被
  5000 条上限截断成 2.8 小时。默认 --min-interval 50 秒（略小于正式固件的 60 秒
  周期，避免把 60 秒那条也误杀）；跳过时静默，不写日志。--min-interval 0 可关闭。
  仅在 POST 成功时更新时间戳，网络/服务异常时会持续重试。

其余行（启动横幅、ERR、# 日志）只打印不上传；读传感器失败绝不上传脏数据。

运行：  python3 -u dht_bridge.py
       python3 -u dht_bridge.py --device /dev/ttyUSB0 --url http://127.0.0.1:8080/env/params
       python3 -u dht_bridge.py --list         列出可用串口设备

注意：Linux 打开 USB 串口会触发 UNO 自动复位，开头几秒会收到启动横幅，属正常。
      没有 /dev/ttyUSB* 时每 5 秒重试一次，所以可以先启动服务、后插 USB 线。
"""

import argparse
import glob
import json
import os
import re
import select
import sys
import termios
import time
import urllib.request
from datetime import datetime

DEFAULT_URL = "http://127.0.0.1:8080/env/params"
DEFAULT_MIN_INTERVAL = 50.0        # 秒；见文件头「上报节流」说明
OK_RE = re.compile(r"\bT=(-?\d+)\s*C\s+H=(-?\d+)\s*%")


def should_post(now, last, min_interval):
    """是否允许本次上报。min_interval<=0 关闭节流；首次总是允许。"""
    return min_interval <= 0 or last is None or (now - last) >= min_interval


def find_device():
    devs = sorted(glob.glob("/dev/ttyUSB*")) + sorted(glob.glob("/dev/ttyACM*"))
    return devs[0] if devs else None


def list_devices():
    devs = sorted(glob.glob("/dev/ttyUSB*")) + sorted(glob.glob("/dev/ttyACM*"))
    print("Serial devices: " + (", ".join(devs) if devs else "none"))
    if not devs:
        print("Plug the UNO USB cable into the onecloud USB port, then check:")
        print("  dmesg | grep -i -E 'ch34|usbserial|ttyUSB'")
        print("  modprobe ch341   # if the kernel has the module built")


def open_uart(path, baud=9600):
    """以 8N1 原始模式打开串口，返回 fd。"""
    flag = getattr(termios, "B" + str(baud), termios.B9600)
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    a = termios.tcgetattr(fd)
    a[0] = 0                                              # iflag：禁掉所有输入变换
    a[1] = 0                                              # oflag：原始输出
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL | flag   # cflag
    a[3] = 0                                              # lflag：非规范模式
    a[4] = flag                                           # ispeed
    a[5] = flag                                           # ospeed
    a[6][termios.VMIN] = 0
    a[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, a)
    return fd


def read_lines(fd, timeout=1.0):
    """逐行产出（O_NONBLOCK + select，不会永久阻塞）。"""
    buf = b""
    while True:
        ready, _, _ = select.select([fd], [], [], timeout)
        if not ready:
            continue
        chunk = os.read(fd, 4096)
        if not chunk:
            raise OSError("serial device EOF / unplugged")
        buf += chunk
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            yield raw.decode("utf-8", "ignore").strip()


def parse(line):
    """返回 (temp, hum)，非数据行或校验失败返回 None。"""
    if line.startswith("DATA,"):
        parts = line.split(",")
        if len(parts) != 5:
            return None
        try:
            seq, t, h, chk = (int(x) for x in parts[1:])
        except ValueError:
            return None
        if ((seq + t + h) & 0xFF) != chk:
            return None
        return (t, h) if (-40 <= t <= 100 and 0 <= h <= 100) else None
    if line.startswith("OK") and " T=" in line:
        m = OK_RE.search(line)
        if not m:
            return None
        t, h = int(m.group(1)), int(m.group(2))
        return (t, h) if (-40 <= t <= 100 and 0 <= h <= 100) else None
    return None


def post(url, t, h, timeout):
    body = json.dumps({"temperature": str(t), "humidity": str(h),
                       "source": "onecloud-usb"}).encode("utf-8")
    req = urllib.request.Request(
        url, data=body, method="POST",
        headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read(120).decode("utf-8", "replace").strip()
    except Exception as e:
        return 0, "{}: {}".format(type(e).__name__, str(e)[:100])


def main():
    ap = argparse.ArgumentParser(description="onecloud serial -> HTTP bridge")
    ap.add_argument("--device", help="e.g. /dev/ttyUSB0 (auto-detect if omitted)")
    ap.add_argument("--baud", type=int, default=9600)
    ap.add_argument("--url", default=DEFAULT_URL)
    ap.add_argument("--timeout", type=float, default=3.0)
    ap.add_argument("--min-interval", type=float, default=DEFAULT_MIN_INTERVAL,
                    help="minimum seconds between successful POSTs (0 disables)")
    ap.add_argument("--list", action="store_true", help="list serial devices and exit")
    args = ap.parse_args()
    if args.list:
        list_devices()
        return

    print("[CFG] url={} baud={} min_interval={}s".format(
        args.url, args.baud, args.min_interval), flush=True)
    last_post = None                     # time.monotonic()，仅 POST 成功时更新
    while True:
        dev = args.device or find_device()
        if not dev:
            print("[WARN] no /dev/ttyUSB* found -> plug UNO into USB, retry in 5s",
                  flush=True)
            time.sleep(5)
            continue
        fd = None
        try:
            fd = open_uart(dev, args.baud)
            print("[OK] opened {} @ {}".format(dev, args.baud), flush=True)
            for line in read_lines(fd):
                if not line:
                    continue
                val = parse(line)
                if val is None:
                    print("[MCU] " + line, flush=True)
                    continue
                t, h = val
                now = time.monotonic()
                if not should_post(now, last_post, args.min_interval):
                    continue                     # 节流：静默丢弃，不写日志
                status, note = post(args.url, t, h, args.timeout)
                stamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
                ok = 200 <= status < 300
                if ok:
                    last_post = now
                print("{} [{}] T={}C H={}% -> status={} {}".format(
                    stamp, "OK" if ok else "FAIL", t, h, status, note), flush=True)
        except KeyboardInterrupt:
            print("\nBye.", flush=True)
            if fd is not None:
                os.close(fd)
            return
        except Exception as e:
            print("[WARN] {}: {} -> reconnect in 5s".format(
                type(e).__name__, e), flush=True)
        finally:
            if fd is not None:
                try:
                    os.close(fd)
                except OSError:
                    pass
        time.sleep(5)


if __name__ == "__main__":
    main()
