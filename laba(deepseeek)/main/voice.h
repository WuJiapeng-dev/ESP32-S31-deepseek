/*
 * voice.h - 语音对话：麦克风 -> ASR -> DeepSeek 对话 -> TTS 播报
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t voice_init(void);

/* 录 N 秒 -> 识别 -> 对话 -> 播报（在独立任务里跑，不阻塞 BLE/串口） */
esp_err_t voice_start_talk(int seconds);

/* 只测文字对话：DeepSeek chat -> TTS 播报 */
esp_err_t voice_ask(const char *text);

/* 自动对话：上电后持续监听，检测到一句话就识别、回答、播报 */
void voice_auto_start(void);
void voice_auto_set(bool on);
bool voice_auto_get(void);

/* “关机”指令：关闭 AI 会话并锁存，直到复位重启 */
void voice_shutdown(const char *reason);
bool voice_is_shutdown(void);
