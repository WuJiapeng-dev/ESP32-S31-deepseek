/*
 * voice.c - 语音对话链路
 *
 *   板载 ES8389 麦克风（16kHz/16bit/mono）
 *     -> WAV 内存缓冲
 *     -> POST https://api.deepseek.com/v1/tools/asr   （multipart/form-data）
 *     -> 文本
 *     -> POST https://api.deepseek.com/chat/completions （DeepSeek 对话）
 *     -> 回答
 *     -> 现有 TTS + MAX98357 播报
 *
 * 音频只在内存里放 3 秒（96 KB），不落盘、不依赖 PSRAM。
 */
#include "voice.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include "ble_svc.h"
#include "cfg_store.h"
#include "mic.h"
#include "speak.h"
#include "wifi_sta.h"

static const char *TAG = "voice";

static volatile bool s_pipeline_busy;     /* 正在录音/识别/播报，自动监听暂停 */
static volatile bool s_auto_on = true;    /* 上电默认自动对话 */
static volatile bool s_shutdown;          /* 收到“关机”后锁存，等待复位重启 */
static TaskHandle_t  s_auto_task;

#define ASR_URL         "https://api.deepseek.com/v1/tools/asr"
#define CHAT_URL        "https://api.deepseek.com/chat/completions"
#define VOICE_SECONDS   3
#define VOICE_RATE      16000
#define RESP_MAX        4096
#define REPLY_MAX       768

/* ------------------------------ 小工具 ------------------------------ */
static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void wav_header(uint8_t h[44], uint32_t data_len)
{
    memcpy(h, "RIFF", 4);
    put_le32(h + 4, 36 + data_len);
    memcpy(h + 8, "WAVEfmt ", 8);
    put_le32(h + 16, 16);
    put_le16(h + 20, 1);              /* PCM */
    put_le16(h + 22, 1);              /* mono */
    put_le32(h + 24, VOICE_RATE);
    put_le32(h + 28, VOICE_RATE * 2);
    put_le16(h + 32, 2);
    put_le16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    put_le32(h + 40, data_len);
}

/* 把 JSON 字符串里的 \uXXXX / \" / \\ / \n 还原成 UTF-8 */
static void json_unescape(const char *src, char *dst, size_t cap)
{
    size_t o = 0;
    while (*src != '\0' && o + 4 < cap) {
        if (*src != '\\') {
            dst[o++] = *src++;
            continue;
        }
        src++;
        switch (*src) {
        case 'n': dst[o++] = '\n'; src++; break;
        case 'r': dst[o++] = '\r'; src++; break;
        case 't': dst[o++] = '\t'; src++; break;
        case '"': dst[o++] = '"';  src++; break;
        case '\\': dst[o++] = '\\'; src++; break;
        case 'u': {
            unsigned cp = 0;
            src++;
            for (int i = 0; i < 4 && *src; i++, src++) {
                cp <<= 4;
                char c = *src;
                if (c >= '0' && c <= '9') cp |= (unsigned)(c - '0');
                else if (c >= 'a' && c <= 'f') cp |= (unsigned)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') cp |= (unsigned)(c - 'A' + 10);
            }
            if (cp < 0x80) {
                dst[o++] = (char)cp;
            } else if (cp < 0x800) {
                dst[o++] = (char)(0xC0 | (cp >> 6));
                dst[o++] = (char)(0x80 | (cp & 0x3F));
            } else {
                dst[o++] = (char)(0xE0 | (cp >> 12));
                dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                dst[o++] = (char)(0x80 | (cp & 0x3F));
            }
            break;
        }
        default: dst[o++] = *src++; break;
        }
    }
    dst[o] = '\0';
}

/* 从 JSON 里取 "key":"value" 的 value，value 必须是字符串 */
static bool json_get_string(const char *json, const char *key, char *out, size_t cap)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    const char *p = strstr(json, pat);
    if (p == NULL) {
        return false;
    }
    p += strlen(pat);

    const char *end = p;
    while (*end != '\0') {
        if (*end == '\\') {
            end += 2;
            continue;
        }
        if (*end == '"') {
            break;
        }
        end++;
    }
    if (*end != '"') {
        return false;
    }
    size_t n = (size_t)(end - p);
    if (n >= cap) {
        n = cap - 1;
    }
    if (n >= RESP_MAX) {
        n = RESP_MAX - 1;
    }
    char *tmp = malloc(n + 1);
    if (tmp == NULL) {
        return false;
    }
    memcpy(tmp, p, n);
    tmp[n] = '\0';
    json_unescape(tmp, out, cap);
    free(tmp);
    return true;
}

