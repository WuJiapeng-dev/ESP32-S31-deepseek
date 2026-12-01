/*
 * cfg_store.h - 运行期配置（Wi-Fi / 蓝牙名 / TTS Key / 模型），存 NVS
 *
 * v2 说明：
 *   - 使用新的 NVS 命名空间 "lcfg2"，不再读取旧固件的 "lcfg"；
 *   - 所有字段（WiFi、蓝牙名、Key、模型、音色）都齐了才算“配置完成”，
 *     只有配置完成后才启动 AI 对话服务；
 *   - 字段命名与配套网页 /api/save 对齐：ssid / pass / bt_name / model / provider / base_url。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#define CFG_SSID_MAX        33
#define CFG_PASS_MAX        65
#define CFG_KEY_MAX         160
#define CFG_VOICE_MAX       16
#define CFG_BT_NAME_MAX     33
#define CFG_PROVIDER_MAX    16
#define CFG_MODEL_MAX       48
#define CFG_BASE_URL_MAX    128

#define CFG_VOICE_STELLA    "stella"
#define CFG_VOICE_TIDE      "tide"
#define CFG_VOICE_DEFAULT   CFG_VOICE_STELLA

#define CFG_BT_NAME_DEFAULT "kskbl zdjd"
#define CFG_PROVIDER_DEFAULT "deepseek"
#define CFG_MODEL_DEFAULT   "deepseek-chat"
#define CFG_BASE_URL_DEFAULT "https://api.deepseek.com"

#define CFG_SCHEMA_VERSION  2

typedef struct {
    char wifi_ssid[CFG_SSID_MAX];
    char wifi_pass[CFG_PASS_MAX];
    char api_key[CFG_KEY_MAX];
    char voice[CFG_VOICE_MAX];
    char bt_name[CFG_BT_NAME_MAX];       /* 蓝牙广播名，默认 kskbl zdjd */
    char provider[CFG_PROVIDER_MAX];     /* deepseek / qwen / custom */
    char model[CFG_MODEL_MAX];           /* deepseek-chat / qwen-plus ... */
    char base_url[CFG_BASE_URL_MAX];     /* OpenAI 兼容接口 */
} app_cfg_t;

void cfg_set_defaults(app_cfg_t *c);

/* 从 lcfg2 读；命名空间不存在返回 ESP_ERR_NVS_NOT_FOUND（已填默认值） */
esp_err_t cfg_load(app_cfg_t *c);

esp_err_t cfg_save(const app_cfg_t *c);

/* 全部必填项都齐才算完成：SSID + Key + 蓝牙名 + 模型 + 接口 + 音色 */
bool cfg_ready(const app_cfg_t *c);

bool cfg_voice_valid(const char *voice);

/* 擦除 lcfg2（不动旧命名空间，旧配置不参与运行） */
esp_err_t cfg_erase(void);
