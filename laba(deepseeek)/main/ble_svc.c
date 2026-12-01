/*
 * ble_svc.c - BLE（NimBLE）GATT 服务 + 广播 + 手机命令解析
 *
 * 固定参数（验收要求，逐字符一致）：
 *   广播名        kskbl zdjd
 *   Service       6a400001-b5a3-f393-e0a9-e50e24dcca9e
 *   Write         6a400002-b5a3-f393-e0a9-e50e24dcca9e  WRITE | WRITE NO RESPONSE
 *   Notify        6a400003-b5a3-f393-e0a9-e50e24dcca9e  NOTIFY（CCCD 由协议栈生成）
 *
 * 手机发普通中文 -> 交给 speak_feed() 累积播报。
 * 手机发 "#" 开头的命令 -> 运行期配置（Wi-Fi / Key / 音色），不需要改代码重编译。
 */
#include "ble_svc.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "esp_log.h"

#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_hs_mbuf.h"
#include "host/util/util.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "audio_out.h"
#include "cfg_store.h"
#include "speak.h"
#include "utf8_util.h"
#include "voice.h"
#include "web_api.h"
#include "wifi_sta.h"

static const char *TAG = "ble";

#define DEVICE_NAME         CFG_BT_NAME_DEFAULT
#define ADV_INSTANCE        0
#define WRITE_BUF_MAX       512
#define PREFERRED_MTU       247

/* 运行期蓝牙广播名，来源于配置（网页 / BLE 命令可改） */
static char s_bt_name[CFG_BT_NAME_MAX] = CFG_BT_NAME_DEFAULT;

static const ble_uuid128_t s_svc_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6a);
static const ble_uuid128_t s_chr_write_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6a);
static const ble_uuid128_t s_chr_notify_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6a);

static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_write_val_handle;
static uint16_t s_notify_val_handle;
static bool     s_notify_enabled;
static uint8_t  s_own_addr_type;
static uint16_t s_mtu = 23;

/* 配置命令不在 BLE 协议栈回调里直接执行：
 * esp_wifi_connect()/NVS commit 都可能阻塞几十毫秒，放在 host 任务里会拖慢甚至断开连接。
 * 这里只做一次内存拷贝，真正的处理交给 cmd_task。 */
#define CMD_MAX         320
static QueueHandle_t s_cmd_q;

static int  ble_gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                            struct ble_gatt_access_ctxt *ctxt, void *arg);
static int  ble_gap_event_cb(struct ble_gap_event *event, void *arg);
static void ble_advertise(void);

static const struct ble_gatt_svc_def s_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid       = &s_chr_write_uuid.u,
                .access_cb  = ble_gatt_access,
                .flags      = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
                .val_handle = &s_write_val_handle,
            }, {
                .uuid       = &s_chr_notify_uuid.u,
                .access_cb  = ble_gatt_access,
                .flags      = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_notify_val_handle,
            }, {
                0,
            }
        },
    },
    {
        0,
    }
};

/* ------------------------------------------------------------------ */
/* Notify                                                              */
/* ------------------------------------------------------------------ */
void ble_svc_notify(const char *text)
{
    if (text == NULL || text[0] == '\0') {
        return;
    }
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    if (!s_notify_enabled) {
        ESP_LOGD(TAG, "手机尚未订阅 Notify，跳过：%s", text);
        return;
    }

    size_t max = (s_mtu > 23) ? (size_t)(s_mtu - 3) : 20;
    if (max > 180) {
        max = 180;
    }
    size_t len = utf8_clip(text, strlen(text), max);

    struct os_mbuf *om = ble_hs_mbuf_from_flat(text, (uint16_t)len);
    if (om == NULL) {
        ESP_LOGW(TAG, "【蓝牙】Notify 内存不足");
        return;
    }
    int rc = ble_gatts_notify_custom(s_conn_handle, s_notify_val_handle, om);
    if (rc != 0) {
        ESP_LOGW(TAG, "【蓝牙】Notify 发送失败 rc=%d", rc);
        return;
    }
    ESP_LOGI(TAG, "【通知】%.*s", (int)len, text);
}

