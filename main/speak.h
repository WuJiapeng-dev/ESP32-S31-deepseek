/*
 * speak.h - 文本累积 + 云端 TTS 播放调度
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "cfg_store.h"

esp_err_t speak_init(void);

/* BLE 写特征收到的原始字节（可能是一句话的一部分），累积后由播放任务取走 */
void speak_feed(const uint8_t *data, size_t len);

/* 配置变化后重新从 NVS 载入 */
void speak_reload_cfg(void);

/* 当前是否正在合成/播放 */
bool speak_busy(void);

/* 同步播报一句：等 TTS、等 I2S 播完才返回（自动对话循环用） */
void speak_say_blocking(const char *text);
