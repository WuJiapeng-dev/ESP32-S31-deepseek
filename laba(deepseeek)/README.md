# kskbl zdjd —— 手机 BLE 发文字，MAX98357 喇叭念出来

ESP32-S31 CB V1.1（ESP32-S31-WROOM-3-N16R16V，16MB Flash / 16MB PSRAM）上的最小可用语音播报固件。

链路只有一条：

```
手机 BLE 写特征  →  ESP32-S31  →  DeepSeek TTS（HTTPS）  →  24kHz PCM  →  I2S  →  MAX98357  →  4Ω 3W 喇叭
```

不做配网页面、不做联网 AI 对话、不接麦克风、不做语音识别。

---


## 串口监视器：monitor.bat（最常用）

`monitor.bat` 就在本模块根目录，**双击就能看串口日志**：

- 默认 **COM8 / 115200**，内部 `chcp 65001`，中文不乱码；
- 换端口：`monitor.bat COM3`；
- 看启动日志：打开后按一下板子上的 **RST**；
- 退出：按 **Ctrl + C**；
- 它实际调用 `tools\serial_monitor.py`，不需要另装串口软件。


## 1. 为什么走方案 B（云端 TTS），而不是方案 A（SYN6288）

| | 方案 A：SYN6288 | 方案 B：MAX98357 + 云端 TTS（本工程） |
|---|---|---|
| 需要的额外硬件 | SYN6288 模块（用户手上没有） | 用户已有的 MAX98357 + 喇叭 |
| 文字变声音 | 芯片内部完成 | ESP32 调 HTTPS TTS 拿 PCM |
| 联网 | 不需要 | 需要 Wi-Fi + DeepSeek API Key |
| 音色 | 固定 | stella（女声）/ tide（男声）可切 |
| 接线 | UART 三根 + 音频线 | I2S 三根 + SD 使能 |

用户给的硬件是 **MAX98357**，没有 SYN6288，因此必须走 B。
Key **不写死**，第一次使用由手机 BLE 发命令写进 NVS，之后掉电不丢。

> 说明：MAX98357 只是纯数字功放，本身不会把文字变语音；文字→PCM 这一步在本工程里由
> DeepSeek 的 `POST https://api.deepseek.com/v1/tools/tts`（`format=pcm`）完成，
> 返回 24kHz / 16bit / 单声道有符号小端裸 PCM，直接推 I2S。

---

## 2. 接线表（逐字按此接，别接板载 ES8389 那套）

MAX98357 模块：

| MAX98357 引脚 | 接到 ESP32-S31 | 说明 |
|---|---|---|
| VIN | 5V（更响）或 3V3 | 5V 时功放输出功率更大；两种都试过再定 |
| GND | GND | **必须共地**，否则只有噪声或没声 |
| BCLK | GPIO57 | I2S 位时钟 |
| LRC / WS | GPIO56 | I2S 帧时钟 |
| DIN | GPIO38 | I2S 音频数据 |
| SD | GPIO37 | 固件启动时拉高使能；低电平会静音 |
| SPK+ / SPK− | 4Ω 3W 无源喇叭两端 | **不能把任何一端接 GND**（BTL 输出） |

只接功放和喇叭，不接麦克风、不接其它模块。

> 板载 ES8389 / NS4150B 那套音频电路不使用；本工程只用外接 MAX98357。

---

## 3. 编译

### 3.1 环境事实（本机实测）

- `IDF_PATH = D:\esp\v6.1\esp-idf`，ESP-IDF **v6.1.0**
- 工具链实际装在 `C:\Espressif\tools\...`（`riscv32-esp-elf 15.2.0`、`cmake 4.0.3`、`ninja 1.12.1`）
- Python 虚拟环境：`C:\Espressif\tools\python\v6.1\venv`
- 目标 `esp32s31` 是 preview 目标，所有 `idf.py` 命令必须带 `--preview`
- 本机 PowerShell 策略为 Restricted，所以只提供 `.bat`，没有 `.ps1`
- `esp-idf` 目录下的 `.git` 已不存在（配置阶段不会卡在 git describe）

