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

## 4. 硬件验收状态（未完成，原因写明）

本次执行环境里 **没有检测到开发板的 CH343 串口**：
`[System.IO.Ports.SerialPort]::GetPortNames()` 只返回 `COM1`，
`pnputil /enum-devices /connected /class Ports` 只有主板原生 COM1，
没有 `USB-Enhanced-SERIAL CH343`。因此以下项目**无法在本机实测**：

| 验收项 | 状态 |
|---|---|
| 1. 上电广播 `kskbl zdjd`，手机能搜到连上 | 代码就绪，未上板实测 |
| 2. 手机发“你好”，喇叭念出；换任意中文也能念 | 代码就绪，未上板实测 |
| 3. 串口中文打印每一步 | 代码就绪，未上板实测 |
| 4. 能编译出 .bin | ✅ 已通过（见上） |

板子接上后按 README 第 5 节操作即可完成 1~3；先用 `#test` 排除硬件，
再配 Wi-Fi/Key 验证 TTS。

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
