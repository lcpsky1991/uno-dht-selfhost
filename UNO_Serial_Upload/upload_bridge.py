#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
UNO R3 串口 -> 自建服务器 桥接脚本  (与 UNO_Serial_Upload.ino 配套)

作用：读 UNO R3 通过 USB 串口发来的温湿度行，转成 JSON 后 HTTP POST 到服务器。
      UNO R3 本身无网络接口，这一步由电脑代劳；设备需保持 USB 连接。

快速开始：
    python upload_bridge.py --list                 # 列出串口，确认 Arduino 在哪个 COM
    python upload_bridge.py --dry-run              # 只打印、不 POST，先验证串口链路
    python upload_bridge.py                        # 正式上报（默认已指向玩客云）
    python upload_bridge.py --port COM5 --url http://10.168.1.104:8080/env/params

接收端（已部署）：玩客云 Armbian 10.168.1.104:8080
    /opt/dht11/dht_server.py，systemd 服务 dht-server.service，开机自启
    SQLite 存 /opt/dht11/data/dht11.db，浏览器打开 http://10.168.1.104:8080/ 看实时面板
    ⚠ 若把 UNO 的 USB 线改插到玩客云 USB 口，则由玩客云上的 dht-bridge.service
      直接采集（内核已带 ch341.ko），本机就不要再跑这个脚本，否则会重复上报。

依赖：pyserial（本机已装）；HTTP 用标准库 urllib，不需要装 requests。
     pip install pyserial     # 若缺失

串口行格式（9600 8N1），两种固件输出都能吃：
  1) UNO_Serial_Upload.ino（推荐长期运行，60 秒一条）：
       DATA,<seq>,<temperature_c>,<humidity_pct>,<sum>   sum = (seq+t+h) & 0xFF
  2) HardwareCheck/HardwareCheck.ino（自检固件，2 秒一条，方便调试）：
       OK   T=23 C  H=30 %   DP1=230  DP2=300
     脚本会自动识别 OK 开头的读数行，无需重烧即可直接上传。
  其他行（# 开头的日志、ERR 等）只打印，不上传。

默认 POST body（与工作区旧服务器接口 wifidh11.ino 保持一致）：
    {"temperature": "25", "humidity": "55"}
  Content-Type: application/json
  若你的后端要数字而非字符串，把 build_payload() 里的 str() 去掉即可。

其他：
  - 服务器连不上/返回非 2xx 不会丢数据，每条都会追加到本地 data_log.csv
    （--no-log 可关闭），字段：time,seq,temp_c,hum_pct,http_status,note
  - 串口被拔掉会自动每 2 秒重连；Ctrl+C 退出。
  - 运行本脚本前请关闭 Arduino IDE 的串口监视器，一个 COM 只能被一个程序打开。