### 3.2 一键编译

直接双击或在 cmd 里运行：

```bat
build.bat
```

`build.bat` 自己设置 `IDF_PATH / IDF_TOOLS_PATH / IDF_PYTHON_ENV_PATH / PATH`，
**不需要**先打开 ESP-IDF 终端。脚本内部等价于：

```bat
python %IDF_PATH%\tools\idf.py --preview build
```

产物：

```
build\kskbl_tts.bin          <- 应用固件
build\bootloader\bootloader.bin
build\partition_table\partition_table.bin
build\flash_args             <- 三个偏移量
```

> 构建必须在**有完整进程权限**的普通终端里跑。若在受限沙箱里运行，
> Python 的 asyncio / ninja 无法为子进程创建管道，会在 cmake 配置阶段卡住，
> 这不是工程代码问题。

---

## 4. 烧录与串口

板载 USB 转串口是 **CH343（VID 1A86 / PID 55D3）**，设备管理器里看实际 COM 号。
本机当前枚举到的是 **COM8**（以你机器为准）。

```bat
flash.bat            :: 默认 COM8
flash.bat COM3       :: 指定串口
```

脚本执行 `idf.py --preview -p COMx flash monitor`，串口 **115200**，退出监视按 `Ctrl + ]`。

串口日志全部中文，关键行形如：

```
【蓝牙】正在广播，设备名 "kskbl zdjd"
【蓝牙】已连接（conn_handle=0）
【收到】你好（6 字节）
【播放】你好
【完成】已播报 6 字节文本，音频 xxxxx 字节，耗时 xxx ms
```

---

## 5. 手机操作（BLE 调试助手 / nRF Connect）

### 5.1 第一次使用：先写 Wi-Fi 和 Key

上电后板子立刻广播，**不配置也能连上**，只是还不能播报。

1. 扫描并连接 `kskbl zdjd`（注意中间有一个空格）。
2. 找到 Service `6a400001-b5a3-f393-e0a9-e50e24dcca9e`。
3. 找到 Notify 特征 `6a400003-...`，点右边的“订阅/使能通知”（写 CCCD）。
4. 往 Write 特征 `6a400002-...` 写下面两条命令（**UTF-8 文本**）：

```
#wifi 你家路由器名称|路由器密码
#key sk-你的DeepSeekKey
```

也可以选音色：

```
#voice stella
#voice tide
```

命令返回：

- `WiFi已保存,连接中`
- `Key已保存`
- 串口会打印 `【网络】已连接 xxx，IP ...`

> Key 获取地址：<https://platform.deepseek.com/>。Key 只写进板子 NVS，不进源码、不进 git。

### 5.2 正常播报

在 Write 特征里直接写中文，例如：

```
你好
```

板子行为：

1. 串口打印 `【收到】你好（6 字节）`
2. 静默 300ms 后开始合成，打印 `【播放】你好`
3. 喇叭念出“你好”
4. Notify 回传 `已播报:你好`

换任意中文（“今天天气不错”“请把灯打开”）同样处理，**不是写死的固定语音**。

### 5.3 调试命令

| 命令 | 作用 |
|---|---|
| `#wifi 名称\|密码` | 保存 Wi-Fi 并立即重连 |
| `#key sk-xxx` | 保存 DeepSeek API Key |
| `#voice stella\|tide` | 切换女声/男声 |
| `#status` | Notify 回传 WiFi/Key/音色状态 |
| `#test` | 播放 1 秒 1kHz 测试音，**不联网**验证 I2S→功放→喇叭 |
| `#mic` | 录 1 秒麦克风并打印峰值/平均值，验证板载 ES8389 |
| `#talk` | 录 3 秒 → 云端 ASR → DeepSeek 对话 → TTS 念回答（手动模式） |
| `#auto on/off` | 开/关自动监听（默认开机自动开启） |
| `#ask 文字` | 跳过麦克风，直接文字问 DeepSeek 并念回答 |
| `#net` | 链路自检：DNS / TCP 443 明文探测，区分“被中间设备拦”还是“设备 TLS 问题” |
| `#erase` | 擦除 Wi-Fi/Key/音色配置 |
| `#help` | 命令提示 |

