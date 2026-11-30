#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tts_probe.py - 在电脑上先验证 DeepSeek TTS 的 Key / 网络 / 返回音频是否正常。

不上板子也能确认：
  1. Key 有效
  2. 能拿到 24kHz/16bit/单声道 PCM
  3. 文本能正常合成（保存成 .pcm，可用 Audacity 以“无符号/有符号 16bit 小端 单声道 24kHz”导入）

用法（cmd）：
  set DEEPSEEK_API_KEY=sk-xxxx
  python tools\\tts_probe.py 你好
  python tools\\tts_probe.py "今天天气不错" --out test.pcm
  python tools\\tts_probe.py 你好 --voice tide

只用 Python 标准库，不装第三方包。
"""
import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.request
import wave

URL = "https://api.deepseek.com/v1/tools/tts"


def main() -> int:
    ap = argparse.ArgumentParser(description="DeepSeek TTS 连通性测试")
    ap.add_argument("text", nargs="?", default="你好", help="要合成的文字")
    ap.add_argument("--key", default=os.environ.get("DEEPSEEK_API_KEY", ""),
                    help="API Key；默认读环境变量 DEEPSEEK_API_KEY")
    ap.add_argument("--voice", default="stella", choices=["stella", "tide"])
    ap.add_argument("--out", default="tts_probe.pcm", help="PCM 输出文件")
    ap.add_argument("--wav", action="store_true", help="同时生成同名 .wav 方便试听")
    args = ap.parse_args()

    if not args.key:
        print("错误：没有 API Key。先 set DEEPSEEK_API_KEY=sk-xxxx 或用 --key 传入。")
        return 2

    body = json.dumps({
        "text": args.text,
        "voice_id": args.voice,
        "format": "pcm",
        "filter_markdown": True,
    }, ensure_ascii=False).encode("utf-8")

    req = urllib.request.Request(URL, data=body, method="POST")
    req.add_header("Authorization", "Bearer " + args.key)
    req.add_header("Content-Type", "application/json")

    print("请求 %s" % URL)
    print("文本：%s（%d 字节）" % (args.text, len(args.text.encode("utf-8"))))
    t0 = time.time()
    total = 0
    try:
        with urllib.request.urlopen(req, timeout=60) as resp:
            print("HTTP %d, Content-Type: %s" % (resp.status, resp.headers.get("Content-Type")))
            with open(args.out, "wb") as f:
                while True:
                    chunk = resp.read(4096)
                    if not chunk:
                        break
                    f.write(chunk)
                    total += len(chunk)
    except urllib.error.HTTPError as e:
        detail = e.read(500).decode("utf-8", "replace")
        print("HTTP 错误 %d：%s" % (e.code, detail))
        return 1
    except Exception as e:  # noqa: BLE001
        print("请求失败：%s" % e)
        return 1

    secs = total / 48000.0
    print("收到 %d 字节 PCM，约 %.2f 秒，耗时 %.2f 秒" % (total, secs, time.time() - t0))
    print("已保存：%s" % os.path.abspath(args.out))
    if total == 0:
        print("错误：响应体为空。")
        return 1

    if args.wav:
        wav_path = os.path.splitext(args.out)[0] + ".wav"
        with open(args.out, "rb") as src, wave.open(wav_path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(24000)
            w.writeframes(src.read())
        print("WAV 已保存：%s" % os.path.abspath(wav_path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
