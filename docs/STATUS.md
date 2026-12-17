# 实现状态、架构与验收边界

> 更新：2026-12-17。依据仓库当前 `README.md`、`laba(deepseeek)/README.md`、`laba(deepseeek)/docs/BUILD_REPORT.md`、`网站(deepseeek)/README.md` 与提交记录整理。本次只改文档，**未移动文件、未改源码/脚本/固件**。

## 1. 仓库定位

两个模块：
1. `laba(deepseeek)/`：ESP32-S31 CB V1.1 上的 BLE / 板载麦克风 → DeepSeek ASR/对话/TTS → MAX98357 喇叭语音固件；
2. `网站(deepseeek)/`：纯静态单文件控制台（设备、连接、模型、智能体、角色、音色、MCP、日志）。

## 2. 硬件组成

| 部件 | 型号/引脚 |
|---|---|
| 主控/开发板 | 慧勤智远 ESP32-S31 CB V1.1（ESP32-S31-WROOM-3-N16R16V，16MB Flash / 16MB PSRAM） |
| 板载麦克风 | ES8389，I2S1：BCLK=GPIO3、LRCK=GPIO4、SDOUT=GPIO6；I2C0：SDA=GPIO0、SCL=GPIO1（7bit 地址 0x10）；PA_CTRL=GPIO7 |
| 外接功放/喇叭 | MAX98357：BCLK=GPIO57、LRC=GPIO56、DIN=GPIO38、SD=GPIO37（启动拉高使能）；4Ω 喇叭接 SPK+/SPK−（BTL，不可接 GND） |
| 串口 | 板载 CH343（VID 1A86/PID 55D3），默认 115200；日志在 USB CDC / 串口，见模块 README |
| 工具链 | ESP-IDF v6.1.0，目标 `esp32s31`（preview，`idf.py` 带 `--preview`）；分区 app 4MB |

## 3. 功能三态

### 已实现（有构建/烧录/实测记录）

| 功能 | 证据 |
|---|---|
| 手机 BLE 写文字 → DeepSeek TTS → 24kHz PCM → I2S → MAX98357 | 提交 `302db4d` 起；`BUILD_REPORT.md`：`#say 你好` 返回 40320 字节 PCM、`#say 今天天气不错` 返回 72960 字节；`#test` 1kHz 测试音完成；用户手机曾成功写入“你好” |
| WiFi/API Key/音色/蓝牙名/模型等配置存 NVS（v2 命名空间 `lcfg2`） | `cfg_store.c`；BLE 命令 `#wifi`、`#key`、`#voice`、`#status`、`#erase` 等（详见 `laba(deepseeek)/README.md` §5） |
| 串口调试命令 `#say/#test/#mic/#talk/#ask/#auto/#net/#shutdown` 等 | `serial_cmd.c`、`laba(deepseeek)/README.md` §5.3–5.4 |
| 板载 ES8389 录音 → ASR → DeepSeek 对话 → TTS 播报（手动 `#talk`） | `BUILD_REPORT.md` §4.4 上板日志 |
| 自动 VAD 对话（默认开机开启，播报时暂停监听） | `BUILD_REPORT.md` §4.5；提交 `d6ee69a`；开机阈值自适应日志 |
| v2 网页配置接口 `/api/state`、`/api/save`、`/api/logs`、`/api/test`、`/api/chat`、`/api/reset` + CORS；`/api/save` 空 Key 不覆盖旧 Key；蓝牙名保存后重启广播 | `web_api.c`、`ble_svc.c`；提交 `8a335a3`、`d5d8c30`、`b577378` |
| 关机指令（ASR 命中“关机/退下/关闭对话…”或 `#shutdown`，锁存到复位） | `voice.c`；`BUILD_REPORT.md` §4.6 |
| 固件 v2 构建并烧录到 COM8（1,894,432 字节，`Hash of data verified`） | `BUILD_REPORT.md` §4.6；`firmware/kskbl_tts.bin` |
| 网站控制台：设备管理、连接/模型/智能体/角色/音色/日志页、localStorage 按设备隔离 | `网站(deepseeek)/index.html`、README §9（mock 设备验证） |

### 部分实现（缺哪一步）

| 项 | 现状 | 缺口 |
|---|---|---|
| v2 配置/网页/语音真机联调 | v2 固件已烧录，启动日志确认 `lcfg2` 为空、HTTP 服务已启动 | 因新配置为空，**尚未完成配置 WiFi/Key 后的网页同步与语音真机联调** |
| 网站“模型”页切换 Qwen/自定义模型 | 网页保存/下发 `provider/model/base_url/api_key`，固件 `/api/state` 可读回 | 固件语音对话与 TTS 仍固定走 DeepSeek；未把 `chat_ask()` 改成使用 `base_url/model`，也未拆分对话 Key 与 TTS Key |
| 网站 MCP 配置 | 网页可增删改、启停并保存在本地 | 固件未实现 MCP 加载，仅保存本地 |
| 网站日志页真机拉取 | 页面按 `/api/logs?id=N` 1.2s 增量拉取；mock 验证通过 | 未在配置完成后的真机验证 |
| `firmware/kskbl_tts.bin` 与源码对应性 | 已入库 1.89MB 固件 | 需按提交信息“最终固件 1,894,432 字节 / SHA256”核对；重新构建后以新产物为准 |