> 普通文本以 `#` 开头会被当成命令；正常中文句子不会。

### 5.4 不用手机：串口本机测试（调试用）

板子的 CH343 串口也能直接触发播报，用来把“手机 BLE”和“TTS/功放”分开排查：

1. 双击 `monitor.bat`（COM8 / 115200）看日志。
2. 用 `tools\serial_test.py` 或任意串口工具（UTF-8，加换行）发送：

```
#test           ← 1kHz 测试音，验证功放/喇叭
#say 你好       ← 走和手机完全相同的 TTS→I2S 播放链路
#say 今天天气不错
#status
#net            ← 板子到 api.deepseek.com 的链路自检
```

命令行方式：

```bat
python tools\serial_test.py COM8 "#say 你好"
```

> `#say` 只是本机调试入口，正常使用仍然是手机 BLE 写文字。

### 5.5 语音对话（板载麦克风）

板子上的 ES8389 + MEMS 麦克风已经接进固件，链路：

```
板载麦克风（16kHz/16bit 单声道）
  → 内存 WAV
  → DeepSeek ASR（/v1/tools/asr）
  → DeepSeek 对话（/chat/completions）
  → 现有 TTS + MAX98357 播报
```

用法（现在是自动的，不用按键）：

1. 板子上电，配置完整并连上 Wi-Fi 后自动进入监听，串口打印：

```
【自动】已开启：环境噪声=xxx 说话阈值=xxxx
```

2. **直接对着板子说一句**，说完停顿约 0.5 秒；
3. 板子自动判断“一句话说完了”，上传 ASR、生成回答、用喇叭念出来；
4. 它念的时候不监听，念完 1 秒后自动继续听下一句。

想暂停/恢复：

```
#auto off    暂停自动监听
#auto on     恢复自动监听
```

手动模式仍保留：

- `#talk`：手动录 3 秒再识别；
- `#ask 你好`：不录音，直接文字问 DeepSeek。

> 自动模式的灵敏度按开机时环境噪声自适应（阈值一般 800～1500）。
> 如果环境太吵、频繁误触发，发 `#auto off` 改用 `#talk`；
> 如果说话它没反应，靠近一点、声音大一点，先发 `#mic` 看峰值。

板载 ES8389 接线（来自板子资料 `04_bt_a2dp_sink/BSP`，本工程已按此接）：

| 信号 | GPIO | 说明 |
|---|---|---|
| I2S BCLK | 3 | ES8389_SCLK |
| I2S LRCK | 4 | ES8389_LRCK |
| ESP→codec | 5 | DSIN（本工程不用板载 DAC，可不接） |
| codec→ESP | 6 | SDOUT（麦克风数据） |
| I2C SDA | 0 | ES8389 控制 |
| I2C SCL | 1 | ES8389 控制 |
| PA_CTRL | 7 | 板载 NS4150B 使能（本工程不用板载功放） |

> 麦克风走 I2S1，MAX98357 走 I2S0，互不冲突。

### 5.6 长文字发不出去怎么办

不是 TTS 限制，而是**手机 BLE 单包被截成 20 字节**：默认 MTU=23，一次
Write 只能带 20 字节，部分 App 不会自动分包，后面的字节根本没发到板子。
串口表现是 `【收到】…（20 字节）` 且末尾是半个汉字，然后 HTTP 400
`invalid unicode code point`。

解决顺序：

1. 发送方式从 **Write No Response** 改成 **Write Default**（写请求，可走
   Long Write / Prepare Write）。
2. 换 **nRF Connect**，连接后它会请求 MTU=247，长文本自动分包。
3. 找 App 的 MTU 设置，手动设 247。
4. 固件已加固：末尾是半个 UTF-8 汉字时会多等 1.5 秒，仍不完整就回
   `【错误】文本被截断:请改WriteDefault或设MTU247`，不会再把半个字送去 TTS。

---

### 5.7 配置 v2、网页接口与关机指令

**配置初始化（v2）**

