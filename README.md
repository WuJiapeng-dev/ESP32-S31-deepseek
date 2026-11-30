# ESP32-S31-deepseek

ESP32-S31 语音交互固件与工具仓库。当前只有一个模块：**手机 BLE / 板载麦克风 → DeepSeek ASR/对话/TTS → MAX98357 喇叭**。

## 模块

| 模块文件夹 | 说明 |
|---|---|
| [`laba(deepseeek)`](<laba(deepseeek)/README.md>) | ESP32-S31 CB V1.1 语音播报 + 自动语音对话固件、接线、构建脚本、串口工具 |

每个模块都是独立的 ESP-IDF 工程，入口看各自文件夹里的 `README.md`。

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
