/*
 * web_api.c - 设备 HTTP 接口
 *
 * 只做配置与日志，不做配网/蓝牙连接；Wi-Fi 使用已初始化的 STA。
 */
#include "web_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"

#include "ble_svc.h"
#include "cfg_store.h"
#include "log_ring.h"
#include "speak.h"
#include "voice.h"
#include "wifi_sta.h"

static const char *TAG = "web";

static httpd_handle_t s_server;

static void add_cors(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
}

static esp_err_t send_text(httpd_req_t *req, const char *text, const char *type)
{
    add_cors(req);
    httpd_resp_set_type(req, type);
    return httpd_resp_sendstr(req, text);
}

/* 从 JSON 中取字符串字段；支持 \" \\ \n 简单转义 */
static bool json_get_str(const char *json, const char *key, char *out, size_t cap)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (p == NULL) {
        return false;
    }
    p = strchr(p + strlen(pat), ':');
    if (p == NULL) {
        return false;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (*p != '"') {
        return false;
    }
    p++;
    size_t o = 0;
    while (*p != '\0' && *p != '"' && o + 1 < cap) {
        if (*p == '\\' && p[1] != '\0') {
            p++;
            switch (*p) {
            case 'n': out[o++] = '\n'; break;
            case 'r': out[o++] = '\r'; break;
            case 't': out[o++] = '\t'; break;
            case '"': out[o++] = '"'; break;
            case '\\': out[o++] = '\\'; break;
            default: out[o++] = *p; break;
            }
            p++;
        } else {
            out[o++] = *p++;
        }
    }
    out[o] = '\0';
    return true;
}

static esp_err_t handler_options(httpd_req_t *req)
{
    add_cors(req);
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t handler_state(httpd_req_t *req)
{
    app_cfg_t c;
    if (cfg_load(&c) != ESP_OK) {
        cfg_set_defaults(&c);
    }

    char ip[32] = "0.0.0.0";
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif != NULL) {
        esp_netif_ip_info_t info;
        if (esp_netif_get_ip_info(netif, &info) == ESP_OK) {
            snprintf(ip, sizeof(ip), IPSTR, IP2STR(&info.ip));
        }
    }

    char *out = malloc(1024);
    if (out == NULL) {
        return send_text(req, "{\"error\":\"no mem\"}", "application/json");
    }
    snprintf(out, 1024,
        "{\"ssid\":\"%s\",\"bt_name\":\"%s\",\"voice\":\"%s\","
        "\"provider\":\"%s\",\"model\":\"%s\",\"base_url\":\"%s\","
        "\"ready\":%s,\"ip\":\"%s\",\"port\":\"COM8\",\"baud\":115200,"
        "\"log_id\":%u,\"fw\":\"kskbl-tts-v2\"}",
        c.wifi_ssid, c.bt_name, c.voice, c.provider, c.model, c.base_url,
        cfg_ready(&c) ? "true" : "false", ip, (unsigned)log_ring_last_id());
    esp_err_t err = send_text(req, out, "application/json");
    free(out);
    return err;
}

static void apply_after_reply(void *arg)
{
    app_cfg_t *c = (app_cfg_t *)arg;
    vTaskDelay(pdMS_TO_TICKS(800));
    ESP_LOGI(TAG, "应用新的 Wi-Fi 配置，准备重连：%s", c->wifi_ssid);
    wifi_sta_apply(c->wifi_ssid, c->wifi_pass);
    free(c);
    vTaskDelete(NULL);
}

static esp_err_t handler_save(httpd_req_t *req)
{
    int total = req->content_len;
    if (total <= 0 || total > 4096) {
        return send_text(req, "{\"ok\":false,\"error\":\"bad length\"}", "application/json");
    }
    char *body = calloc(1, (size_t)total + 1);
    if (body == NULL) {
        return send_text(req, "{\"ok\":false,\"error\":\"no mem\"}", "application/json");
    }
    int received = 0;
    while (received < total) {
        int n = httpd_req_recv(req, body + received, (size_t)(total - received));
        if (n <= 0) {
            free(body);
            return send_text(req, "{\"ok\":false,\"error\":\"recv\"}", "application/json");
        }
        received += n;
    }
    body[total] = '\0';

    app_cfg_t c;
    if (cfg_load(&c) != ESP_OK) {
        cfg_set_defaults(&c);
    }
    app_cfg_t old = c;

    char tmp[CFG_KEY_MAX];
    if (json_get_str(body, "ssid", tmp, sizeof(tmp))) {
        strlcpy(c.wifi_ssid, tmp, sizeof(c.wifi_ssid));
    }
    if (json_get_str(body, "pass", tmp, sizeof(tmp))) {
        strlcpy(c.wifi_pass, tmp, sizeof(c.wifi_pass));
    }
    if (json_get_str(body, "bt_name", tmp, sizeof(tmp))) {
        if (tmp[0] == '\0') {
            strlcpy(tmp, CFG_BT_NAME_DEFAULT, sizeof(tmp));
        }
        strlcpy(c.bt_name, tmp, sizeof(c.bt_name));
    }
    if (json_get_str(body, "voice", tmp, sizeof(tmp))) {
        if (cfg_voice_valid(tmp)) {
            strlcpy(c.voice, tmp, sizeof(c.voice));
        }
    }
    if (json_get_str(body, "provider", tmp, sizeof(tmp))) {
        strlcpy(c.provider, tmp, sizeof(c.provider));
    }
    if (json_get_str(body, "model", tmp, sizeof(tmp))) {
        strlcpy(c.model, tmp, sizeof(c.model));
    }
    if (json_get_str(body, "base_url", tmp, sizeof(tmp))) {
        strlcpy(c.base_url, tmp, sizeof(c.base_url));
    }
    if (json_get_str(body, "api_key", tmp, sizeof(tmp)) && tmp[0] != '\0') {
        strlcpy(c.api_key, tmp, sizeof(c.api_key));
    }

    esp_err_t err = cfg_save(&c);
    if (err != ESP_OK) {
        free(body);
        return send_text(req, "{\"ok\":false,\"error\":\"nvs\"}", "application/json");
    }

    if (strcmp(old.bt_name, c.bt_name) != 0) {
        ble_svc_set_name(c.bt_name);
    }

    bool wifi_changed = strcmp(old.wifi_ssid, c.wifi_ssid) != 0
                     || strcmp(old.wifi_pass, c.wifi_pass) != 0;
    app_cfg_t *copy = NULL;
    if (wifi_changed) {
        copy = malloc(sizeof(app_cfg_t));
        if (copy != NULL) {
            *copy = c;
        }
    }

    char resp[160];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"ready\":%s,\"bt_name\":\"%s\",\"ssid\":\"%s\"}",
             cfg_ready(&c) ? "true" : "false", c.bt_name, c.wifi_ssid);
    esp_err_t rerr = send_text(req, resp, "application/json");

    if (cfg_ready(&c)) {
        web_api_on_config_saved();
    }
    if (copy != NULL) {
        if (xTaskCreate(apply_after_reply, "wifi_apply", 4096, copy, 4, NULL) != pdPASS) {
            free(copy);
        }
    }
    free(body);
    return rerr;
}

