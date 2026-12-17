# 使用说明（配置 / 接口 / 排错）

> 更新：2026-12-17。完整细节以 `laba(deepseeek)/README.md` 与 `网站(deepseeek)/README.md` 为准，本文只做入口索引与安全提醒。

## 1. 首次配置（v2）

1. 烧录 `laba(deepseeek)/firmware/kskbl_tts.bin` 或按 `build.bat` / `flash.bat` 自行编译烧录。
2. 手机 BLE 连 `kskbl zdjd`，订阅 Notify `6a400003-...`，向 Write `6a400002-...` 写入：
   - `#wifi 你的WiFi名称|你的WiFi密码`
   - `#key sk-你的Key`
   - 可选 `#voice stella` / `#voice tide`、`#status`、`#erase`、`#shutdown`
3. 配置完整后 AI 对话（VAD）自动启动；配置不完整时串口打印“等待配置”，AI/HTTP 语音链路不启动。
4. 串口查看：`monitor.bat [COMx]`（默认 COM8/115200）。

## 2. 网页控制台

- 打开 `网站(deepseeek)/index.html`（或 `python -m http.server 8080` 后访问）；设备地址填 `http://板子IP`。
- 支持修改 WiFi、蓝牙名、模型、智能体、角色、音色、MCP 配置，并查看 `/api/logs`。
- 注意：模型/Qwen/MCP 配置目前只在网页保存与下发字段，固件端语音回答仍固定为 DeepSeek 接口，MCP 未在固件加载。

## 3. 固件 HTTP 接口

| 方法 | 路径 | 用途 |
|---|---|---|
| GET | `/api/state` | 返回 ssid、bt_name、voice、provider、model、base_url、ready、ip、log_id 等（不回传 Key） |
| POST | `/api/save` | 保存 ssid/pass/bt_name/voice/provider/model/base_url/api_key（api_key 为空不覆盖） |
| GET | `/api/logs?id=N` | 增量拉取串口日志 |
| POST | `/api/test` | 播放“你好” |
| POST | `/api/chat` | `{"text":"..."}` 文字问答 |
| POST | `/api/reset` | 重启设备 |

接口带 CORS 且无鉴权，仅建议在可信局域网使用（见 `docs/SECURITY_AND_PRIVACY.md`）。

## 4. 常见问题排查

- **喇叭不响**：先 `#test`（不联网）排除功放/接线；再查 `#status`、Key、网络。
- **TLS 失败 `-0x7200`**：历史问题已通过 TLS 缓冲 4KB→16KB、关闭 DS 外设、关闭 WiFi 省电修复；复现先跑 `#net`。
- **长文本 400 / 截断**：BLE 默认 MTU=23 只送 20 字节；改用 Write Default、nRF Connect 或 MTU=247。
- **刷 v2 后配置全空**：正常，`lcfg2` 不复用旧 `lcfg`，重新写 WiFi 与 Key。
- **编译在 cmake 阶段卡住或 CreateProcess 报错**：使用完整权限终端，不要在受限沙箱里跑 `idf.py`。

## 5. 本次参考的验证记录

- `laba(deepseeek)/docs/BUILD_REPORT.md`：构建、烧录、BLE、TTS、麦克风对话、自动 VAD、v2 配置/接口/关机指令记录。
- `网站(deepseeek)/README.md` §9：桌面/移动端渲染与 mock 设备验证。
