/*
 * ESP32-S31 CB V1.1 —— 手机 BLE 发文字，MAX98357 喇叭念出来
 *
 * 固定链路：
 *   手机 BLE 写 6a400002-... -> NimBLE -> speak_feed() 累积成句
 *   -> DeepSeek TTS（HTTPS，运行期配 Key）-> 24kHz/16bit 单声道 PCM
 *   -> I2S0 (BCLK=GPIO57 / LRC=GPIO56 / DIN=GPIO38 / SD=GPIO37)
 *   -> MAX98357 -> 4Ω 3W 喇叭
 *
 * 不做：配网页面、联网 AI 对话、麦克风、语音识别。
 *
 * 配置（Key 不写死，全部运行期通过手机 BLE 写入 NVS）：
 *   #wifi 路由器名称|密码
 *   #key sk-xxxx
 *   #voice stella|tide
 *   #status / #test / #erase / #help
 */
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs_flash.h"

#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#include "audio_out.h"
#include "ble_svc.h"
#include "cfg_store.h"
#include "mic.h"
#include "serial_cmd.h"
#include "speak.h"
#include "voice.h"
#include "wifi_sta.h"

static const char *TAG = "main";

/* IDF 的 NimBLE 端口不注册 store 回调，需要应用侧调用（与官方 bleprph 示例一致） */
void ble_store_config_init(void);

static void on_stack_reset(int reason)
{
    ESP_LOGW(TAG, "【蓝牙】协议栈复位，reason=%d", reason);
}

static void on_stack_sync(void)
{
    ESP_LOGI(TAG, "【蓝牙】协议栈同步完成");
    ble_svc_start();
}

static void nimble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void app_main(void)
{
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, " ESP32-S31 语音播报模块启动");
    ESP_LOGI(TAG, " 手机 BLE -> 文字 -> 云端 TTS -> MAX98357");
    ESP_LOGI(TAG, "==================================================");

    /* 运行时保留 TLS 错误日志，正常握手不再刷屏 */
    esp_log_level_set("esp-tls", ESP_LOG_WARN);

    /* 1. NVS：BLE 校准数据 + 本模块配置（Wi-Fi/Key） */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS 需要重新格式化");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    /* 2. 读配置，先打印出来，方便确认凭据到底有没有 */
    app_cfg_t cfg;
    if (cfg_load(&cfg) == ESP_OK) {
        ESP_LOGI(TAG, "【配置】Wi-Fi=%s Key=%s 音色=%s",
                 cfg.wifi_ssid[0] ? cfg.wifi_ssid : "(未设置)",
                 cfg.api_key[0] ? "(已设置)" : "(未设置)",
                 cfg.voice);
    } else {
        cfg_set_defaults(&cfg);
        ESP_LOGW(TAG, "【配置】还没有保存过任何配置");
    }

    /* 3. 音频输出：I2S + MAX98357，SD 脚拉高使能 */
    ESP_LOGI(TAG, "【音频】%s", AUDIO_OUT_DESC);
    ESP_ERROR_CHECK(audio_out_init());

    /* 3.1 板载 ES8389 + MEMS 麦克风（只开输入，放音仍走 MAX98357） */
    ESP_LOGI(TAG, "【麦克风】初始化板载 ES8389 ...");
    if (mic_init() != ESP_OK) {
        ESP_LOGW(TAG, "【麦克风】初始化失败，语音对话功能不可用");
    }

    /* 4. Wi-Fi STA：有 SSID 就尝试连接，没配也能先广播 BLE 等手机写配置 */
    ESP_ERROR_CHECK(wifi_sta_init());
    if (cfg.wifi_ssid[0] != '\0') {
        wifi_sta_apply(cfg.wifi_ssid, cfg.wifi_pass);
    }

    /* 5. 播放任务（TTS 在独立任务里跑，不阻塞 BLE） */
    ESP_ERROR_CHECK(speak_init());

    /* 5.1 串口本机测试入口：#test / #say 你好，不依赖手机 */
    ESP_ERROR_CHECK(serial_cmd_init());

    /* 5.2 语音对话：麦克风 -> ASR -> DeepSeek -> TTS */
    voice_init();
    voice_auto_start();     /* 上电自动监听，说一句答一句 */

    /* 6. NimBLE 协议栈 */
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.reset_cb        = on_stack_reset;
    ble_hs_cfg.sync_cb         = on_stack_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    ESP_ERROR_CHECK(ble_svc_init());
    ble_store_config_init();
    nimble_port_freertos_init(nimble_host_task);

    ESP_LOGI(TAG, "【就绪】手机搜索 BLE 名称 \"kskbl zdjd\" 并连接");
    ESP_LOGI(TAG, "【就绪】发普通中文即播报；配置命令用 # 开头（#help 查看）");
    ESP_LOGI(TAG, "【接线】MAX98357: VIN=5V/3V3 GND=GND BCLK=GPIO57 LRC=GPIO56 "
                  "DIN=GPIO38 SD=GPIO37");
}