"""

import argparse
import csv
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
from datetime import datetime

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial is missing -> pip install pyserial")

DEFAULT_URL = "http://10.168.1.104:8080/env/params"  # 玩客云 Armbian /opt/dht11
DEFAULT_BAUD = 9600
DEFAULT_TIMEOUT = 3.0
LOG_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data_log.csv")
LOG_HEADER = ["time", "seq", "temp_c", "hum_pct", "http_status", "note"]


def list_serial_ports():
    ports = list(list_ports.comports())
    if not ports:
        print("No serial port found. Check the USB cable / driver.")
        return
    print("Available serial ports:")
    for p in ports:
        print("  {:<8} {}".format(p.device, p.description or ""))
    print("\nArduino UNO R3 on this PC is usually USB-SERIAL CH340 (COM5).")


def guess_port():
    """优先挑 CH340 / Arduino，找不到就返回第一个可用口。"""
    ports = list(list_ports.comports())
    if not ports:
        return None
    for p in ports:
        text = (p.device + " " + (p.description or "")).lower()
        if "ch340" in text or "arduino" in text or "usb-serial" in text:
            return p.device
    return ports[0].device


def parse_line(line):
    """返回 (记录dict, 错误说明)。成功时错误为 None。"""
    if not line.startswith("DATA,"):
        return None, "not a DATA line"
    parts = line.split(",")
    if len(parts) != 5:
        return None, "bad field count"
    try:
        seq, t, h, chk = (int(x) for x in parts[1:])
    except ValueError:
        return None, "non-numeric field"
    if ((seq + t + h) & 0xFF) != chk:
        return None, "checksum mismatch (partial line / noise)"
    if not (-40 <= t <= 100 and 0 <= h <= 100):
        return None, "value out of plausible range"
    return {"seq": seq, "temp_c": t, "hum_pct": h, "src": "DATA"}, None


OK_RE = re.compile(r"\bT=(-?\d+)\s*C\s+H=(-?\d+)\s*%")


def parse_ok_line(line, seq):
    """解析 HardwareCheck.ino 的读数行，例如 'OK   T=23 C  H=30 %   DP1=230 ...'。
    seq 由调用方递增（这种固件输出里没有序号）。"""
    m = OK_RE.search(line)
    if not m:
        return None, "malformed OK line"
    t, h = int(m.group(1)), int(m.group(2))
    if not (-40 <= t <= 100 and 0 <= h <= 100):
        return None, "value out of plausible range"
    return {"seq": seq, "temp_c": t, "hum_pct": h, "src": "HardwareCheck"}, None


def build_payload(rec):
    """按服务器接口构造 body。后端若要求数字，去掉 str() 即可。"""
    return {"temperature": str(rec["temp_c"]), "humidity": str(rec["hum_pct"])}


def post(url, payload, timeout):
    """返回 (http_status, note)。失败时 status=0，note 为原因。"""
    data = json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(
        url, data=data, method="POST",
        headers={"Content-Type": "application/json", "Accept": "*/*"},
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            body = resp.read(200).decode("utf-8", "replace").strip()
            return resp.status, body[:120]
    except urllib.error.HTTPError as e:
        return e.code, "HTTPError: " + e.read(120).decode("utf-8", "replace").strip()
    except Exception as e:
        return 0, type(e).__name__ + ": " + str(e)[:120]


def append_log(row, enabled):
    if not enabled:
        return
    need_header = not os.path.isfile(LOG_FILE) or os.path.getsize(LOG_FILE) == 0
    with open(LOG_FILE, "a", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        if need_header:
            w.writerow(LOG_HEADER)
        w.writerow(row)


def run(args):
    port = args.port or guess_port()
    if not port:
        sys.exit("No serial port found -> run with --list, or specify --port COM5")
    ok_seq = 0   # HardwareCheck 固件没有序号，由脚本侧递增
    print("[CFG] port={} baud={} url={} timeout={}s dry_run={} log={}".format(
        port, args.baud, args.url, args.timeout, args.dry_run, not args.no_log))
    if not args.dry_run:
        print("[CFG] server is NOT verified as reachable; a timeout is normal "
              "if the server is down or the PC is on another subnet.")

    while True:
        try:
            ser = serial.Serial(port, args.baud, timeout=1)
        except Exception as e:
            print("[WARN] cannot open {}: {} -> retry in 2s".format(port, e))
            time.sleep(2)
            continue

        print("[OK] serial opened: {}".format(port))
        try:
            while True:
                raw = ser.readline()
                if not raw:
                    continue
                line = raw.decode("ascii", "ignore").strip()
                if not line:
                    continue
                if line.startswith("DATA,"):
                    rec, err = parse_line(line)
                elif line.startswith("OK") and " T=" in line:
                    ok_seq += 1
                    rec, err = parse_ok_line(line, ok_seq)
                else:
                    print("[MCU] " + line)
                    continue

                if err:
                    print("[WARN] dropped ({}) : {}".format(err, line))
                    continue

                payload = build_payload(rec)
                if args.dry_run:
                    status, note = -1, "dry-run"
                else:
                    status, note = post(args.url, payload, args.timeout)

                stamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
                ok = (status == -1) or (200 <= status < 300)
                print("{} [{}] {} seq={} T={}C H={}% -> status={} {}".format(
                    stamp, "OK" if ok else "FAIL", rec["src"], rec["seq"],
                    rec["temp_c"], rec["hum_pct"], status, note))
                append_log([stamp, rec["seq"], rec["temp_c"], rec["hum_pct"],
                            status, note], not args.no_log)
        except KeyboardInterrupt:
            print("\nBye.")
            try:
                ser.close()
            except Exception:
                pass
            return
        except Exception as e:
            print("[WARN] serial lost ({}: {}) -> reconnect in 2s".format(
                type(e).__name__, e))
        finally:
            try:
                ser.close()
            except Exception:
                pass
        time.sleep(2)


def main():
    ap = argparse.ArgumentParser(description="UNO R3 serial -> HTTP bridge")
    ap.add_argument("--list", action="store_true", help="list serial ports and exit")
    ap.add_argument("--port", help="serial port, e.g. COM5 (auto-detect if omitted)")
    ap.add_argument("--baud", type=int, default=DEFAULT_BAUD)
    ap.add_argument("--url", default=DEFAULT_URL, help="full POST endpoint URL")
    ap.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT)
    ap.add_argument("--dry-run", action="store_true",
                    help="print parsed data without POSTing")
    ap.add_argument("--no-log", action="store_true",
                    help="do not append to data_log.csv")
    args = ap.parse_args()
    if args.list:
        list_serial_ports()
        return
    run(args)


if __name__ == "__main__":
    main()
