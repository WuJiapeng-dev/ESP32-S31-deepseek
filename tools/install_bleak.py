#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
install_bleak.py - 不依赖 pip 临时目录，直接把 bleak 及其 Windows 依赖的 wheel
下载并解压到本地目录（默认 .bleaklib），供 tools/ble_test.py 使用。

背景：本机 pip 在受限环境里无法写自己的临时文件（PermissionError），
但直接 HTTP 下载 + zipfile 解压是可行的。

用法：
  python tools\\install_bleak.py [目标目录]
然后：
  set PYTHONPATH=<目标目录>
  python tools\\ble_test.py 你好
"""
import json
import os
import sys
import urllib.request
import zipfile

PKGS = [
    "bleak",
    "typing-extensions",
    "winrt-runtime",
    "winrt-windows-foundation",
    "winrt-windows-foundation-collections",
    "winrt-windows-storage-streams",
    "winrt-windows-devices-radios",
    "winrt-windows-devices-enumeration",
    "winrt-windows-devices-bluetooth",
    "winrt-windows-devices-bluetooth-advertisement",
    "winrt-windows-devices-bluetooth-genericattributeprofile",
]


def pick_wheel(files):
    for f in files:
        fn = f["filename"]
        if not fn.endswith(".whl"):
            continue
        if "py3-none-any" in fn:
            return f
        if "cp311-cp311-win_amd64" in fn or "cp311-abi3-win_amd64" in fn:
            return f
    return None


def main():
    dest = sys.argv[1] if len(sys.argv) > 1 else ".bleaklib"
    os.makedirs(dest, exist_ok=True)
    for name in PKGS:
        url = "https://pypi.org/pypi/%s/json" % name
        f = None
        for attempt in range(3):
            try:
                print("查询 %s ...（第 %d 次）" % (name, attempt + 1), flush=True)
                data = json.load(urllib.request.urlopen(url, timeout=60))
                f = pick_wheel(data["urls"])
                break
            except Exception as e:  # noqa: BLE001
                print("  失败：%s" % e, flush=True)
        if f is None:
            print("  跳过 %s（下载失败或没有 wheel）" % name, flush=True)
            continue
        print("  下载 %s" % f["filename"], flush=True)
        blob = urllib.request.urlopen(f["url"], timeout=120).read()
        with zipfile.ZipFile(io_bytes(blob)) as z:
            z.extractall(dest)
        print("  解压完成（%d 字节）" % len(blob), flush=True)
    print("完成：%s" % os.path.abspath(dest))


def io_bytes(b):
    import io
    return io.BytesIO(b)


if __name__ == "__main__":
    main()
