/*
 * cfg_store.c - NVS 配置读写（v2，新命名空间 lcfg2）
 *
 * 关键行为：
 *   - 只认 lcfg2，不读取旧固件的 lcfg，避免把上一版遗留配置带进新会话；
 *   - 首次上电所有字段为空（除默认蓝牙名/模型/音色），必须配置完成后 AI 才启动；
 *   - 保存时写入 schema=2，供后续升级判断。
 */
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "cfg_store.h"

static const char *TAG = "cfg";

#define NVS_NS      "lcfg2"
#define K_VER       "ver"
#define K_SSID      "ssid"
#define K_PASS      "pass"
#define K_APIKEY    "apikey"
#define K_VOICE     "voice"
#define K_BTNAME    "btname"
#define K_PROVIDER  "provider"
#define K_MODEL     "model"
#define K_BASEURL   "baseurl"

void cfg_set_defaults(app_cfg_t *c)
{
    if (c == NULL) {
        return;
    }
    memset(c, 0, sizeof(*c));
    strlcpy(c->voice, CFG_VOICE_DEFAULT, sizeof(c->voice));
    strlcpy(c->bt_name, CFG_BT_NAME_DEFAULT, sizeof(c->bt_name));
    strlcpy(c->provider, CFG_PROVIDER_DEFAULT, sizeof(c->provider));
    strlcpy(c->model, CFG_MODEL_DEFAULT, sizeof(c->model));
    strlcpy(c->base_url, CFG_BASE_URL_DEFAULT, sizeof(c->base_url));
}

static void read_str(nvs_handle_t h, const char *key, char *dst, size_t cap)
{
    size_t len = cap;
    esp_err_t err = nvs_get_str(h, key, dst, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "读取配置项 %s 失败：%s", key, esp_err_to_name(err));
        dst[0] = '\0';
        return;
    }
    dst[cap - 1] = '\0';
}

esp_err_t cfg_load(app_cfg_t *c)
{
    if (c == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    cfg_set_defaults(c);

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "lcfg2 不存在：按全新配置启动（不复用旧固件 lcfg）");
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "打开 lcfg2 失败：%s", esp_err_to_name(err));
        return err;
    }

    uint8_t ver = 0;
    if (nvs_get_u8(h, K_VER, &ver) != ESP_OK || ver < CFG_SCHEMA_VERSION) {
        ESP_LOGW(TAG, "配置版本过旧（ver=%u），按全新配置处理，不读取旧字段", ver);
        nvs_close(h);
        cfg_set_defaults(c);
        return ESP_ERR_NVS_NOT_FOUND;
    }

    read_str(h, K_SSID, c->wifi_ssid, sizeof(c->wifi_ssid));
    read_str(h, K_PASS, c->wifi_pass, sizeof(c->wifi_pass));
    read_str(h, K_APIKEY, c->api_key, sizeof(c->api_key));
    read_str(h, K_VOICE, c->voice, sizeof(c->voice));
    read_str(h, K_BTNAME, c->bt_name, sizeof(c->bt_name));
    read_str(h, K_PROVIDER, c->provider, sizeof(c->provider));
    read_str(h, K_MODEL, c->model, sizeof(c->model));
    read_str(h, K_BASEURL, c->base_url, sizeof(c->base_url));
    nvs_close(h);

    if (!cfg_voice_valid(c->voice)) {
        strlcpy(c->voice, CFG_VOICE_DEFAULT, sizeof(c->voice));
    }
    if (c->bt_name[0] == '\0') {
        strlcpy(c->bt_name, CFG_BT_NAME_DEFAULT, sizeof(c->bt_name));
    }
    if (c->provider[0] == '\0') {
        strlcpy(c->provider, CFG_PROVIDER_DEFAULT, sizeof(c->provider));
    }
    if (c->model[0] == '\0') {
        strlcpy(c->model, CFG_MODEL_DEFAULT, sizeof(c->model));
    }
    if (c->base_url[0] == '\0') {
        strlcpy(c->base_url, CFG_BASE_URL_DEFAULT, sizeof(c->base_url));
    }

    ESP_LOGI(TAG, "配置已载入：WiFi=%s Key=%s 蓝牙名=%s 模型=%s/%s",
             c->wifi_ssid[0] ? c->wifi_ssid : "(未设置)",
             c->api_key[0] ? "(已设置)" : "(未设置)",
             c->bt_name, c->provider, c->model);
    return ESP_OK;
}

esp_err_t cfg_save(const app_cfg_t *c)
{
    if (c == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "打开 lcfg2 失败：%s", esp_err_to_name(err));
        return err;
    }

    err = nvs_set_u8(h, K_VER, CFG_SCHEMA_VERSION);
    if (err == ESP_OK) { err = nvs_set_str(h, K_SSID, c->wifi_ssid); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_PASS, c->wifi_pass); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_APIKEY, c->api_key); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_VOICE, c->voice); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_BTNAME, c->bt_name); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_PROVIDER, c->provider); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_MODEL, c->model); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_BASEURL, c->base_url); }
    if (err == ESP_OK) { err = nvs_commit(h); }

    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "保存配置失败：%s", esp_err_to_name(err));
    }
    return err;
}

bool cfg_ready(const app_cfg_t *c)
{
    return c != NULL
        && c->wifi_ssid[0] != '\0'
        && c->api_key[0] != '\0'
        && c->bt_name[0] != '\0'
        && c->model[0] != '\0'
        && c->base_url[0] != '\0'
        && cfg_voice_valid(c->voice);
}

bool cfg_voice_valid(const char *voice)
{
    if (voice == NULL) {
        return false;
    }
    return strcmp(voice, CFG_VOICE_STELLA) == 0
        || strcmp(voice, CFG_VOICE_TIDE) == 0;
}

esp_err_t cfg_erase(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_all(h);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "lcfg2 配置已擦除（旧 lcfg 保持不动，但不再使用）");
    }
    return err;
}
