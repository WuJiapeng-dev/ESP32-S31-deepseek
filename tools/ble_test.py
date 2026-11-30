#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ble_test.py - 用电脑的 USB 蓝牙适配器模拟手机 BLE 调试助手。

作用：
  1. 扫描并连接 kskbl zdjd
  2. 订阅 Notify 6a400003-...
  3. 往 Write 6a400002-... 依次写 #status 和一段中文
  4. 打印板子回传的 Notify

用法（在仓库根目录）：
  set PYTHONPATH=.tools\\bleak
  python tools\\ble_test.py 你好
"""
import asyncio
import sys

from bleak import BleakClient, BleakScanner

NAME = "kskbl zdjd"
SVC_UUID = "6a400001-b5a3-f393-e0a9-e50e24dcca9e"
WRITE_UUID = "6a400002-b5a3-f393-e0a9-e50e24dcca9e"
NOTIFY_UUID = "6a400003-b5a3-f393-e0a9-e50e24dcca9e"


def on_notify(_sender, data: bytearray):
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        text = data.hex()
    print("  [Notify] %s" % text, flush=True)


async def main() -> int:
    text = sys.argv[1] if len(sys.argv) > 1 else "你好"

    print("正在扫描 BLE（10 秒）...", flush=True)
    found = await BleakScanner.discover(timeout=10, return_adv=True)

    target = None
    print("扫描到的设备：", flush=True)
    for dev, adv in found.values():
        nm = adv.local_name or dev.name or "(无名)"
        print("  %-18s %-22s rssi=%s" % (dev.address, nm, adv.rssi), flush=True)
        if nm == NAME or SVC_UUID.lower() in [u.lower() for u in (adv.service_uuids or [])]:
            target = dev

    if target is None:
        print("没找到广播名 \"%s\"，请确认板子已上电并在广播。" % NAME, flush=True)
        return 1

    print("找到目标：%s (%s)，开始连接..." % (target.address, target.name), flush=True)

    disconnected = asyncio.Event()

    def on_disconnect(_client):
        print("  [连接断开]", flush=True)
        disconnected.set()

    async with BleakClient(target, disconnected_callback=on_disconnect, timeout=20) as client:
        print("已连接，MTU=%s" % getattr(client, "mtu_size", "?"), flush=True)

        services = client.services
        print("GATT 服务：", flush=True)
        for s in services:
            print("  %s" % s.uuid, flush=True)
            for ch in s.characteristics:
                print("    %s  %s" % (ch.uuid, ch.properties), flush=True)

        await client.start_notify(NOTIFY_UUID, on_notify)
        print("已订阅 Notify", flush=True)

        await asyncio.sleep(0.5)
        print("写入 #status ...", flush=True)
        await client.write_gatt_char(WRITE_UUID, "#status".encode(), response=True)
        await asyncio.sleep(2)

        print("写入文本：%s ..." % text, flush=True)
        await client.write_gatt_char(WRITE_UUID, text.encode("utf-8"), response=True)

        print("等待播报（最多 40 秒）...", flush=True)
        try:
            await asyncio.wait_for(disconnected.wait(), timeout=40)
        except asyncio.TimeoutError:
            pass

        await client.stop_notify(NOTIFY_UUID)

    print("测试结束。", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