/* 简单的 JSON 字符串转义（中文原样保留） */
static void json_escape(const char *src, char *dst, size_t cap)
{
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p && o + 8 < cap; p++) {
        switch (*p) {
        case '"':  dst[o++] = '\\'; dst[o++] = '"'; break;
        case '\\': dst[o++] = '\\'; dst[o++] = '\\'; break;
        case '\n': dst[o++] = '\\'; dst[o++] = 'n'; break;
        case '\r': dst[o++] = '\\'; dst[o++] = 'r'; break;
        case '\t': dst[o++] = '\\'; dst[o++] = 't'; break;
        default:
            if (*p < 0x20) {
                o += (size_t)snprintf(dst + o, cap - o, "\\u%04x", *p);
            } else {
                dst[o++] = (char)*p;
            }
        }
    }
    dst[o] = '\0';
}

/* ------------------------------ HTTP ------------------------------ */
static esp_err_t http_post(const char *url, const char *content_type,
                           const char *body, size_t body_len,
                           const char *api_key, char *resp, size_t cap)
{
    esp_http_client_config_t cfg = {
        .url               = url,
        .method            = HTTP_METHOD_POST,
        .timeout_ms        = 30000,
        .buffer_size       = 1024,
        .buffer_size_tx    = 4096,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return ESP_FAIL;
    }

    char auth[CFG_KEY_MAX + 8];
    snprintf(auth, sizeof(auth), "Bearer %s", api_key);
    esp_http_client_set_header(cli, "Authorization", auth);
    esp_http_client_set_header(cli, "Content-Type", content_type);

    esp_err_t err = esp_http_client_open(cli, (int)body_len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "连接失败：%s", esp_err_to_name(err));
        esp_http_client_cleanup(cli);
        return err;
    }
    int written = esp_http_client_write(cli, body, (int)body_len);
    if (written != (int)body_len) {
        ESP_LOGE(TAG, "请求体写入不完整：%d/%u", written, (unsigned)body_len);
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }

    (void)esp_http_client_fetch_headers(cli);
    int status = esp_http_client_get_status_code(cli);
    int total = 0;
    while (total < (int)cap - 1) {
        int n = esp_http_client_read(cli, resp + total, (int)cap - 1 - total);
        if (n <= 0) {
            break;
        }
        total += n;
    }
    resp[total] = '\0';
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);

    ESP_LOGI(TAG, "HTTP %d：%.200s", status, resp);
    return status == 200 ? ESP_OK : ESP_FAIL;
}

/* 多段上传 WAV（不复制 96KB PCM） */
static esp_err_t asr_upload(const uint8_t *wav, size_t wav_len,
                            const char *api_key, char *text, size_t cap)
{
    const char *boundary = "----kskblvoice";
    char head[256];
    int head_len = snprintf(head, sizeof(head),
        "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"a.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n", boundary);
    char tail[64];
    int tail_len = snprintf(tail, sizeof(tail), "\r\n--%s--\r\n", boundary);
    size_t total = (size_t)head_len + wav_len + (size_t)tail_len;

    esp_http_client_config_t cfg = {
        .url               = ASR_URL,
        .method            = HTTP_METHOD_POST,
        .timeout_ms        = 40000,
        .buffer_size       = 1024,
        .buffer_size_tx    = 4096,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) {
        return ESP_FAIL;
    }
    char auth[CFG_KEY_MAX + 8];
    snprintf(auth, sizeof(auth), "Bearer %s", api_key);
    esp_http_client_set_header(cli, "Authorization", auth);
    char ctype[128];
    snprintf(ctype, sizeof(ctype), "multipart/form-data; boundary=%s", boundary);
    esp_http_client_set_header(cli, "Content-Type", ctype);

    esp_err_t err = esp_http_client_open(cli, (int)total);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ASR 连接失败：%s", esp_err_to_name(err));
        esp_http_client_cleanup(cli);
        return err;
    }
    esp_http_client_write(cli, head, head_len);
    for (size_t off = 0; off < wav_len; off += 4096) {
        size_t n = wav_len - off > 4096 ? 4096 : wav_len - off;
        esp_http_client_write(cli, (const char *)wav + off, (int)n);
    }
    esp_http_client_write(cli, tail, tail_len);

    (void)esp_http_client_fetch_headers(cli);
    int status = esp_http_client_get_status_code(cli);
    char resp[1024];
    int total_read = 0;
    while (total_read < (int)sizeof(resp) - 1) {
        int n = esp_http_client_read(cli, resp + total_read, (int)sizeof(resp) - 1 - total_read);
        if (n <= 0) {
            break;
        }
        total_read += n;
    }
    resp[total_read] = '\0';
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);

    ESP_LOGI(TAG, "ASR HTTP %d：%.200s", status, resp);
    if (status != 200) {
        return ESP_FAIL;
    }
    return json_get_string(resp, "text", text, cap) ? ESP_OK : ESP_FAIL;
}