static esp_err_t handler_logs(httpd_req_t *req)
{
    char q[64] = {0};
    uint32_t after = 0;
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        char val[24];
        if (httpd_query_key_value(q, "id", val, sizeof(val)) == ESP_OK) {
            after = (uint32_t)strtoul(val, NULL, 10);
        }
    }
    const size_t cap = 12000;
    char *out = malloc(cap);
    if (out == NULL) {
        return send_text(req, "{\"id\":0,\"lines\":[]}", "application/json");
    }
    log_ring_get_json(after, out, cap);
    esp_err_t err = send_text(req, out, "application/json");
    free(out);
    return err;
}

static esp_err_t handler_test(httpd_req_t *req)
{
    const char *hello = "你好";
    speak_feed((const uint8_t *)hello, strlen(hello));
    return send_text(req, "{\"ok\":true,\"action\":\"test\"}", "application/json");
}

static esp_err_t handler_chat(httpd_req_t *req)
{
    int total = req->content_len;
    if (total <= 0 || total > 1024) {
        return send_text(req, "{\"ok\":false}", "application/json");
    }
    char body[1025];
    int received = 0;
    while (received < total) {
        int n = httpd_req_recv(req, body + received, (size_t)(total - received));
        if (n <= 0) {
            break;
        }
        received += n;
    }
    body[received] = '\0';
    char text[512];
    if (!json_get_str(body, "text", text, sizeof(text)) || text[0] == '\0') {
        return send_text(req, "{\"ok\":false,\"error\":\"text\"}", "application/json");
    }
    voice_ask(text);
    return send_text(req, "{\"ok\":true,\"action\":\"queued\"}", "application/json");
}

static void reset_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(300));
    esp_restart();
}

static esp_err_t handler_reset(httpd_req_t *req)
{
    send_text(req, "{\"ok\":true,\"action\":\"reboot\"}", "application/json");
    xTaskCreate(reset_task, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

void web_api_on_config_saved(void)
{
    app_cfg_t c;
    if (cfg_load(&c) == ESP_OK && cfg_ready(&c)) {
        ESP_LOGI(TAG, "配置已完整，启动 AI 对话服务");
        voice_auto_start();
    }
}

esp_err_t web_api_init(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 12;
    cfg.max_open_sockets = 4;      /* HTTP 内部占用 3 个，默认 7 会超过 LWIP 上限 */
    cfg.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP 服务启动失败：%s", esp_err_to_name(err));
        return err;
    }

    static const httpd_uri_t uris[] = {
        { .uri = "/api/state", .method = HTTP_GET,  .handler = handler_state,  .user_ctx = NULL },
        { .uri = "/api/save",  .method = HTTP_POST, .handler = handler_save,   .user_ctx = NULL },
        { .uri = "/api/logs",  .method = HTTP_GET,  .handler = handler_logs,   .user_ctx = NULL },
        { .uri = "/api/test",  .method = HTTP_POST, .handler = handler_test,   .user_ctx = NULL },
        { .uri = "/api/chat",  .method = HTTP_POST, .handler = handler_chat,   .user_ctx = NULL },
        { .uri = "/api/reset", .method = HTTP_POST, .handler = handler_reset,  .user_ctx = NULL },
        { .uri = "/api/state", .method = HTTP_OPTIONS, .handler = handler_options, .user_ctx = NULL },
        { .uri = "/api/save",  .method = HTTP_OPTIONS, .handler = handler_options, .user_ctx = NULL },
        { .uri = "/api/logs",  .method = HTTP_OPTIONS, .handler = handler_options, .user_ctx = NULL },
        { .uri = "/api/chat",  .method = HTTP_OPTIONS, .handler = handler_options, .user_ctx = NULL },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(s_server, &uris[i]);
    }
    ESP_LOGI(TAG, "HTTP 配置接口已启动：/api/state /api/save /api/logs");
    return ESP_OK;
}
