# ESP32-S31-deepseek

> **文档更新（2026-12-17）**：三态功能表、架构与目录映射见 [docs/STATUS.md](docs/STATUS.md)；配置/接口/排错见 [docs/USAGE.md](docs/USAGE.md)；安全与本地路径处理见 [docs/SECURITY_AND_PRIVACY.md](docs/SECURITY_AND_PRIVACY.md)。本次只改文档，未移动文件，未改源码与固件。


ESP32-S31 语音交互固件与工具仓库。当前有两个模块：

1. **`laba(deepseeek)`**：手机 BLE / 板载麦克风 → DeepSeek ASR/对话/TTS → MAX98357 喇叭的固件；
2. **`网站(deepseeek)`**：纯静态单文件控制台，负责换模型、智能体、角色、音色、MCP、设备接入、日志与 WiFi/蓝牙名配置。

## 模块

| 模块文件夹 | 说明 |
|---|---|
| [`laba(deepseeek)`](<laba(deepseeek)/README.md>) | ESP32-S31 CB V1.1 语音播报 + 自动语音对话固件、接线、构建脚本、串口工具 |
| [`网站(deepseeek)`](<网站(deepseeek)/README.md>) | 单文件语音控制台：换模型 / 智能体 / 角色 / 音色 / MCP / 新板接入 / 日志 / WiFi 与蓝牙名 |

固件模块是独立的 ESP-IDF 工程；网站模块是零依赖静态页面，双击 `网站(deepseeek)/index.html` 即可打开。入口都看各自文件夹里的 `README.md`。

## 网站控制台

`网站(deepseeek)/index.html` 是纯静态单文件页面：

- 设备 / 连接 / 模型 / 智能体 / 角色 / 音色 / MCP / 日志 八个标签；
- 新开发板支持手动添加或 `?dev=地址&name=名称` 分享链接自动登记，配置按设备隔离；
- 日志窗口通过设备 `GET /api/logs?id=N` 增量拉取，手机和电脑都能用；
- 连接页可改 WiFi 名称与蓝牙广播名，通过 `POST /api/save` 同步（固件接口约定见网站 README）。

## 串口监视器：monitor.bat

常用的一键串口日志工具在模块根部：

```
laba(deepseeek)/monitor.bat
```

- **双击就能看串口日志**，默认 **COM8 / 115200**，`chcp 65001` 中文不乱码；
- 换端口：`monitor.bat COM3`；
- 看启动日志时，按一下板子上的 **RST**；
- 退出：按 **Ctrl + C**；
- 实际调用 `laba(deepseeek)/tools/serial_monitor.py`。

## 以后怎么加新模块

在仓库根目录下新建一个与模块同名的文件夹（例如 `next-module/`），把该模块的完整工程放进去，并在根 README 的“模块”表里加一行，写清模块名、入口 README 和用途。根目录只保留本 README 和模块文件夹，不把源码堆在根上。

## 许可

各模块内自带说明；第三方组件（如 `esp_codec_dev`）遵循其目录内 LICENSE。
