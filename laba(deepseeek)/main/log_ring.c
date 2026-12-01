/*
 * log_ring.c - ESP_LOG -> UART + 内存环形缓冲
 *
 * 注意：必须在 serial_cmd_init() 安装 UART 驱动之后调用，否则 uart_write_bytes 不可用。
 */
#include "log_ring.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "driver/uart.h"
#include "esp_log.h"

#define LOG_LINES       128
#define LOG_TEXT_MAX    240
#define LOG_OUT_MAX     12000

typedef struct {
    uint32_t id;
    char     text[LOG_TEXT_MAX];
} log_rec_t;

static log_rec_t s_recs[LOG_LINES];
static uint32_t  s_next_id = 1;
static SemaphoreHandle_t s_lock;

static void ring_add(const char *line)
{
    if (s_lock == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    log_rec_t *r = &s_recs[(s_next_id - 1) % LOG_LINES];
    r->id = s_next_id++;
    strlcpy(r->text, line, sizeof(r->text));
    xSemaphoreGive(s_lock);
}

static int log_vprintf(const char *fmt, va_list ap)
{
    char buf[LOG_TEXT_MAX + 32];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (n < 0) {
        return 0;
    }
    if (n >= (int)sizeof(buf)) {
        n = sizeof(buf) - 1;
    }

    /* 原始日志照常走 UART0，保证 monitor.bat / 串口工具能看到 */
    uart_write_bytes(UART_NUM_0, buf, (size_t)n);

    char line[LOG_TEXT_MAX];
    size_t len = (size_t)n;
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
        len--;
    }
    if (len >= sizeof(line)) {
        len = sizeof(line) - 1;
    }
    memcpy(line, buf, len);
    line[len] = '\0';
    ring_add(line);
    return n;
}

esp_err_t log_ring_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    esp_log_set_vprintf(log_vprintf);
    return ESP_OK;
}

uint32_t log_ring_last_id(void)
{
    uint32_t id;
    if (s_lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    id = s_next_id - 1;
    xSemaphoreGive(s_lock);
    return id;
}

static size_t json_escape(const char *src, char *dst, size_t cap)
{
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p && o + 7 < cap; p++) {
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
    return o;
}

void log_ring_get_json(uint32_t after, char *out, size_t cap)
{
    if (out == NULL || cap == 0) {
        return;
    }
    size_t o = 0;
    uint32_t last = 0;
    if (s_lock == NULL) {
        snprintf(out, cap, "{\"id\":0,\"lines\":[]}");
        return;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    last = s_next_id - 1;
    o += (size_t)snprintf(out + o, cap - o, "{\"id\":%u,\"lines\":[", (unsigned)last);

    uint32_t first = (last > LOG_LINES) ? (last - LOG_LINES + 1) : 1;
    if (after + 1 > first) {
        first = after + 1;
    }
    bool first_line = true;
    for (uint32_t id = first; id <= last && o + 400 < cap; id++) {
        log_rec_t *r = &s_recs[(id - 1) % LOG_LINES];
        if (r->id != id) {
            continue;
        }
        char esc[LOG_TEXT_MAX * 2];
        json_escape(r->text, esc, sizeof(esc));
        o += (size_t)snprintf(out + o, cap - o, "%s\"%s\"", first_line ? "" : ",", esc);
        first_line = false;
    }
    xSemaphoreGive(s_lock);

    if (o + 3 < cap) {
        o += (size_t)snprintf(out + o, cap - o, "]}");
    } else {
        out[cap - 1] = '\0';
    }
}
