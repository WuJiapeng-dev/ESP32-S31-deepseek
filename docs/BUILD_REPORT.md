# 构建与验证记录

- 日期：2026-11-30
- 工程：`C:\Users\yyn\Desktop\laba(deepseeek)`
- 目标：`esp32s31`（preview）
- ESP-IDF：v6.1.0（`D:\esp\v6.1\esp-idf`）
- 工具链：`riscv32-esp-elf 15.2.0` / `cmake 4.0.3` / `ninja 1.12.1`
- Python：`C:\Espressif\tools\python\v6.1\venv`（3.11.15）

## 1. 编译结果

命令（等价于 `idf.py --preview build`）：

```bat
build.bat
```

结果：

```
Project build complete.

kskbl_tts.bin binary size 0x19c8f0 bytes.
Smallest app partition is 0x400000 bytes.
0x263710 bytes (60%) free.
```

- 应用固件：`build\kskbl_tts.bin`，1,689,840 字节（首次构建）
- 最终固件（含保存失败处理、配置命令队列）：`firmware\kskbl_tts.bin`，1,690,304 字节
- SHA256：`AF9B365B3D5B477F876F462BFC1DE8917E2EE686102CE351D0D21E502D414E2C`
- 编译器告警：0（只有 IDF 自身 Kconfig 的若干 NOTE，与本工程无关）

## 2. 构建过程中真实遇到的错误（原文）

第一次直接运行 `build.bat` 时，在 cmake 配置阶段失败：

```
File "C:\Espressif\tools\python\Lib\asyncio\windows_utils.py", line 63, in pipe
    h2 = _winapi.CreateFile(
PermissionError: [WinError 5] 拒绝访问。
```

原因：`idf.py` 用 asyncio 为 `cmake` 子进程创建管道，受限沙箱禁止该操作。
这不是工程/IDF 的代码问题。**在普通完整权限的终端里运行 `build.bat` 即通过**，
本次最终构建就是这样完成的。

此外还遇到并绕开了两个环境问题：

1. `export.bat` 默认去 `C:\Users\yyn\.espressif` 找 Python 环境，失败；
   本机实际环境在 `C:\Espressif\tools`。`build.bat` 因此不调用 `export.bat`，
   而是显式设置 `IDF_PATH / IDF_TOOLS_PATH / IDF_PYTHON_ENV_PATH / PATH`。
2. `idf.py` 需要 `PYTHONUTF8=1`，否则中文 Windows 下会提示
   “Your environment is not configured to handle Unicode characters”；
   还设置了 `ESP_IDF_VERSION=6.1.0`，避免组件管理器因取不到版本号报
   `TypeError: expected string or bytes-like object, got 'NoneType'`。

## 3. TTS 端点连通性（电脑侧实测）

不带 Key 请求 `POST https://api.deepseek.com/v1/tools/tts`：

```
HTTP 401
{"error":{"message":"Authentication Fails (missing key) (request_id: ...)",
          "type":"authentication_error", ...}}
```

说明端点、URL、请求方法都正确，只差一个有效 Key。
拿到 Key 后可先在电脑上跑：

```bat
set DEEPSEEK_API_KEY=sk-xxxx
python tools\tts_probe.py 你好 --wav
```

确认能生成 `tts_probe.pcm/.wav`，再烧板子，把变量缩小到 BLE/I2S。

## 4. 烧录与上板启动记录

开发板接入后，COM8 出现（`USB-Enhanced-SERIAL CH343`）。由于 `idf.py` 的
asyncio 管道在沙箱下会失败，烧录直接用 esptool（同一个 IDF 环境的 Python）：

```bat
python -m esptool --chip esp32s31 -p COM8 -b 460800 ^
  --before default-reset --after hard-reset --no-stub write-flash ^
  --flash-mode dio --flash-size 16MB --flash-freq 80m ^
  0x2000 build\bootloader\bootloader.bin ^
  0x8000 build\partition_table\partition-table.bin ^
  0x10000 build\kskbl_tts.bin
```

结果：

```
Wrote 1690304 bytes at 0x00010000 in 50.6 seconds (267.1 kbit/s).
Verifying written data...
Hash of data verified.
Hard resetting via RTS pin...
```

复位后串口 115200 抓到关键日志：

```
I (426) main:  ESP32-S31 语音播报模块启动
I (476) cfg: 配置已载入：Wi-Fi=<已配置> Key=(已设置) 音色=stella
I (486) audio: MAX98357 SD=GPIO37 已拉高（功放使能）
I (486) audio: I2S 就绪: BCLK=GPIO57 LRC=GPIO56 DIN=GPIO38, 24000 Hz 16bit 立体声
I (896) ble: 【蓝牙】GATT 就绪：6a400001/0002/0003-b5a3-f393-e0a9-e50e24dcca9e
I (906) ble: 【蓝牙】协议栈同步完成
I (916) ble: 【蓝牙】正在广播，设备名 "kskbl zdjd"
I (926) main: 【就绪】手机搜索 BLE 名称 "kskbl zdjd" 并连接
I (2166) wifi: 【网络】已连接 <SSID>，IP 192.168.1.110
```

说明：

- 固件已正常启动，I2S/MAX98357 初始化、SD 拉高均成功
- Wi-Fi 自动连上（板子 NVS 里保留了上一版固件写入的 SSID 和 API Key，
  命名空间同为 `lcfg`，所以这次免配置）
- BLE 已进入广播，广播名就是 `kskbl zdjd`
- 第一次连接 Wi-Fi 曾报原因码 36 后自动重试成功，说明断线重连逻辑有效

### 仍未实测的一项

本机没有蓝牙射频（只有 Microsoft 的虚拟 BLE 枚举设备，`bthserv` 未运行），
无法代替手机做 GATT 连接、写特征和收 Notify。因此：

| 验收项 | 状态 |
|---|---|
| 1. 上电广播 `kskbl zdjd`，手机能搜到连上 | 串口已确认在广播；手机连接未实测 |
| 2. 手机发“你好”，喇叭念出；换任意中文也能念 | 未实测（缺 BLE 主机）；Wi-Fi/Key 已就绪 |
| 3. 串口中文打印每一步 | ✅ 已上板验证（启动/网络/BLE 日志为实拍） |
| 4. 能编译出 .bin | ✅ 已通过（见上） |

请用手机 BLE 调试助手完成第 1、2 项；若喇叭不响，先发 `#test` 区分
“I2S/功放问题”还是“TTS/Key 问题”。

## 5. 关键实现核对

- 广播名：`kskbl zdjd`（10 字符，含 1 个空格）
- Service/Write/Notify UUID 与验收要求逐字符一致
- Notify 使用 NimBLE 自动生成的 CCCD `0x2902`
- I2S：BCLK=57、LRC=56、DIN=38、SD=37（启动拉高）
- TTS：`format=pcm`，24kHz/16bit 单声道；边收边推 I2S，不缓存整段音频
- Key/Wi-Fi：只存 NVS（命名空间 `lcfg`），源码和 git 中无任何真实凭据
- 普通中文与 `#` 命令分流；命令结果走 Notify，所有步骤走中文串口日志
- 配置命令先入 4 深度队列，由独立 `ble_cmd` 任务处理，避免在 NimBLE host
  回调里做 NVS 提交 / Wi-Fi 重连导致连接卡顿
