# 安全与隐私说明

> 更新：2026-12-17。范围：默认分支当前文档与配置抽查；未做历史提交逐字节扫描。

## 1. 已确认的风险

| 等级 | 位置 | 问题 | 建议 |
|---|---|---|---|
| 高 | `laba(deepseeek)/main/web_api.c` | HTTP 配置接口无鉴权且带 `Access-Control-Allow-Origin: *`；`/api/save` 可改 SSID/Key/模型地址，`/api/chat` 可消耗已存 Key | 仅在内网可信环境使用；后续可加配网令牌、限制 Origin、或改为仅在配网模式开启 |
| 中 | `laba(deepseeek)/main/cfg_store.c` | WiFi 密码、API Key 明文存 NVS | 设备丢失时及时吊销 Key；不要泄露设备 flash 镜像 |
| 中 | `网站(deepseeek)/index.html` | 网站把 API Key 等配置存在浏览器 `localStorage`（按设备隔离） | 公共电脑不要保存；用完清除站点数据 |
| 低 | 历史文档 | `laba(deepseeek)/README.md`、`docs/BUILD_REPORT.md` 含本地绝对路径、局域网 IP、本地仓库路径 | 本次已占位化 Markdown 中的路径与局域网 IP |
| 低 | 仓库根 | `firmware/kskbl_tts.bin` 为可烧录二进制 | 发布前确认对应源码版本；不含用户配置（配置在板端 NVS） |

## 2. 密钥与凭据检查

- 抽查源码、README、`BUILD_REPORT.md`、`sdkconfig`（可见部分）：**未发现真实 API Key、WiFi 密码或令牌**；Key 只由用户运行期通过 BLE/网页写入 NVS。
- 网站/固件接口 `/api/state` 只返回 `has_key` 布尔值，不回传 Key 本身。
- 请勿在 Issue、README、提交记录中粘贴真实 `sk-...` Key；如历史提交曾写入，请在平台吊销并轮换。

## 3. 本地路径与隐私处理

本次已将下列 Markdown 中的本机路径、Windows 用户名路径、局域网 IP 替换为占位符：

- `laba(deepseeek)/README.md`
- `laba(deepseeek)/docs/BUILD_REPORT.md`
- 其他命中相同模式的 Markdown

占位符含义：`<ESP-IDF 根目录>`、`<ESP-IDF 工具目录>`、`<用户目录>`、`<本地工程目录>`、`<设备局域网IP>`。构建/烧录前请替换为自己的路径与串口。

## 4. 本次未做

- 未清理 `sdkconfig` 入库状态（需所有者确认）。
- 未对历史提交做密钥扫描/历史重写。
- 未修改任何固件鉴权逻辑（会改变运行行为，需单独排期并做编译、烧录验证）。
