# kskbl 语音控制台（网站模块）

一个参考小智 AI 控制台思路做的**纯静态单文件控制台**：零外部依赖、双击 `index.html` 就能打开，也可以直接嵌进固件或放到任意静态服务器。

它负责“设备连上之后”的配置与使用：换模型、管理智能体/角色/音色/MCP、接入新开发板、看设备日志、改 WiFi 与蓝牙广播名并尝试同步到设备。

> 本目录是仓库里的一个独立模块。仓库根目录另有 `laba(deepseeek)/` 固件模块。

---

## 1. 快速打开

直接双击：

```
网站(deepseeek)/index.html
```

要求：Chrome / Edge / Safari 等现代浏览器。配置全部保存在 **localStorage**，不需要后端、不需要登录、不上传任何数据。

也可以在目录里起一个本地静态服务器（推荐，origin 更稳定）：

```bat
python -m http.server 8080
```

然后打开 `http://127.0.0.1:8080/index.html`。

---

## 2. 功能一览

页面按标签分区，手机和电脑使用同一套功能：

| 标签 | 能做什么 |
|---|---|
| **设备** | 添加 / 切换 / 重命名 / 删除开发板；生成 `?dev=地址&name=名称` 分享链接；自动登记分享链接里的设备 |
| **连接** | 测试设备、读取 `/api/state`；修改 WiFi SSID / 密码 / 蓝牙广播名；保存并同步到当前设备 |
| **模型** | DeepSeek、通义千问 Qwen、自定义 OpenAI 兼容接口；模型名、Base URL、API Key、温度；保存后顶部显示当前模型 |
| **智能体** | 新增 / 编辑 / 删除；切换当前智能体；每个智能体独立角色提示词和音色 |
| **角色** | 编辑当前智能体 System Prompt，支持恢复默认 |
| **音色** | 中文音色选择、语速/音调、浏览器本地试听；按智能体保存 |
| **MCP** | 添加 / 编辑 / 删除 MCP 服务，SSE / HTTP / stdio；启停即时保存 |
| **日志** | 通过 `GET /api/logs?id=N` 每 1.2 秒增量拉取；暂停/继续、清空、复制、自动滚动；显示端口/波特率 |

### 设备隔离

所有配置按设备 ID 分开存：

- `kskbl.console.devices.v1`：设备列表
- `kskbl.console.current.v1`：当前设备 ID
- `kskbl.console.device.<设备ID>.v1`：该设备的模型、智能体、角色、音色、MCP、WiFi/蓝牙名、端口/波特率

换设备只影响当前设备；不同型号的开发板可以并列添加、互不干扰。

### 添加新开发板

1. 设备页 → “添加开发板” → 填名称、地址（如 `http://192.168.1.50`）。
2. 或直接打开分享链接：

```
index.html?dev=http://192.168.1.50&name=客厅音箱
```

打开即自动登记并切到该设备。之后所有配置和日志都作用于它。

### 手机 / 电脑适配

- 桌面：左侧导航 + 内容区。
- 手机（≤900px）：导航变成顶部两行标签，8 个标签全部可见，不需要横向拖动；表单、卡片、日志窗口单列铺满；按钮最小 44px。
- 已用 Edge 无头浏览器在 1440px、500px 宽度截图核对；页面 `scrollWidth` 未超过视口，没有整页横向溢出。

---

## 3. 串口监视

### 网页日志

“日志”标签页通过设备 HTTP 接口增量拉取：

```
GET /api/logs?id=<上一次的序号>
```

- 每 1.2 秒一次；自动滚到底部；
- 暂停/继续、清空显示、复制全部、自动滚动开关；
- 显示端口与波特率（默认 COM8 / 115200，可改并随设备保存）；
- 设备没实现 `/api/logs` 时，状态行和日志区会明确显示失败原因。

### 电脑串口（monitor.bat）

网页不能直接读 CH343 串口；要直接看电脑串口，用固件模块根目录的：

```
laba(deepseeek)/monitor.bat
```

- **双击就能看串口日志**，默认 **COM8 / 115200**，内部 `chcp 65001` 中文不乱码；
- 换端口：`monitor.bat COM3`；
- 看启动日志按板子 **RST**；
- 退出按 **Ctrl+C**；
- 实际调用 `laba(deepseeek)/tools/serial_monitor.py`。

---

## 4. 与设备通信的接口约定

网站只调用下列接口，全部是 JSON；设备不在线时只影响“同步/日志”，本地配置仍可编辑保存。

| 方法 | 路径 | 请求 | 期望响应 |
|---|---|---|---|
| GET | `/api/state` | — | `{ "ssid": "...", "bt_name": "...", "port": "COM8", "baud": 115200 }` |
| POST | `/api/save` | `{ "ssid": "...", "pass": "...", "bt_name": "..." }`，可选 `model`、`mcp` | `200 { "ok": true }` |
| GET | `/api/logs?id=N` | — | `{ "id": 新序号, "lines": ["...", "..."] }`（也兼容 `logs`/`data`/纯文本） |
| POST | `/api/test` | `{ "text": "你好" }` | `200 { "ok": true }` |
| POST | `/api/chat` | `{ "text": "..." }` | `200 { "text": "回答" }` |
| POST | `/api/reset` | — | `200 { "ok": true }` |

