#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
voice_loop_test.py - 鑷祴锛氬厛璁╁枃鍙康涓€鍙ワ紝鍐嶈楹﹀厠椋庡綍涓嬫潵閫?ASR銆?
鐢ㄦ硶锛?  python tools\\voice_loop_test.py COM8 浣犲ソ
"""
import sys
import threading
import time

import serial


def main() -> int:
    port = sys.argv[1] if len(sys.argv) > 1 else "COM8"
    text = sys.argv[2] if len(sys.argv) > 2 else "浣犲ソ"

    p = serial.Serial(port, 115200, timeout=0.2)
    p.dtr = False
    p.rts = False
    time.sleep(1.0)
    p.reset_input_buffer()

    buf = bytearray()
    stop = threading.Event()

    def reader():
        while not stop.is_set():
            data = p.read(4096)
            if data:
                buf.extend(data)
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    print("\n>>> 绛夊緟鏉垮瓙鍚姩骞惰繛涓?Wi-Fi ...", flush=True)
    time.sleep(4.0)

    print(">>> #say %s" % text, flush=True)
    p.write(("#say " + text + "\r\n").encode("utf-8"))
    p.flush()
    # TTS 鑱旂綉鍚堟垚绾?2.5~3.5 绉掑悗寮€濮嬪嚭澹帮紝杩欐椂鍐嶅綍闊?    time.sleep(1.6)

    print(">>> #talk", flush=True)
    p.write(b"#talk\r\n")
    p.flush()

    time.sleep(28)
    stop.set()
    t.join(timeout=1)
    p.close()
    with open("voice_loop.log", "wb") as f:
        f.write(bytes(buf))
    print("\n鏃ュ織锛歷oice_loop.log", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())

