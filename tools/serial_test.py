#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
serial_test.py - 通过串口触发板子本机播报，并抓完整日志。

用法：
  python tools\\serial_test.py COM8 "#say 你好"
  python tools\\serial_test.py COM8 "#test"
  python tools\\serial_test.py COM8 "你好" --wait 30
"""
import argparse
import sys
import threading
import time

import serial


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("port", nargs="?", default="COM8")
    ap.add_argument("cmd", nargs="?", default="#status")
    ap.add_argument("--wait", type=float, default=25.0, help="发命令后等待秒数")
    ap.add_argument("--out", default="serial_test.log")
    args = ap.parse_args()

    p = serial.Serial(args.port, 115200, timeout=0.2)
    p.dtr = False
    p.rts = False
    time.sleep(1.0)
    p.reset_input_buffer()

    buf = bytearray()
    stop = threading.Event()

    def reader():
        while not stop.is_set():
            try:
                data = p.read(4096)
                if data:
                    buf.extend(data)
                    sys.stdout.buffer.write(data)
                    sys.stdout.buffer.flush()
            except Exception:  # noqa: BLE001
                break

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    time.sleep(2.0)
    line = (args.cmd + "\r\n").encode("utf-8")
    print("\n>>> 发送：%s" % args.cmd, flush=True)
    p.write(line)
    p.flush()
    time.sleep(args.wait)

    stop.set()
    t.join(timeout=1)
    p.close()
    with open(args.out, "wb") as f:
        f.write(bytes(buf))
    print("\n日志已保存：%s（%d 字节）" % (args.out, len(buf)), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
