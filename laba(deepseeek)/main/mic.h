/*
 * mic.h - 板载 ES8389 + MEMS 麦克风录音
 *
 * 板子资料（04_bt_a2dp_sink/components/BSP）给出的引脚：
 *   I2S0: BCK=GPIO3 WS=GPIO4 DSIN=GPIO5 SDOUT=GPIO6（无 MCLK，codec 从模式）
 *   I2C0: SDA=GPIO0 SCL=GPIO1，ES8389 地址 0x20
 *   PA_CTRL=GPIO7（本工程不用板载 NS4150B，外部走 MAX98357）
 *
 * 本工程把 ES8389 挂在 I2S1（只收），I2S0 留给 MAX98357 放音，互不冲突。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t mic_init(void);

/* 录 mono 16bit PCM，samples 为采样点数（例如 16000 = 1 秒 @16k） */
esp_err_t mic_record(int16_t *pcm, size_t samples);

bool mic_ready(void);
