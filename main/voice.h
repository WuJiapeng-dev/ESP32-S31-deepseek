/*
 * voice.h - 语音对话：麦克风 -> ASR -> DeepSeek 对话 -> TTS 播报
 */
#pragma once

#include "esp_err.h"

esp_err_t voice_init(void);

/* 录 N 秒 -> 识别 -> 对话 -> 播报（在独立任务里跑，不阻塞 BLE/串口） */
esp_err_t voice_start_talk(int seconds);

/* 只测文字对话：DeepSeek chat -> TTS 播报 */
esp_err_t voice_ask(const char *text);