- 新 NVS 命名空间 **`lcfg2`**，不再读取旧固件的 `lcfg`，避免把旧配置带进新会话；
- 必填项：WiFi SSID、API Key、蓝牙名、模型名、接口地址、音色；
- 启动顺序：NVS → 读取并打印全部配置 → 音频/麦克风 → WiFi → 播放/串口/日志 → NimBLE → **配置完整才启动 AI 对话**；
- 配置不完整时串口打印“等待配置”，AI/VAD 不启动，不会拿半套配置去请求云端；
- 配置完成（网页保存或 BLE `#wifi` + `#key`）后自动启动 AI。

> 刷入这版后旧 `lcfg` 不再生效，原来的 WiFi/Key 需要重新填一次。

**网页接口（已实现）**

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/api/state` | 返回 ssid、bt_name、voice、provider、model、base_url、ready、ip、log_id |
| POST | `/api/save` | 保存 ssid / pass / bt_name / voice / provider / model / base_url / api_key |
| GET | `/api/logs?id=N` | 增量串口日志（带递增序号） |
| POST | `/api/test` | 播放“你好” |
| POST | `/api/chat` | `{"text":"..."}` 文字对话 |
| POST | `/api/reset` | 重启 |

所有响应带 CORS，支持 OPTIONS 预检。配套网站见仓库根的 `网站(deepseeek)/`。

**蓝牙名同步**

- `bt_name` 存 NVS；启动时用于 GAP 名称和广播包；
- 网页保存新名字后 `ble_svc_set_name()` 会停广播、改 name、重新广播；当前有手机连接时改为断开后生效。

**关机指令**

- 自动对话或 `#talk` 的 ASR 结果命中“关机”“退下”“关闭/退出/结束/停止 + 对话/助手/会话”时：
  - 立即停止本轮，不再请求对话模型；
  - `s_shutdown` 锁存，自动监听停止，`#auto on`、`#talk`、`#ask` 都拒绝；
  - 串口打印“AI 对话会话已关闭，进入等待复位重启状态”，Notify 回 `已关机，等待复位`；
  - 只有复位/重新上电才恢复。
- 也可用 `#shutdown` 命令手动触发，便于测试。

## 6. 代码结构

```
main/
  main.c        启动顺序：NVS → 完整配置 → I2S/麦克风 → Wi-Fi → 播放/串口/日志 → NimBLE → 配置完整才启动 AI
  ble_svc.c     BLE 广播/GATT/Notify + 配置命令；广播名来自 bt_name
  cfg_store.c   NVS 配置读写（v2 命名空间 lcfg2，不读旧 lcfg）
  log_ring.c    串口日志镜像，供 /api/logs 增量读取
  web_api.c     /api/state /api/save /api/logs /api/test /api/chat /api/reset + CORS
  wifi_sta.c    Wi-Fi STA 连接 + 断线 3 秒重连
  speak.c       文本累积、600ms 静默切句、UTF-8 完整性检查、调 TTS、推 I2S
  ds_tts.c      DeepSeek TTS HTTPS 客户端（边收边播，24kHz PCM）
  audio_out.c   I2S 标准模式 → MAX98357；SD=GPIO37 拉高；含 1kHz 测试音
  audio_out.h   引脚定义（BCLK 57 / LRC 56 / DIN 38 / SD 37）
  mic.c         ES8389 + MEMS 麦克风录音（I2S1 / I2C0）
  voice.c       麦克风 → ASR → DeepSeek 对话 → TTS 播报
  components/esp_codec_dev   ES8389 驱动（来自板子例程，已本地化）
```

关键参数：

