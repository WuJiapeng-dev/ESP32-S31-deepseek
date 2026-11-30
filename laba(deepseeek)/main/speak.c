/*
 * speak.c - 文本累积、静默切句、调用云端 TTS 并推 I2S
 *
 * 为什么要「静默 300ms」：手机 BLE 调试助手发一句中文可能拆成多个写包，
 * 每包都立刻合成会变成一字一顿。这里先累积，300ms 没有新数据才认为一句话发完。
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "audio_out.h"
#include "ble_svc.h"
#include "cfg_store.h"
#include "ds_tts.h"
#include "speak.h"
#include "utf8_util.h"
#include "wifi_sta.h"

static const char *TAG = "speak";

#define TEXT_MAX         DS_TEXT_MAX    /* 1024 字节，约 340 个汉字 */
#define SILENCE_MS       600
#define TASK_STACK       12288          /* HTTPS/TLS 握手吃栈 */
#define TASK_PRIO        5
#define POLL_MS          50

static char              s_text[TEXT_MAX + 1];
static size_t            s_text_len;
static int64_t           s_last_us;
static SemaphoreHandle_t s_lock;        /* 保护 s_text */
static app_cfg_t         s_cfg;
static SemaphoreHandle_t s_cfg_lock;    /* 保护 s_cfg */
static volatile bool     s_busy;

/* 把常见失败翻译成中文，串口和手机各说一遍 */
static const char *http_error_cn(int status)
{
    switch (status) {
    case 0:   return "网络连接失败（检查 Wi-Fi 和 DNS）";
    case 400: return "文本为空或未通过内容审核（HTTP 400）";
    case 401:
    case 403: return "API Key 无效或无权限（HTTP 401/403）";
    case 429: return "请求过于频繁，稍后再试（HTTP 429）";
    case 503: return "TTS 服务繁忙（HTTP 503）";
    case 504: return "TTS 合成超时（HTTP 504）";
    default:  return "TTS 服务返回异常";
    }
}

static esp_err_t on_pcm(const int16_t *pcm, size_t samples, void *user)
{
    (void)user;
    return audio_out_write_mono16(pcm, samples);
}

static void play_text(const char *text, size_t len)
{
    app_cfg_t cfg;
    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    cfg = s_cfg;
    xSemaphoreGive(s_cfg_lock);

    char preview[100];
    utf8_copy_clip(preview, sizeof(preview), text, 90);

    if (!wifi_sta_connected()) {
        ESP_LOGE(TAG, "【错误】Wi-Fi 未连接，无法合成语音");
        ble_svc_notify("【错误】WiFi未连接");
        return;
    }
    if (!cfg_ready(&cfg)) {
        ESP_LOGE(TAG, "【错误】配置不完整：%s",
                 cfg.wifi_ssid[0] ? "缺少 API Key" : "缺少 Wi-Fi");
        ble_svc_notify("【错误】缺少WiFi或Key");
        return;
    }

    ESP_LOGI(TAG, "【播放】%s", preview);
    s_busy = true;

    ds_result_t r;
    memset(&r, 0, sizeof(r));
    esp_err_t err = ds_tts_speak(&cfg, text, on_pcm, NULL, &r);
    s_busy = false;

    if (err != ESP_OK) {
        const char *why = http_error_cn(r.http_status);
        ESP_LOGE(TAG, "【错误】%s（%s，已收 %u 字节音频）",
                 why, esp_err_to_name(err), (unsigned)r.pcm_bytes);
        char msg[80];
        snprintf(msg, sizeof(msg), "【错误】播放失败:%s", why);
        ble_svc_notify(msg);
        return;
    }

    audio_out_drain();
    ESP_LOGI(TAG, "【完成】已播报 %u 字节文本，音频 %u 字节，耗时 %u ms",
             (unsigned)len, (unsigned)r.pcm_bytes, (unsigned)r.elapsed_ms);

    char msg[128];
    snprintf(msg, sizeof(msg), "已播报:%s", preview);
    ble_svc_notify(msg);
}

static void speak_task(void *arg)
{
    (void)arg;
    char local[TEXT_MAX + 1];

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));

        if (s_text_len == 0) {
            continue;
        }
        if ((esp_timer_get_time() - s_last_us) < (int64_t)SILENCE_MS * 1000) {
            continue;       /* 手机还在发，等这句话发完 */
        }

        bool complete;
        int64_t idle_us;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        complete = utf8_complete(s_text, s_text_len);
        idle_us  = esp_timer_get_time() - s_last_us;
        xSemaphoreGive(s_lock);

        if (!complete) {
            /* 末尾停在半个汉字上：可能下一包马上到，再等 1.5 秒 */
            if (idle_us < 1500LL * 1000) {
                continue;
            }
            ESP_LOGE(TAG, "【错误】收到的文本不是完整 UTF-8（手机可能只发了前 20 字节）");
            ble_svc_notify("【错误】文本被截断:请改WriteDefault或设MTU247");
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_text_len = 0;
            xSemaphoreGive(s_lock);
            continue;
        }

        size_t len = 0;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        len = s_text_len;
        memcpy(local, s_text, len);
        local[len] = '\0';
        s_text_len = 0;
        xSemaphoreGive(s_lock);

        if (len > 0) {
            play_text(local, len);
        }
    }
}

esp_err_t speak_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_cfg_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL || s_cfg_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    if (cfg_load(&s_cfg) != ESP_OK) {
        cfg_set_defaults(&s_cfg);
    }

    if (xTaskCreate(speak_task, "speak", TASK_STACK, NULL, TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "【错误】创建播放任务失败：内存不足");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void speak_feed(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0 || s_lock == NULL) {
        return;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_text_len + len > TEXT_MAX) {
        ESP_LOGW(TAG, "【警告】一次文本超过 %d 字节，只保留最后一段", TEXT_MAX);
        s_text_len = 0;
    }
    if (len > TEXT_MAX) {
        data += (len - TEXT_MAX);
        len = TEXT_MAX;
    }
    memcpy(s_text + s_text_len, data, len);
    s_text_len += len;
    s_last_us = esp_timer_get_time();
    xSemaphoreGive(s_lock);
}

void speak_reload_cfg(void)
{
    app_cfg_t tmp;
    if (cfg_load(&tmp) != ESP_OK) {
        cfg_set_defaults(&tmp);
    }
    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    s_cfg = tmp;
    xSemaphoreGive(s_cfg_lock);
}

bool speak_busy(void)
{
    return s_busy;
}

void speak_say_blocking(const char *text)
{
    if (text == NULL || text[0] == '\0') {
        return;
    }
    while (s_busy) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    play_text(text, strlen(text));
}