static void notify_fmt(const char *fmt, ...)
{
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ble_svc_notify(buf);
}

/* ------------------------------------------------------------------ */
/* 手机命令                                                            */
/* ------------------------------------------------------------------ */
static char *skip_spaces(char *p)
{
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

static void rstrip(char *p)
{
    size_t n = strlen(p);
    while (n > 0) {
        char c = p[n - 1];
        if (c != '\r' && c != '\n' && c != ' ' && c != '\t') {
            break;
        }
        p[--n] = '\0';
    }
}

static bool cmd_save_and_reload(app_cfg_t *c)
{
    esp_err_t err = cfg_save(c);
    if (err != ESP_OK) {
        notify_fmt("保存失败:%s", esp_err_to_name(err));
        return false;
    }
    speak_reload_cfg();
    web_api_on_config_saved();
    return true;
}

static void beep_task(void *arg)
{
    (void)arg;
    audio_out_test_tone(1000);
    vTaskDelete(NULL);
}

static void handle_command(char *cmd)
{
    rstrip(cmd);

    /* Key 不能进日志 */
    if (strncmp(cmd, "#key", 4) == 0) {
        ESP_LOGI(TAG, "【配置】收到 #key 命令");
    } else {
        ESP_LOGI(TAG, "【配置】%s", cmd);
    }

    if (strcmp(cmd, "#status") == 0) {
        app_cfg_t c;
        esp_err_t err = cfg_load(&c);
        if (err != ESP_OK) {
            cfg_set_defaults(&c);
        }
        notify_fmt("WiFi:%s Key:%s 音色:%s",
                   wifi_sta_connected() ? "已连" : "未连",
                   c.api_key[0] ? "有" : "无",
                   c.voice);
        return;
    }

    if (strncmp(cmd, "#auto", 5) == 0) {
        char *arg = skip_spaces(cmd + 5);
        bool on;
        if (strcmp(arg, "off") == 0) {
            on = false;
        } else if (strcmp(arg, "on") == 0 || *arg == '\0') {
            on = true;
        } else {
            ble_svc_notify("用法:#auto on/off");
            return;
        }
        if (on && voice_is_shutdown()) {
            ble_svc_notify("已关机，请复位重启");
            return;
        }
        voice_auto_set(on);
        notify_fmt("自动对话%s", on ? "已开启" : "已暂停");
        return;
    }

    if (strcmp(cmd, "#shutdown") == 0) {
        ESP_LOGW(TAG, "【关机】手机下发关机命令");
        voice_shutdown("手机 BLE #shutdown");
        return;
    }

    if (strcmp(cmd, "#talk") == 0) {
        ESP_LOGI(TAG, "【语音】手机触发 3 秒录音对话");
        ble_svc_notify("开始录音3秒");
        voice_start_talk(3);
        return;
    }

    if (strncmp(cmd, "#ask", 4) == 0) {
        char *text = skip_spaces(cmd + 4);
        if (*text == '\0') {
            ble_svc_notify("格式:#ask 你好");
            return;
        }
        voice_ask(text);
        ble_svc_notify("正在思考");
        return;
    }

    if (strcmp(cmd, "#test") == 0) {
        ESP_LOGI(TAG, "【测试】播放 1 秒 1kHz 测试音，用来确认 I2S/功放接线");
        ble_svc_notify("播放测试音");
        if (xTaskCreate(beep_task, "beep", 3072, NULL, 4, NULL) != pdPASS) {
            ESP_LOGE(TAG, "【错误】测试音任务创建失败");
        }
        return;
    }

    if (strcmp(cmd, "#erase") == 0) {
        cfg_erase();
        app_cfg_t c;
        cfg_set_defaults(&c);
        speak_reload_cfg();
        wifi_sta_apply("", "");
        ble_svc_notify("配置已擦除");
        return;
    }

    if (strcmp(cmd, "#help") == 0) {
        ble_svc_notify("命令:#wifi 名|密码 #key 密钥 #voice #status #talk #ask 文字 #test");
        return;
    }

    if (strncmp(cmd, "#wifi", 5) == 0) {
        char *arg = skip_spaces(cmd + 5);
        char *bar = strchr(arg, '|');
        if (arg[0] == '\0' || bar == NULL) {
            ble_svc_notify("格式:#wifi 名称|密码");
            return;
        }
        *bar = '\0';
        char *ssid = arg;
        char *pass = skip_spaces(bar + 1);
        if (ssid[0] == '\0') {
            ble_svc_notify("WiFi名称不能为空");
            return;
        }

        app_cfg_t c;
        if (cfg_load(&c) != ESP_OK) {
            cfg_set_defaults(&c);
        }
        strlcpy(c.wifi_ssid, ssid, sizeof(c.wifi_ssid));
        strlcpy(c.wifi_pass, pass, sizeof(c.wifi_pass));
        if (!cmd_save_and_reload(&c)) {
            return;
        }
        wifi_sta_apply(c.wifi_ssid, c.wifi_pass);
        ble_svc_notify("WiFi已保存,连接中");
        return;
    }

    if (strncmp(cmd, "#key", 4) == 0) {
        char *arg = skip_spaces(cmd + 4);
        if (arg[0] == '\0') {
            ble_svc_notify("格式:#key sk-xxxx");
            return;
        }
        app_cfg_t c;
        if (cfg_load(&c) != ESP_OK) {
            cfg_set_defaults(&c);
        }
        strlcpy(c.api_key, arg, sizeof(c.api_key));
        if (!cmd_save_and_reload(&c)) {
            return;
        }
        ble_svc_notify("Key已保存");
        return;
    }

    if (strncmp(cmd, "#voice", 6) == 0) {
        char *arg = skip_spaces(cmd + 6);
        rstrip(arg);
        if (!cfg_voice_valid(arg)) {
            ble_svc_notify("音色只能是 stella 或 tide");
            return;
        }
        app_cfg_t c;
        if (cfg_load(&c) != ESP_OK) {
            cfg_set_defaults(&c);
        }
        strlcpy(c.voice, arg, sizeof(c.voice));
        if (!cmd_save_and_reload(&c)) {
            return;
        }
        notify_fmt("音色已设为%s", arg);
        return;
    }

    notify_fmt("未知命令:%s", cmd);
}

/* 串行处理配置命令，避免在 NimBLE host 任务里做 NVS/Wi-Fi 的阻塞操作 */
static void cmd_task(void *arg)
{
    (void)arg;
    char cmd[CMD_MAX];
    for (;;) {
        if (xQueueReceive(s_cmd_q, cmd, portMAX_DELAY) == pdTRUE) {
            cmd[CMD_MAX - 1] = '\0';
            handle_command(cmd);
        }
    }
}

/* ------------------------------------------------------------------ */
/* GATT 写回调                                                         */
/* ------------------------------------------------------------------ */
static int ble_gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)arg;

    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_READ_NOT_PERMITTED;
    }
    if (attr_handle != s_write_val_handle) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    uint16_t pkt_len = OS_MBUF_PKTLEN(ctxt->om);
    if (pkt_len == 0 || pkt_len >= WRITE_BUF_MAX) {
        ESP_LOGW(TAG, "【蓝牙】写入长度不合法（%u 字节）", pkt_len);
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    char buf[WRITE_BUF_MAX];
    uint16_t len = 0;
    int rc = ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf) - 1, &len);
    if (rc != 0) {
        ESP_LOGW(TAG, "【蓝牙】读取写入内容失败 rc=%d", rc);
        return BLE_ATT_ERR_UNLIKELY;
    }
    buf[len] = '\0';

    if (buf[0] == '#') {
        if (len >= CMD_MAX) {
            ble_svc_notify("命令太长");
            return 0;
        }
        if (s_cmd_q == NULL || xQueueSend(s_cmd_q, buf, 0) != pdTRUE) {
            ESP_LOGW(TAG, "【蓝牙】命令队列已满，丢弃：%.32s", buf);
            ble_svc_notify("命令太频繁,请稍后再试");
        }
        return 0;
    }

    char preview[100];
    utf8_copy_clip(preview, sizeof(preview), buf, 90);
    ESP_LOGI(TAG, "【收到】%s（%u 字节）", preview, len);

    char ack[128];
    snprintf(ack, sizeof(ack), "已收到:%s", preview);
    ble_svc_notify(ack);

    speak_feed((const uint8_t *)buf, len);
    return 0;
}

