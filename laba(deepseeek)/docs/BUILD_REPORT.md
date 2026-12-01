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

- 应用固件（首版）：1,689,840 字节
- 最终固件（TLS 修复 + 语音对话 + 自动 VAD）：`firmware\kskbl_tts.bin`，**1,855,776 字节**
- SHA256：`3E089F2D436FE5AB62903DF152DF16610F922AFBB574499EC902BA121AD4D9B3`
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

### 手机实测发现并修复的问题：TLS 握手失败

用户用手机 BLE 调试助手发送“你好”后，串口已经打印：

```
【蓝牙】已连接（conn_handle=0）
【收到】你好（6 字节）
【播放】你好
tts: 合成 7 字节文本, voice=stella
E esp-tls-mbedtls: mbedtls_ssl_handshake returned -0x7200
E esp-tls: Failed to open new connection
E tts: 连接 api.deepseek.com 失败: ESP_ERR_HTTP_CONNECT
【错误】网络连接失败（检查 Wi-Fi 和 DNS）（已收 0 字节音频）
```

说明：**手机连 BLE、写特征、板子收文字都正常**，卡在板子到
`api.deepseek.com` 的 TLS 握手。`-0x7200` 是
`MBEDTLS_ERR_SSL_INVALID_RECORD`（收到的 TLS 记录格式不对）。

排查与修复：

1. 电脑侧确认 `api.deepseek.com` 的 TLS 1.2/1.3、DNS、网络都正常（PC 与板子同一网段）。
2. 板子侧加 DNS 日志、`#net` 明文探测、串口本机命令、mbedTLS 详细日志。
3. 组合修复后握手成功：
   - `CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN` / `OUT_CONTENT_LEN`：**4096 → 16384**
     （EdgeOne 证书链较大，4KB TLS 记录缓冲最容易触发 `INVALID_RECORD`）
   - 关闭 `CONFIG_ESP_TLS_USE_DS_PERIPHERAL`（S31 预览目标走软件密码学，排除外设因素）
   - 连上 Wi-Fi 后 `esp_wifi_set_ps(WIFI_PS_NONE)`，避免省电模式干扰握手/音频流

### 修复后上板实测（串口触发，最终固件）

```
I (3309) speak: 【播放】你好
I (3309) tts: 合成 6 字节文本, voice=stella
I (3359) tts: DNS api.deepseek.com -> 120.232.219.129 (family=2)
I (5979) tts: 完成: 40320 字节 PCM（约 840 ms 音频）, 耗时 2620 ms
I (6099) speak: 【完成】已播报 6 字节文本，音频 40320 字节，耗时 2620 ms
```

换一句：

```
【串口】播报：今天天气不错
【播放】今天天气不错
tts: 完成: 72960 字节 PCM（约 1520 ms 音频）, 耗时 3696 ms
【完成】已播报 18 字节文本，音频 72960 字节，耗时 3696 ms
```

测试音：

```
【串口】播放 1kHz 测试音
audio: 测试音播放完成（1000 ms）
```

### 验收状态

| 验收项 | 状态 |
|---|---|
| 1. 上电广播 `kskbl zdjd`，手机能搜到连上 | ✅ 串口确认广播；用户手机已成功连接 |
| 2. 手机发“你好”，喇叭念出；换任意中文也能念 | ✅ BLE 收到并进入播放；TTS 已返回 40320 字节 PCM；任意中文“今天天气不错”返回 72960 字节。**喇叭是否出声需用户听感确认** |
| 3. 串口中文打印每一步 | ✅ 上板验证（启动/网络/BLE/收到/播放/完成/错误均为实拍） |
| 4. 能编译出 .bin | ✅ 已通过（见上） |

> 本机没有蓝牙射频，手机连接与写特征这一步由用户的 BLE 调试助手完成；
> 我通过新增的串口命令 `#say` 复现了同一条 TTS→I2S 播放链路。

### 4.3 长文本问题（手机 MTU=23）

手机截图显示“发送 141/183/262 Byte”，但串口每次只收到 **20 字节**：

```
【收到】高压就是计算�（20 字节）
tts: 合成 20 字节文本
HTTP 400: Invalid request body: invalid unicode code point
```

根因不是 TTS，而是手机 App 没有按 MTU 分包：默认 MTU=23，单次 Write 最多
20 字节，App 把后面的字节丢掉了，且最后一个汉字被切成半个。

固件的处理：

- 静默窗口 300ms → 600ms，给连续分包留时间；
- 新增 `utf8_complete()`：末尾是半个汉字时最多再等 1.5 秒，仍不完整就
  Notify `【错误】文本被截断:请改WriteDefault或设MTU247`，不再把坏 UTF-8 送 TTS。

手机侧解决：**Write No Response → Write Default**，或换 nRF Connect（自动
请求 MTU=247），或在 App 里把 MTU 设为 247。

### 4.4 板载麦克风语音对话（新增）

从板子资料 `ble__routines/04_bt_a2dp_sink` 找到 BSP 引脚并本地化
`esp_codec_dev`（含 ES8389 驱动）：

