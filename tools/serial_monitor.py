#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
serial_monitor.py - 只读串口日志，不烧录、不复位。

用法：
  python tools\\serial_monitor.py COM8
  python tools\\serial_monitor.py COM8 --reset

退出：Ctrl + C
"""
import argparse
import sys
import time

import serial


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("port", nargs="?", default="COM8")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--reset", action="store_true", help="打开后复位一次板子")
    args = ap.parse_args()

    try:
        p = serial.Serial(args.port, args.baud, timeout=0.3)
    except Exception as e:  # noqa: BLE001
        print("打开 %s 失败：%s" % (args.port, e))
        print("请确认：1) 板子已插 USB；2) 设备管理器里的 COM 号；3) 没有别的软件占用该串口。")
        return 1

    p.dtr = False
    p.rts = False
    if args.reset:
        p.rts = True
        time.sleep(0.15)
        p.rts = False

    print("已打开 %s @ %d，按 Ctrl+C 退出" % (args.port, args.baud), flush=True)
    try:
        while True:
            data = p.read(4096)
            if data:
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
    except KeyboardInterrupt:
        pass
    finally:
        p.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