/* ------------------------------------------------------------------ */
/* 广播                                                                */
/* ------------------------------------------------------------------ */
static int set_adv_data(const uint8_t *buf, size_t len, bool scan_rsp)
{
    struct os_mbuf *data = os_msys_get_pkthdr((uint16_t)len, 0);
    if (data == NULL) {
        return BLE_HS_ENOMEM;
    }
    int rc = os_mbuf_append(data, buf, (uint16_t)len);
    if (rc != 0) {
        os_mbuf_free_chain(data);
        return rc;
    }
    rc = scan_rsp ? ble_gap_ext_adv_rsp_set_data(ADV_INSTANCE, data)
                  : ble_gap_ext_adv_set_data(ADV_INSTANCE, data);
    if (rc != 0) {
        os_mbuf_free_chain(data);
    }
    return rc;
}

static void ble_advertise(void)
{
    if (ble_gap_ext_adv_active(ADV_INSTANCE)) {
        return;
    }

    struct ble_gap_ext_adv_params params;
    memset(&params, 0, sizeof(params));
    params.connectable   = 1;
    params.scannable     = 1;
    params.legacy_pdu    = 1;
    params.own_addr_type = s_own_addr_type;
    params.primary_phy   = BLE_HCI_LE_PHY_1M;
    params.secondary_phy = BLE_HCI_LE_PHY_1M;
    params.tx_power      = 127;
    params.itvl_min      = BLE_GAP_ADV_FAST_INTERVAL1_MIN;
    params.itvl_max      = BLE_GAP_ADV_FAST_INTERVAL1_MAX;
    params.sid           = 0;

    int rc = ble_gap_ext_adv_configure(ADV_INSTANCE, &params, NULL,
                                       ble_gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】配置广播失败 rc=%d", rc);
        return;
    }

    uint8_t adv[31];
    size_t n = 0;
    const char *name = s_bt_name;
    size_t name_len = strlen(name);
    if (name_len > 24) {
        name_len = 24;      /* 31 字节广播包：3 flags + 1 type + 1 len + name */
    }
    adv[n++] = 0x02;
    adv[n++] = BLE_HS_ADV_TYPE_FLAGS;
    adv[n++] = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv[n++] = (uint8_t)(name_len + 1);
    adv[n++] = BLE_HS_ADV_TYPE_COMP_NAME;
    memcpy(&adv[n], name, name_len);
    n += name_len;

    rc = set_adv_data(adv, n, false);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】设置广播数据失败 rc=%d", rc);
        return;
    }

    uint8_t rsp[31];
    size_t m = 0;
    rsp[m++] = 0x11;
    rsp[m++] = BLE_HS_ADV_TYPE_COMP_UUIDS128;
    memcpy(&rsp[m], s_svc_uuid.value, 16);
    m += 16;
    rc = set_adv_data(rsp, m, true);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】设置扫描响应失败 rc=%d", rc);
        return;
    }

    rc = ble_gap_ext_adv_start(ADV_INSTANCE, 0, 0);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】启动广播失败 rc=%d", rc);
        return;
    }
    ESP_LOGI(TAG, "【蓝牙】正在广播，设备名 \"%s\"", s_bt_name);
}