| 项 | 值 |
|---|---|
| BLE 名 | `kskbl zdjd` |
| Service | `6a400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Write | `6a400002-b5a3-f393-e0a9-e50e24dcca9e`（WRITE / WRITE NO RSP） |
| Notify | `6a400003-b5a3-f393-e0a9-e50e24dcca9e`（NOTIFY + CCCD） |
| CCCD | `00002902-0000-1000-8000-00805f9b34fb` |
| I2S | 24kHz / 16bit / 立体声（单声道样本复制到左右） |
| 单次文本上限 | 1024 字节（约 340 汉字） |
| 分区 | app 4MB（默认 1.47MB 装不下 Wi-Fi+BLE+TLS） |

---

## 7. 故障排查（按验收反证表）

| 现象 | 先查什么 |
|---|---|
| 手机搜不到 `kskbl zdjd` | 串口有没有 `【蓝牙】正在广播`；是否烧错串口/没复位；手机蓝牙是否已开 |
| 能连上但找不到服务 | 确认连的是 `6a400001-...`；刷新 GATT 缓存；Android 关掉再开蓝牙 |
| 发文字没反应 | 是否订阅了 Notify；串口有没有 `【收到】`；文本是否被当成 `#` 命令 |
| 喇叭不响 | 先发 `#test`：响→TTS/网络问题；不响→查 MAX98357 四根线（57/56/38/37）、SD 是否拉高、VIN/GND、喇叭接 SPK+/− |
| 有“沙沙”声但没人声 | I2S 数据脚/时钟脚接错，或 BCLK/LRC 对调 |
| 念不出中文 | `#status` 看 Key；串口看 HTTP 状态码；401/403=Key 错，400=文本审核，503/504=服务忙 |
| 串口出现 `mbedtls_ssl_handshake returned -0x7200` | TLS 记录缓冲不足/中间设备干扰；本工程已把 4KB 调到 16KB 并关掉 Wi-Fi 省电，若复现先跑 `#net` |
| 播报卡顿/断音 | Wi-Fi 信号弱；TTS 是边收边播，网络抖动会直接反映到声音 |
| 编译报 CreateProcess/管道错误 | 用普通完整权限终端跑 `build.bat`，不要用受限沙箱 |
| 配置阶段卡住 | `esp-idf\.git` 已移除；再卡就确认 CMake 没有在 try_compile 等子进程 |

---

## 8. 当前验证边界（诚实说明）

- **软件**：工程可在 ESP-IDF v6.1.0 + `esp32s31` 下编译出 `.bin`（见 `firmware/`）。
- **本版构建/烧录**：v2 配置/网页接口/关机指令已编译通过并烧录到 **COM8**（1,894,432 字节，
  `Hash of data verified`）；复位日志确认 `lcfg2` 为空、AI 等待配置、HTTP 服务已启动。
  因为新配置为空，尚未配置 WiFi/Key，所以语音/网页真机联调还需先做首次配置。
- **上板（上一版）**：COM8 烧录成功；串口确认固件启动、Wi-Fi 自动连接、
  MAX98357 SD 拉高、BLE 广播 `kskbl zdjd`。
- **手机 BLE**：用户手机已成功连接并写入“你好”，串口打印 `【收到】你好`、
  `【播放】你好`（见 `docs/BUILD_REPORT.md`）。
- **TTS**：修复了板子侧 TLS 握手失败（`-0x7200`）后，串口本机测试
  `#say 你好` 返回 40320 字节 PCM，`#say 今天天气不错` 返回 72960 字节 PCM；
  `#test` 测试音正常走完 I2S。喇叭是否出声以实际听感为准。
- **语音对话**：`#talk` 录 3 秒 → ASR HTTP 200 返回文本 → DeepSeek 对话
  HTTP 200 → TTS 播报，全链路已上板跑通。自测时用喇叭念“你好”再让麦克风录，
  ASR 结果里确实出现了“你好”，说明板载麦可取到声音。
- **长文本**：手机 App 默认 MTU=23 且不会分包，一次只送到 20 字节；
  固件已做 UTF-8 截断保护，发送方式需改 WriteDefault 或换 nRF Connect/设 MTU=247。
- **Key**：仓库里没有任何真实 Key；板子 NVS 中如已有旧 Key 可直接复用，
  否则用 `#key` 写入。详见 [docs/BUILD_REPORT.md](docs/BUILD_REPORT.md)。

---

## 9. 本地仓库

本目录是独立 git 仓库，`build/` 等临时产物已忽略。
不推送任何远程；需要上传时由用户指定仓库后再操作。