### 跨域（CORS）

网页可能通过 `file://` 或另一个端口打开，设备必须返回：

```
Access-Control-Allow-Origin: *
Access-Control-Allow-Methods: GET, POST, OPTIONS
Access-Control-Allow-Headers: Content-Type
```

并处理 `OPTIONS` 预检，否则浏览器会拦截。

### HTTPS 混合内容

如果网页是 `https://`，设备是 `http://192.168.x.x`，浏览器会按混合内容策略拦截请求——这是浏览器规则，网站不绕过。请用设备自己提供的页面，或在电脑上以本地 `http://` 方式打开本页面。

---

## 5. 蓝牙名 / WiFi 名同步

“连接”页：

1. 填设备地址，点“测试连接 / 读取状态”，从 `/api/state` 读回当前 SSID 与 `bt_name`；
2. 修改 WiFi 名称、密码（可留空表示不改）、蓝牙广播名；
3. 点“保存并同步到设备”：
   - 先写本机 localStorage；
   - 界面提示“已保存，正在同步到设备…”；
   - `POST /api/save` 成功 → “同步成功”；失败 → 明确失败原因，并写入日志页。

蓝牙名默认 `kskbl zdjd`（含一个空格，逐字符保留）。WiFi 建议使用 **2.4G**。

### 当前固件的实际情况（重要，不要误解）

本仓库的 `laba(deepseeek)/` 固件是 **BLE + 本地语音 + DeepSeek ASR/TTS**，**目前没有 HTTP 服务器**，也没有 `bt_name` 这个 NVS 字段。因此：

- 本网站的界面、localStorage、设备管理、模型/智能体/角色/音色/MCP、日志窗口全部可用；
- 但“同步到真机”需要固件补上第 4 节的 HTTP 接口；
- 未补之前，连接真机点保存会显示“同步失败：Failed to fetch”，这是真实结果，不是假成功。

### 固件侧最小改动交接

1. **配置**：`cfg_store` 增加 `bt_name`（默认 `kskbl zdjd`），与 `ssid`/`pass` 一起存 NVS；`/api/state` 读回。
2. **蓝牙名生效**：BLE 初始化时用 `bt_name` 调 `ble_svc_gap_device_name_set()`，广播包里的 complete name 也用它；修改后需要停广播→改 name→重新广播（NimBLE 运行中改设备名不一定立即生效）。
3. **HTTP 服务**：`esp_http_server` 注册 `/api/state`、`/api/save`、`/api/logs`、`/api/test`、`/api/chat`、`/api/reset`；`/api/save` 写 NVS，WiFi 配置变更后重连。
4. **日志环**：把串口日志同时写入内存环形缓冲（带递增序号），`/api/logs?id=N` 返回 N 之后的新行；注意 4KB 左右分块和 CORS。
5. **CORS**：所有响应加 `Access-Control-Allow-Origin: *`，处理 OPTIONS。

在未改固件前，网页日志也可用 `monitor.bat` 直连串口替代。

---

## 6. 模型 / 智能体 / 音色 / MCP 说明

- **模型**：配置保存在本机；网站不代理请求，不消耗额度。API Key 只存 localStorage，注意公共电脑不要保存。
- **智能体**：每个智能体有名称、Emoji、角色提示词、音色；同一时间只有一个“当前智能体”。
- **音色试听**：用浏览器 `speechSynthesis`，不需要联网/额度；不同系统可用音色不同。设备实际发声仍由固件 TTS 决定。
- **MCP**：网站只保存/下发配置；设备端如何加载 MCP 由固件决定。当前固件未实现时仅保存本地。

---

## 7. 目录内容

```
网站(deepseeek)/
  index.html     单文件控制台（HTML+CSS+JS，零依赖）
  README.md      本文件
```

没有构建步骤、没有 npm、没有外部 CDN。

---

## 8. 参考与假设

- 参考对象 `https://xiaozhi.me/console/agents` 是登录后的单页应用；本环境只能取到页面标题，无法读取已登录 DOM，也**没有修改用户在其中的任何配置**。
- `https://github.com/78/xiaozhi-esp32` 本次网络拉取失败；按任务功能清单和公开控制台概念实现。
- 因此 UI 为独立设计（浅色 + 青绿主色，左侧导航/移动端顶部标签），不是对小智页面的像素级复刻。
- 设备接口按任务给出的 `/api/state`、`/api/save`、`/api/logs` 等约定实现；未写死的部分（如 MCP 下发字段）在界面和本文档中注明。

---

## 9. 已验证项

- 单文件 HTML 可直接打开，中文正常，无外部依赖。
- 1440px / 500px 宽度渲染：桌面侧栏、手机顶部标签换行、表单/卡片/日志单列均正常；页面无整页横向溢出。
- 本地 mock 设备（`/api/state`、`/api/save`、`/api/logs`）实测：
  - 保存 SSID `TestWiFi`、蓝牙名 `kskbl test name` → 返回成功；
  - 重新读取 `/api/state` 得到新值；
  - 日志页增量拉到 5 行，id 递增；
  - localStorage 三组键按设备隔离。
- 真机同步未验证：当前 `laba(deepseeek)` 固件无 HTTP 接口（见第 5 节）。