/* ------------------------------------------------------------------ */
/* GAP 事件                                                            */
/* ------------------------------------------------------------------ */
static int ble_gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_notify_enabled = false;
            ESP_LOGI(TAG, "【蓝牙】已连接（conn_handle=%d）", s_conn_handle);
        } else {
            ESP_LOGW(TAG, "【蓝牙】连接失败 status=%d，继续广播", event->connect.status);
            ble_advertise();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "【蓝牙】已断开（reason=%d），重新广播", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_notify_enabled = false;
        s_mtu = 23;
        ble_advertise();
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_notify_val_handle) {
            s_notify_enabled = (event->subscribe.cur_notify != 0);
            ESP_LOGI(TAG, "【蓝牙】Notify 订阅：%s",
                     s_notify_enabled ? "已开启" : "已关闭");
        }
        return 0;

    case BLE_GAP_EVENT_MTU:
        s_mtu = event->mtu.value;
        ESP_LOGI(TAG, "【蓝牙】MTU 协商为 %d（单包可发 %d 字节）",
                 s_mtu, s_mtu - 3);
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ble_advertise();
        return 0;

    default:
        return 0;
    }
}

/* ------------------------------------------------------------------ */
/* 对外接口                                                            */
/* ------------------------------------------------------------------ */
esp_err_t ble_svc_init(void)
{
    app_cfg_t c;
    if (cfg_load(&c) == ESP_OK && c.bt_name[0] != '\0') {
        strlcpy(s_bt_name, c.bt_name, sizeof(s_bt_name));
    }

    int rc = ble_att_set_preferred_mtu(PREFERRED_MTU);
    if (rc != 0) {
        ESP_LOGW(TAG, "【警告】设置首选 MTU 失败 rc=%d", rc);
    }

    ble_svc_gap_init();
    ble_svc_gatt_init();

    rc = ble_svc_gap_device_name_set(s_bt_name);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】设置设备名失败 rc=%d", rc);
        return ESP_FAIL;
    }

    rc = ble_gatts_count_cfg(s_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】GATT 计数失败 rc=%d", rc);
        return ESP_FAIL;
    }
    rc = ble_gatts_add_svcs(s_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】注册 GATT 服务失败 rc=%d", rc);
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "【蓝牙】GATT 就绪：6a400001/0002/0003-b5a3-f393-e0a9-e50e24dcca9e");
    ESP_LOGI(TAG, "【蓝牙】广播名由配置决定：\"%s\"", s_bt_name);

    /* 配置命令的处理任务：只创建一次 */
    if (s_cmd_q == NULL) {
        s_cmd_q = xQueueCreate(4, CMD_MAX);
        if (s_cmd_q == NULL ||
            xTaskCreate(cmd_task, "ble_cmd", 4096, NULL, 4, NULL) != pdPASS) {
            ESP_LOGE(TAG, "【错误】创建配置命令任务失败");
            return ESP_ERR_NO_MEM;
        }
    }
    return ESP_OK;
}