- ES8389 I2S：BCLK=GPIO3、LRCK=GPIO4、SDOUT=GPIO6、无 MCLK、codec 从模式
- ES8389 I2C：SDA=GPIO0、SCL=GPIO1、地址 0x20
- 麦克风挂 **I2S1**，MAX98357 继续挂 I2S0，互不冲突
- 录音 16kHz/16bit/mono，3 秒约 96KB，全部在内存，无 PSRAM 依赖

链路：`#talk` → 录音 3s → `POST /v1/tools/asr`（multipart WAV）
→ `POST /chat/completions` → 现有 TTS 播报。

上板自测（用喇叭念“你好”，麦克风同时录下来）：

```
【语音】请说话，录音 3 秒...
ASR HTTP 200：{"text":"他这是行，只是。你好。","duration_ms":3000}
【语音】识别到：他这是行，只是。你好。
HTTP 200：{"choices":[{"message":{"content":"你好！你这句话好像没说完..."}}]}
【语音】回答：你好！你这句话好像没说完，能再说清楚一点吗？
【完成】已播报 102 字节文本，音频 324480 字节
```

识别结果里出现了“你好”，证明麦克风拾音、ASR、对话、TTS 四段都通。
环境噪声会影响识别，正式使用时对着板子正常说话即可。

### 4.5 自动对话（VAD，默认开启）

`#talk` 还需要按一下，用户要求“说一句就自动识别回答”，所以加了本地 VAD：

- 每 20ms 读一帧 16k PMC，算平均绝对值；
- 开机先测 0.5 秒环境噪声，阈值 = `噪声×4+400`，最低 800；
- 连续 5 帧超阈值才开始录音，避免空调/远处说话误触发；
- 保留 200ms 预录，避免吃掉开头；
- 静音 0.5 秒认为一句说完，最长 3 秒；
- 识别→对话→TTS 同步播报，播报期间暂停监听，播完 1 秒再听。

上板日志（开机自适应）：

```
I (4394) voice: 【自动】已开启：环境噪声=256 说话阈值=1424
```

同一版固件在安静房间里观察 15 秒没有误触发；`#auto off` 可暂停，
`#auto on` 恢复。环境噪声大的房间建议调高阈值或改用 `#talk`。

### 4.6 配置 v2 / 网页接口 / 关机指令（本次改动）

- 配置迁到新的 NVS 命名空间 **`lcfg2`**，不再读取旧的 `lcfg`；
- `app_cfg_t` 新增 `bt_name`、`provider`、`model`、`base_url`；
- 启动顺序改为：NVS → 读取并打印全部配置 → I2S/麦克风 → WiFi → 播放/串口/日志
  → NimBLE → **只有 `cfg_ready()` 为真才 `voice_auto_start()`**；配置不完整时
  只打印“等待配置”，不启动 AI；
- 新增 HTTP 服务：`/api/state`、`/api/save`、`/api/logs`、`/api/test`、
  `/api/chat`、`/api/reset`，带 CORS/OPTIONS；
- 串口日志经 `log_ring` 镜像，`/api/logs?id=N` 增量返回；
- `bt_name` 用于 BLE GAP 名称和广播包，网页保存后停广播→改名→重新广播；
- 关机指令：ASR 文本命中“关机/退下/关闭对话…”时锁存 `s_shutdown`，
  停止 AI 会话，`#auto on`/`#talk`/`#ask` 拒绝，等待复位重启。

构建结果：

```
kskbl_tts.bin binary size 0x1ce820 bytes (1,894,432 bytes)
SHA256: 25AB4A530292149D64E4F3AE2D5DDCDC9BF9F8B505F40D6366911B1C272F05C9
```

**烧录状态：已烧录到 COM8。** 第一次启动发现 HTTP 服务因 `max_open_sockets`
默认 7 超过 LWIP 上限而启动失败，已改为 4 并重新编译、烧录。复位后串口确认：

```
W (501) cfg: lcfg2 不存在：按全新配置启动（不复用旧固件 lcfg）
I (511) main: 【配置】WiFi=(未设置) Key=(未设置) ... 完整=否
I (1081) ble: 【蓝牙】正在广播，设备名 "kskbl zdjd"
W (1071) main: 【等待配置】配置不完整，AI 对话服务未启动
I (1101) web: HTTP 配置接口已启动：/api/state /api/save /api/logs
```

旧 `lcfg` 不再生效，需要重新配置 WiFi/Key；配置完整后 AI 才会启动。

## 5. 关键实现核对

- 广播名：`kskbl zdjd`（10 字符，含 1 个空格）
- Service/Write/Notify UUID 与验收要求逐字符一致
- Notify 使用 NimBLE 自动生成的 CCCD `0x2902`
- I2S：BCLK=57、LRC=56、DIN=38、SD=37（启动拉高）
- TTS：`format=pcm`，24kHz/16bit 单声道；边收边推 I2S，不缓存整段音频
- Key/Wi-Fi：只存 NVS（v2 命名空间 `lcfg2`），源码和 git 中无任何真实凭据
- 普通中文与 `#` 命令分流；命令结果走 Notify，所有步骤走中文串口日志
- 配置命令先入 4 深度队列，由独立 `ble_cmd` 任务处理，避免在 NimBLE host
  回调里做 NVS 提交 / Wi-Fi 重连导致连接卡顿
