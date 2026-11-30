/*
 * ble_svc.h - BLE GATT 服务（NimBLE）
 *
 * 广播名、Service/Characteristic UUID 全部按验收要求写死，见 ble_svc.c。
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t ble_svc_init(void);
void ble_svc_start(void);

/* 向手机发 Notify；未连接/未订阅时只打日志，不阻塞 */
void ble_svc_notify(const char *text);

bool ble_svc_connected(void);
