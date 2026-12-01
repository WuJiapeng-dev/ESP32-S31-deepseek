/*
 * log_ring.h - 串口日志的网页镜像
 *
 * 把 ESP_LOG 的输出同时写一份到内存环形缓冲，供 /api/logs?id=N 增量读取。
 * 不影响串口本身：vprintf 仍然把原文写到 UART0。
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

#include "esp_err.h"

esp_err_t log_ring_init(void);

/* 生成 {"id":最新序号,"lines":[...]}，只包含 id > after 的行 */
void log_ring_get_json(uint32_t after, char *out, size_t cap);

uint32_t log_ring_last_id(void);
