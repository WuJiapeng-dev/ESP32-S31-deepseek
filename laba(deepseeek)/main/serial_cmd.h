/*
 * serial_cmd.h - UART0 串口本机测试命令
 *
 * 板子的 CH343 接在 UART0（日志也从这里出）。为了不依赖手机就能验证
 * TTS/I2S/功放链路，这里额外开一个只读的串口命令入口：
 *
 *   #test            播放 1 秒 1kHz 测试音
 *   #say 你好        直接合成并播报（等同手机发“你好”）
 *   #status          打印 Wi-Fi/Key 状态
 *   其它以 # 开头    交给和 BLE 相同的配置命令处理
 *   普通文字          直接当播报文本
 *
 * 日志仍然照常从 UART0 输出，两者互不影响（只读 RX，不占用 TX）。
 */
#pragma once

#include "esp_err.h"

esp_err_t serial_cmd_init(void);
