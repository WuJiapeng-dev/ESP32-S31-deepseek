/*
 * cfg_store.h - 运行期配置（Wi-Fi + DeepSeek TTS Key），存 NVS
 *
 * 设计要求：Key 和 Wi-Fi 口令都不写死在源码里，全部由手机 BLE 发命令写入，
 * 掉电保存在 NVS。这样固件可以随便分发，凭据不会进 git。
 *
 * NVS 命名空间与字段名沿用同一块板子之前的工程（"lcfg"/ssid/pass/apikey/voice），
 * 如果板子里还留着上一版固件写过的配置，这一版上电后可以直接复用。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#define CFG_SSID_MAX    33      /* 802.11 SSID 最长 32 字节 */
#define CFG_PASS_MAX    65      /* WPA2 口令最长 64 字节 */
#define CFG_KEY_MAX     160     /* DeepSeek API Key 通常 40~60 字符 */
#define CFG_VOICE_MAX   16

#define CFG_VOICE_STELLA    "stella"    /* 女声（默认） */
#define CFG_VOICE_TIDE      "tide"      /* 男声 */
#define CFG_VOICE_DEFAULT   CFG_VOICE_STELLA

typedef struct {
    char wifi_ssid[CFG_SSID_MAX];
    char wifi_pass[CFG_PASS_MAX];
    char api_key[CFG_KEY_MAX];
    char voice[CFG_VOICE_MAX];
} app_cfg_t;

/* 全部清零并把 voice 置默认值 */
void cfg_set_defaults(app_cfg_t *c);

/* 从 NVS 读；命名空间不存在返回 ESP_ERR_NVS_NOT_FOUND，其余字段填默认值 */
esp_err_t cfg_load(app_cfg_t *c);

/* 全量写入并提交 */
esp_err_t cfg_save(const app_cfg_t *c);

/* Wi-Fi SSID + API Key 都有才算配置完整 */
bool cfg_ready(const app_cfg_t *c);

/* voice 只能是 stella / tide */
bool cfg_voice_valid(const char *voice);

/* 擦掉本工程的全部配置 */
esp_err_t cfg_erase(void);
