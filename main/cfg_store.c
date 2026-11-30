/*
 * cfg_store.c - NVS 配置读写
 *
 * 只存四样：Wi-Fi 名称、Wi-Fi 口令、DeepSeek API Key、音色。
 * 写入发生在 BLE 收到 "#wifi" / "#key" / "#voice" 命令时。
 */
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "cfg_store.h"

static const char *TAG = "cfg";

#define NVS_NS      "lcfg"
#define K_SSID      "ssid"
#define K_PASS      "pass"
#define K_APIKEY    "apikey"
#define K_VOICE     "voice"

void cfg_set_defaults(app_cfg_t *c)
{
    if (c == NULL) {
        return;
    }
    memset(c, 0, sizeof(*c));
    strlcpy(c->voice, CFG_VOICE_DEFAULT, sizeof(c->voice));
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
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "打开配置分区失败：%s", esp_err_to_name(err));
        return err;
    }

    read_str(h, K_SSID, c->wifi_ssid, sizeof(c->wifi_ssid));
    read_str(h, K_PASS, c->wifi_pass, sizeof(c->wifi_pass));
    read_str(h, K_APIKEY, c->api_key, sizeof(c->api_key));
    read_str(h, K_VOICE, c->voice, sizeof(c->voice));

    nvs_close(h);

    if (!cfg_voice_valid(c->voice)) {
        ESP_LOGW(TAG, "音色 \"%s\" 不合法，改用默认 %s", c->voice, CFG_VOICE_DEFAULT);
        strlcpy(c->voice, CFG_VOICE_DEFAULT, sizeof(c->voice));
    }

    ESP_LOGI(TAG, "配置已载入：Wi-Fi=%s Key=%s 音色=%s",
             c->wifi_ssid[0] ? c->wifi_ssid : "(未设置)",
             c->api_key[0] ? "(已设置)" : "(未设置)",
             c->voice);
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
        ESP_LOGE(TAG, "打开配置分区失败：%s", esp_err_to_name(err));
        return err;
    }

    err = nvs_set_str(h, K_SSID, c->wifi_ssid);
    if (err == ESP_OK) { err = nvs_set_str(h, K_PASS, c->wifi_pass); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_APIKEY, c->api_key); }
    if (err == ESP_OK) { err = nvs_set_str(h, K_VOICE, c->voice); }
    if (err == ESP_OK) { err = nvs_commit(h); }

    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "保存配置失败：%s", esp_err_to_name(err));
    }
    return err;
}

bool cfg_ready(const app_cfg_t *c)
{
    return c != NULL && c->wifi_ssid[0] != '\0' && c->api_key[0] != '\0';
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
        ESP_LOGI(TAG, "配置已擦除");
    }
    return err;
}