void ble_svc_set_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return;
    }
    if (strcmp(name, s_bt_name) == 0) {
        return;
    }
    strlcpy(s_bt_name, name, sizeof(s_bt_name));
    ble_svc_gap_device_name_set(s_bt_name);

    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGI(TAG, "【蓝牙】广播名已更新为 \"%s\"（当前已连接，断开后生效）", s_bt_name);
        return;
    }
    if (!ble_hs_synced()) {
        ESP_LOGI(TAG, "【蓝牙】广播名已更新为 \"%s\"（协议栈未就绪，稍后广播生效）", s_bt_name);
        return;
    }

    if (ble_gap_ext_adv_active(ADV_INSTANCE)) {
        ble_gap_ext_adv_stop(ADV_INSTANCE);
    }
    ble_advertise();
    ESP_LOGI(TAG, "【蓝牙】广播名已更新并重新广播：\"%s\"", s_bt_name);
}

void ble_svc_start(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】BLE 地址初始化失败 rc=%d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "【错误】推断 BLE 地址类型失败 rc=%d", rc);
        return;
    }

    uint8_t addr[6] = {0};
    if (ble_hs_id_copy_addr(s_own_addr_type, addr, NULL) == 0) {
        ESP_LOGI(TAG, "【蓝牙】本机地址 %02X:%02X:%02X:%02X:%02X:%02X",
                 addr[5], addr[4], addr[3], addr[2], addr[1], addr[0]);
    }
    ble_advertise();
}

bool ble_svc_connected(void)
{
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE;
}

bool ble_svc_submit_cmd(const char *cmd)
{
    if (cmd == NULL || s_cmd_q == NULL) {
        return false;
    }
    size_t len = strlen(cmd);
    if (len == 0 || len >= CMD_MAX) {
        return false;
    }
    char buf[CMD_MAX];
    memcpy(buf, cmd, len + 1);
    return xQueueSend(s_cmd_q, buf, 0) == pdTRUE;
}