### 计划中 / 待验证

- Qwen/自定义模型接入固件、独立对话/TTS Key。
- MCP 在固件端加载与执行。
- BLE 长文本 MTU 限制：固件已做 UTF-8 截断保护，但手机端仍需 Write Default 或 MTU=247（见模块 README §5.6）。

## 4. 软件架构与目录说明（0 移动）

| 分类 | 现有路径 |
|---|---|
| firmware | `laba(deepseeek)/{CMakeLists.txt, main/, components/esp_codec_dev/, sdkconfig.defaults, partitions.csv, build.bat, flash.bat, monitor.bat, firmware/kskbl_tts.bin}` |
| docs | 根 `README.md`、`laba(deepseeek)/README.md`、`laba(deepseeek)/docs/BUILD_REPORT.md`、`网站(deepseeek)/README.md`、`docs/` |
| web / website | `网站(deepseeek)/index.html`（另：固件内 `web_api.c` 提供 `/api/*`） |
| tools | `laba(deepseeek)/tools/{tts_probe.py, serial_test.py, serial_monitor.py, ble_test.py, install_bleak.py, voice_loop_test.py}` |
| 配置生成物 | `laba(deepseeek)/sdkconfig`（机器生成，已入库；建议后续只保留 `sdkconfig.defaults`，本次不删） |

固件主链路：`main.c` → NVS 配置 → I2S/ES8389 → WiFi STA → 播放/串口/log_ring → NimBLE 广播 → 配置完整才启动 AI 对话（VAD/voice）与 HTTP 配置接口。

## 5. 环境、构建、烧录

- 依赖：ESP-IDF v6.1.0（preview `esp32s31`）；`components/esp_codec_dev` 已本地化；无需额外拉取组件。
- 构建/烧录：`laba(deepseeek)/build.bat`、`flash.bat`（默认 COM8，可传 COM 口）；命令中 IDF、工具链路径按本机修改，文档中已改为占位符。
- 首次配置（v2 新命名空间 `lcfg2`，旧 `lcfg` 不继承）：手机 BLE 连 `kskbl zdjd` 写 `#wifi 名称|密码`、`#key sk-xxx`，或网页 `POST /api/save` 保存后生效。
- 串口监视：`laba(deepseeek)/monitor.bat [COMx]` 或 `tools/serial_monitor.py`；网页日志走 `/api/logs?id=N`。

## 6. 配置项速查

| 配置 | 存储 | 入口 |
|---|---|---|
| WiFi SSID/密码 | NVS `lcfg2` | `#wifi 名称\|密码`、`/api/save`、网页“连接”页 |
| DeepSeek API Key | NVS `lcfg2` | `#key sk-...`、`/api/save`、网页“引擎/模型”页 |
| 音色 | NVS `lcfg2` | `#voice stella\|tide`、`/api/save` |
| 蓝牙广播名 | NVS `lcfg2` | `/api/save`（保存后停广播→改名→重广播） |
| 模型/provider/base_url | NVS `lcfg2` | `/api/save`（注意：固件对话仍按 DeepSeek 固定接口实现） |
| TTS 参数 | 固定 | 24kHz/16bit/单声道 PCM，单次文本上限 1024 字节 |

## 7. 已知问题与限制

1. 网站可切换模型/Qwen 与 MCP，但固件只有 DeepSeek 对话 + DeepSeek TTS 链路；不要按网页选项误以为已支持。
2. 刷入 v2 后旧 `lcfg` 配置不继承，需要重新填 WiFi 与 Key。
3. 手机 BLE 默认 MTU=23 时长文本会被截成 20 字节，需 Write Default / nRF Connect / MTU=247。
4. `laba(deepseeek)/README.md` 末尾“本目录是独立 git 仓库…不推送任何远程”是早期单模块时期的说明，已过时（现已并入本仓库）。
5. 根 README 模块表中 `laba(deepseeek)` 原为空链接，已修正指向 `laba(deepseeek)/README.md`。
6. HTTP 配置接口带 `Access-Control-Allow-Origin: *` 且无鉴权，设备在同一局域网时可被任意网页/主机调用；详见 `docs/SECURITY_AND_PRIVACY.md`。
7. `sdkconfig` 被提交进仓库（118KB）；抽查可见部分未发现密码/密钥/本地路径，但属生成文件，后续可考虑仅保留 `sdkconfig.defaults`（删除需所有者确认）。
8. 仓库未声明 LICENSE；第三方 `esp_codec_dev` 遵循其目录内 LICENSE（Apache-2.0）。

## 8. 本次验证

- 仅改 Markdown，不涉及编译；固件构建/烧录证据引用自 `laba(deepseeek)/docs/BUILD_REPORT.md`。
- 已检查 README 相对链接与路径占位符；硬件验收（v2 重新配置后的端到端语音/网页联调）未执行。

## 9. 移动对照表与回滚

- 移动对照表：无（目录名带括号，所有路径保持原样）。
- 回滚：`git revert <提交号>`；不改写历史。
