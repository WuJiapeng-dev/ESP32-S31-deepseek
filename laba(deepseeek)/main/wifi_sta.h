/*
 * wifi_sta.h - Wi-Fi STA 连接管理
 *
 * 只做一件事：拿到 SSID/口令后连路由器，断了自动重连。
 * 不做 SoftAP 配网（本模块明确不做配网页面），凭据由手机 BLE 命令写入 NVS。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t wifi_sta_init(void);

/* 写入新凭据并立即重连；ssid 为空表示清空凭据、断开连接 */
void wifi_sta_apply(const char *ssid, const char *pass);

bool wifi_sta_connected(void);