static esp_err_t chat_ask(const char *api_key, const char *question,
                          char *reply, size_t cap)
{
    char q[600];
    json_escape(question, q, sizeof(q));
    char *body = malloc(1100);
    if (body == NULL) {
        return ESP_ERR_NO_MEM;
    }
    int n = snprintf(body, 1100,
        "{\"model\":\"deepseek-chat\",\"stream\":false,"
        "\"messages\":[{\"role\":\"system\",\"content\":"
        "\"你是一个中文语音助手，回答要短、口语化，最多两句话，不要用 Markdown。\"},"
        "{\"role\":\"user\",\"content\":\"%s\"}]}", q);
    if (n <= 0 || n >= 1100) {
        free(body);
        return ESP_ERR_INVALID_SIZE;
    }

    char *resp = malloc(RESP_MAX);
    if (resp == NULL) {
        free(body);
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = http_post(CHAT_URL, "application/json", body, (size_t)n,
                              api_key, resp, RESP_MAX);
    free(body);
    if (err == ESP_OK) {
        err = json_get_string(resp, "content", reply, cap) ? ESP_OK : ESP_FAIL;
    }
    free(resp);
    return err;
}

/* ------------------------------ 对外 ------------------------------ */
static bool text_is_shutdown(const char *text)
{
    if (text == NULL || text[0] == '\0') {
        return false;
    }
    if (strstr(text, "关机") != NULL || strstr(text, "退下") != NULL) {
        return true;
    }
    if (strstr(text, "关闭") != NULL || strstr(text, "退出") != NULL
        || strstr(text, "结束") != NULL || strstr(text, "停止") != NULL) {
        return strstr(text, "对话") != NULL || strstr(text, "助手") != NULL
            || strstr(text, "会话") != NULL;
    }
    return false;
}

void voice_shutdown(const char *reason)
{
    if (s_shutdown) {
        return;
    }
    s_shutdown = true;
    s_auto_on = false;
    ESP_LOGE(TAG, "【关机】收到关闭指令：%s", reason ? reason : "语音指令");
    ESP_LOGE(TAG, "【关机】AI 对话会话已关闭，进入等待复位重启状态");
    ble_svc_notify("已关机，等待复位");
}

/* 识别到关闭词就结束本轮，不再请求对话模型 */
static bool handle_shutdown_text(const char *text)
{
    if (!text_is_shutdown(text)) {
        return false;
    }
    voice_shutdown(text);
    return true;
}

static void talk_run(int seconds)
{
    size_t samples = (size_t)VOICE_RATE * (size_t)seconds;
    size_t pcm_bytes = samples * sizeof(int16_t);
    uint8_t *wav = heap_caps_malloc(44 + pcm_bytes, MALLOC_CAP_8BIT);
    if (wav == NULL) {
        ESP_LOGE(TAG, "【语音】内存不足，录不了 %d 秒", seconds);
        ble_svc_notify("【错误】内存不足");
        return;
    }

    ESP_LOGI(TAG, "【语音】请说话，录音 %d 秒...", seconds);
    ble_svc_notify("正在听...");
    if (mic_record((int16_t *)(wav + 44), samples) != ESP_OK) {
        free(wav);
        return;
    }
    wav_header(wav, (uint32_t)pcm_bytes);
    ESP_LOGI(TAG, "【语音】录音完成，上传识别...");

    app_cfg_t cfg;
    if (cfg_load(&cfg) != ESP_OK || cfg.api_key[0] == '\0') {
        ESP_LOGE(TAG, "【语音】没有 API Key");
        free(wav);
        return;
    }

    char text[512] = {0};
    if (asr_upload(wav, 44 + pcm_bytes, cfg.api_key, text, sizeof(text)) != ESP_OK) {
        ESP_LOGE(TAG, "【语音】识别失败");
        ble_svc_notify("【错误】识别失败");
        free(wav);
        return;
    }
    free(wav);
    ESP_LOGI(TAG, "【语音】识别到：%s", text);
    if (text[0] == '\0') {
        ble_svc_notify("没听清");
        return;
    }
    if (handle_shutdown_text(text)) {
        return;
    }
    ble_svc_notify("听到");

    char reply[REPLY_MAX] = {0};
    if (chat_ask(cfg.api_key, text, reply, sizeof(reply)) != ESP_OK) {
        ESP_LOGE(TAG, "【语音】对话失败");
        ble_svc_notify("【错误】对话失败");
        return;
    }
    ESP_LOGI(TAG, "【语音】回答：%s", reply);
    ble_svc_notify("回答");
    speak_say_blocking(reply);
}

static void talk_task(void *arg)
{
    s_pipeline_busy = true;
    talk_run((int)(intptr_t)arg);
    s_pipeline_busy = false;
    vTaskDelete(NULL);
}

/* ------------------------- 自动对话（VAD） ------------------------- */
#define AUTO_FRAME         320          /* 20ms @16k */
#define AUTO_MAX_SAMPLES   (VOICE_RATE * 3)
#define AUTO_PREROLL       10           /* 200ms 预录，避免吃掉开头 */

static int frame_mean_abs(const int16_t *p, int n)
{
    int64_t sum = 0;
    for (int i = 0; i < n; i++) {
        int v = p[i];
        sum += (v < 0) ? -v : v;
    }
    return (int)(sum / n);
}

/* 把一段 PCM 送 ASR -> 对话 -> 同步播报 */
static void process_pcm(uint8_t *wav, size_t pcm_bytes)
{
    wav_header(wav, (uint32_t)pcm_bytes);
    app_cfg_t cfg;
    if (cfg_load(&cfg) != ESP_OK || cfg.api_key[0] == '\0') {
        ESP_LOGE(TAG, "【自动】没有 API Key");
        return;
    }

    char text[512] = {0};
    if (asr_upload(wav, 44 + pcm_bytes, cfg.api_key, text, sizeof(text)) != ESP_OK) {
        ESP_LOGE(TAG, "【自动】识别失败");
        return;
    }
    ESP_LOGI(TAG, "【自动】识别到：%s", text);
    if (text[0] == '\0') {
        return;
    }
    if (handle_shutdown_text(text)) {
        return;
    }
    ble_svc_notify("听到");

    char reply[REPLY_MAX] = {0};
    if (chat_ask(cfg.api_key, text, reply, sizeof(reply)) != ESP_OK) {
        ESP_LOGE(TAG, "【自动】对话失败");
        return;
    }
    ESP_LOGI(TAG, "【自动】回答：%s", reply);
    ble_svc_notify("回答");
    speak_say_blocking(reply);
}

static void auto_task(void *arg)
{
    (void)arg;

    while (!wifi_sta_connected()) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    vTaskDelay(pdMS_TO_TICKS(1500));

    uint8_t *wav = heap_caps_malloc(44 + AUTO_MAX_SAMPLES * sizeof(int16_t), MALLOC_CAP_8BIT);
    int16_t *ring = malloc(AUTO_PREROLL * AUTO_FRAME * sizeof(int16_t));
    int16_t *frame = malloc(AUTO_FRAME * sizeof(int16_t));
    if (wav == NULL || ring == NULL || frame == NULL) {
        ESP_LOGE(TAG, "【自动】内存不足，自动对话未启动（wav=%p ring=%p frame=%p）",
                 wav, ring, frame);
        free(wav);
        free(ring);
        free(frame);
        vTaskDelete(NULL);
        return;
    }
    int16_t *pcm = (int16_t *)(wav + 44);

    /* 先测 0.5 秒环境噪声，定一个自适应阈值 */
    int64_t sum = 0;
    for (int i = 0; i < 25; i++) {
        if (mic_record(frame, AUTO_FRAME) == ESP_OK) {
            sum += frame_mean_abs(frame, AUTO_FRAME);
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
    int noise = (int)(sum / 25);
    int threshold = noise * 4 + 400;
    if (threshold < 800) {
        threshold = 800;        /* 最低门限，避免空调/风扇/远处说话误触发 */
    }
    ESP_LOGI(TAG, "【自动】已开启：环境噪声=%d 说话阈值=%d", noise, threshold);
    ble_svc_notify("自动对话已开启");

    int head = 0;
    int above = 0;
    int silence = 0;
    bool recording = false;
    size_t n = 0;

    for (;;) {
        if (s_shutdown) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (!s_auto_on || s_pipeline_busy || speak_busy() || !wifi_sta_connected()) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        if (mic_record(frame, AUTO_FRAME) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        int e = frame_mean_abs(frame, AUTO_FRAME);

        memcpy(ring + head * AUTO_FRAME, frame, AUTO_FRAME * sizeof(int16_t));
        head = (head + 1) % AUTO_PREROLL;

        if (!recording) {
            if (e < threshold) {
                noise = (noise * 31 + e) / 32;
                threshold = noise * 4 + 400;
                if (threshold < 800) {
                    threshold = 800;
                }
                above = 0;
                continue;
            }
            if (++above < 5) {
                continue;
            }

            /* 连续 3 帧超阈值：把预录环按时间顺序拷进正式缓冲 */
            n = 0;
            for (int i = 0; i < AUTO_PREROLL && n + AUTO_FRAME <= AUTO_MAX_SAMPLES; i++) {
                int idx = (head + i) % AUTO_PREROLL;
                memcpy(pcm + n, ring + idx * AUTO_FRAME, AUTO_FRAME * sizeof(int16_t));
                n += AUTO_FRAME;
            }
            recording = true;
            silence = 0;
            ESP_LOGI(TAG, "【自动】检测到说话，开始录音...");
            ble_svc_notify("我在听");
            continue;
        }

        if (n + AUTO_FRAME <= AUTO_MAX_SAMPLES) {
            memcpy(pcm + n, frame, AUTO_FRAME * sizeof(int16_t));
            n += AUTO_FRAME;
        }
        if (e >= threshold) {
            silence = 0;
        } else if (++silence >= 25) {      /* 静音 0.5 秒认为一句说完 */
            recording = false;
            above = 0;
            head = 0;
            if (n < VOICE_RATE / 2) {
                ESP_LOGI(TAG, "【自动】太短，忽略");
                continue;
            }
            ESP_LOGI(TAG, "【自动】一句话结束（%u ms），开始识别", (unsigned)(n / 16));
            s_pipeline_busy = true;
            process_pcm(wav, n * sizeof(int16_t));
            s_pipeline_busy = false;
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        if (n >= AUTO_MAX_SAMPLES) {
            recording = false;
            above = 0;
            head = 0;
            ESP_LOGI(TAG, "【自动】达到 3 秒上限，开始识别");
            s_pipeline_busy = true;
            process_pcm(wav, n * sizeof(int16_t));
            s_pipeline_busy = false;
            vTaskDelay(pdMS_TO_TICKS(500));
        }
    }
}

void voice_auto_start(void)
{
    if (s_shutdown) {
        ESP_LOGW(TAG, "【自动】已关机，忽略启动请求（请复位重启）");
        return;
    }
    if (s_auto_task != NULL) {
        return;
    }
    if (xTaskCreate(auto_task, "voice_auto", 12288, NULL, 4, &s_auto_task) != pdPASS) {
        ESP_LOGE(TAG, "【自动】创建任务失败");
        s_auto_task = NULL;
    }
}

void voice_auto_set(bool on)
{
    if (on && s_shutdown) {
        ESP_LOGW(TAG, "【自动】已关机，等待复位，不能重新开启");
        return;
    }
    s_auto_on = on;
    ESP_LOGI(TAG, "【自动】%s", on ? "已开启" : "已暂停");
}

bool voice_auto_get(void)
{
    return s_auto_on;
}

esp_err_t voice_init(void)
{
    return ESP_OK;
}

esp_err_t voice_start_talk(int seconds)
{
    if (s_shutdown) {
        ESP_LOGW(TAG, "【语音】已关机，等待复位重启");
        return ESP_ERR_INVALID_STATE;
    }
    if (!mic_ready()) {
        ESP_LOGE(TAG, "【语音】麦克风未初始化");
        return ESP_ERR_INVALID_STATE;
    }
    if (seconds <= 0 || seconds > 5) {
        seconds = VOICE_SECONDS;
    }
    s_pipeline_busy = true;     /* 先占住，避免自动监听同时抢麦克风 */
    if (xTaskCreate(talk_task, "voice_talk", 12288, (void *)(intptr_t)seconds, 5, NULL) != pdPASS) {
        s_pipeline_busy = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void ask_task(void *arg)
{
    char *q = (char *)arg;
    app_cfg_t cfg;
    if (cfg_load(&cfg) == ESP_OK && cfg.api_key[0] != '\0') {
        char reply[REPLY_MAX] = {0};
        if (chat_ask(cfg.api_key, q, reply, sizeof(reply)) == ESP_OK) {
            ESP_LOGI(TAG, "【对话】%s -> %s", q, reply);
            speak_feed((const uint8_t *)reply, strlen(reply));
        }
    }
    free(q);
    vTaskDelete(NULL);
}

bool voice_is_shutdown(void)
{
    return s_shutdown;
}

esp_err_t voice_ask(const char *text)
{
    if (s_shutdown) {
        return ESP_ERR_INVALID_STATE;
    }
    if (text == NULL || text[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    char *copy = strdup(text);
    if (copy == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(ask_task, "voice_ask", 12288, copy, 5, NULL) != pdPASS) {
        free(copy);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
