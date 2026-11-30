/*
 * wifi_sta.c - Wi-Fi STA 连接与断线重连
 *
 * 事件都在默认事件循环里处理；断线后用一个一次性 esp_timer 延时 3 秒重连，
 * 不在事件回调里死等，避免把 Wi-Fi 任务卡住。
 */
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"

#include "wifi_sta.h"

static const char *TAG = "wifi";

#define RETRY_DELAY_MS  3000

static volatile bool s_connected;
static volatile bool s_have_creds;
static char s_ssid[33];
static char s_pass[65];
static esp_timer_handle_t s_retry_timer;

static void retry_cb(void *arg)
{
    (void)arg;
    if (!s_have_creds || s_connected) {
        return;
    }
    ESP_LOGI(TAG, "【网络】重新连接 %s ...", s_ssid);
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "【网络】发起重连失败：%s", esp_err_to_name(err));
    }
}

static void schedule_retry(void)
{
    if (!s_have_creds || s_retry_timer == NULL) {
        return;
    }
    esp_timer_stop(s_retry_timer);      /* 未启动时返回错误，忽略 */
    esp_timer_start_once(s_retry_timer, (uint64_t)RETRY_DELAY_MS * 1000);
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    (void)arg;

    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            ESP_LOGI(TAG, "【网络】Wi-Fi 已启动");
            if (s_have_creds) {
                esp_wifi_connect();
            } else {
                ESP_LOGW(TAG, "【网络】尚未配置 Wi-Fi，请用手机 BLE 发送："
                              "#wifi 路由器名称|密码");
            }
            break;

        case WIFI_EVENT_STA_DISCONNECTED: {
            s_connected = false;
            wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
            ESP_LOGW(TAG, "【网络】连接断开（原因码 %d），%d 秒后重试",
                     ev != NULL ? ev->reason : -1, RETRY_DELAY_MS / 1000);
            schedule_retry();
            break;
        }

        default:
            break;
        }
        return;
    }

    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        s_connected = true;
        /* 语音流和 TLS 握手都怕省电模式带来的抖动，插电设备直接关掉 modem sleep */
        esp_wifi_set_ps(WIFI_PS_NONE);
        ESP_LOGI(TAG, "【网络】已连接 %s，IP " IPSTR "（已关闭 Wi-Fi 省电）",
                 s_ssid, IP2STR(&ev->ip_info.ip));
        if (s_retry_timer != NULL) {
            esp_timer_stop(s_retry_timer);
        }
    }
}

esp_err_t wifi_sta_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    const esp_timer_create_args_t targs = {
        .callback = retry_cb,
        .name     = "wifi_retry",
    };
    ESP_ERROR_CHECK(esp_timer_create(&targs, &s_retry_timer));
    return ESP_OK;
}

void wifi_sta_apply(const char *ssid, const char *pass)
{
    if (ssid == NULL || ssid[0] == '\0') {
        s_have_creds = false;
        s_connected  = false;
        s_ssid[0] = '\0';
        s_pass[0] = '\0';
        if (s_retry_timer != NULL) {
            esp_timer_stop(s_retry_timer);
        }
        esp_wifi_disconnect();
        ESP_LOGW(TAG, "【网络】Wi-Fi 凭据已清空");
        return;
    }

    strlcpy(s_ssid, ssid, sizeof(s_ssid));
    strlcpy(s_pass, pass != NULL ? pass : "", sizeof(s_pass));
    s_have_creds = true;
    s_connected  = false;

    wifi_config_t wc;
    memset(&wc, 0, sizeof(wc));
    memcpy(wc.sta.ssid, s_ssid, strnlen(s_ssid, sizeof(wc.sta.ssid)));
    memcpy(wc.sta.password, s_pass, strnlen(s_pass, sizeof(wc.sta.password)));
    wc.sta.threshold.authmode = WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable    = true;
    wc.sta.pmf_cfg.required   = false;

    ESP_LOGI(TAG, "【网络】正在连接 %s ...", s_ssid);
    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "【网络】写入 Wi-Fi 配置失败：%s", esp_err_to_name(err));
        return;
    }
    err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "【网络】发起连接失败：%s", esp_err_to_name(err));
        schedule_retry();
    }
}

bool wifi_sta_connected(void)
{
    return s_connected;
}
