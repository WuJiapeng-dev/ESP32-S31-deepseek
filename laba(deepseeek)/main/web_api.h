/*
 * web_api.h - 设备 HTTP 配置接口（配套网站）
 *
 * GET  /api/state   读取当前配置/状态
 * POST /api/save    {ssid,pass,bt_name,voice,provider,model,base_url}
 * GET  /api/logs?id=N   增量日志
 * POST /api/test    试听“你好”
 * POST /api/chat    {text:"..."} 文字对话
 * POST /api/reset   重启
 */
#pragma once

#include "esp_err.h"

esp_err_t web_api_init(void);

/* 配置变化后，若已完整则启动 AI；由 web_api 内部调用 */
void web_api_on_config_saved(void);
