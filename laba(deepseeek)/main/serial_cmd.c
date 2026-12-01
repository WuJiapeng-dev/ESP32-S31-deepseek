/*
 * serial_cmd.c - UART0 串口命令输入
 *
 * 只安装 RX 方向的驱动，不接管 TX：控制台日志继续由 IDF 的 UART0 输出。
 * 串口输入只是本机调试的备用入口，不依赖手机即可验证 TTS/I2S/功放。
 */
#include "serial_cmd.h"

#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"

#include "audio_out.h"
#include "ble_svc.h"
#include "cfg_store.h"
#include "ds_tts.h"
#include "mic.h"
#include "speak.h"
#include "voice.h"
#include "wifi_sta.h"

static const char *TAG = "serial";

#define UART_PORT       UART_NUM_0
#define CMD_LINE_MAX    256
#define TASK_STACK      4096
#define TASK_PRIO       4

static esp_err_t run_command(char *line)
{
    if (line[0] != '#') {
        /* 普通文字：和 BLE 收到文本走同一条播放路径 */
        ESP_LOGI(TAG, "【串口】播报：%s", line);
        speak_feed((const uint8_t *)line, strlen(line));
        return ESP_OK;
    }

    if (strcmp(line, "#test") == 0) {
        ESP_LOGI(TAG, "【串口】播放 1kHz 测试音");
        return audio_out_test_tone(1000);
    }

    if (strcmp(line, "#net") == 0) {
        ESP_LOGI(TAG, "【串口】链路自检：DNS / TCP / 443 明文探测");
        ds_net_diag();
        return ESP_OK;
    }

    if (strcmp(line, "#mic") == 0) {
        const size_t samples = 16000;      /* 1 秒 */
        int16_t *buf = malloc(samples * sizeof(int16_t));
        if (buf == NULL) {
            ESP_LOGE(TAG, "【麦克风】内存不足");
            return ESP_ERR_NO_MEM;
        }
        ESP_LOGI(TAG, "【麦克风】录音 1 秒，请对着板子说话...");
        esp_err_t err = mic_record(buf, samples);
        if (err == ESP_OK) {
            int32_t peak = 0;
            int64_t sum_abs = 0;
            for (size_t i = 0; i < samples; i++) {
                int32_t v = buf[i];
                if (v < 0) {
                    v = -v;
                }
                if (v > peak) {
                    peak = v;
                }
                sum_abs += v;
            }
            ESP_LOGI(TAG, "【麦克风】峰值=%ld 平均绝对值=%ld（说话时应明显大于静音）",
                     (long)peak, (long)(sum_abs / (int64_t)samples));
        }
        free(buf);
        return err;
    }

    if (strncmp(line, "#auto", 5) == 0) {
        char *arg = line + 5;
        while (*arg == ' ' || *arg == '\t') {
            arg++;
        }
        bool on;
        if (strcmp(arg, "off") == 0) {
            on = false;
        } else if (strcmp(arg, "on") == 0 || *arg == '\0') {
            on = true;
        } else {
            ESP_LOGW(TAG, "【自动】用法：#auto on / #auto off");
            return ESP_ERR_INVALID_ARG;
        }
        if (on && voice_is_shutdown()) {
            ESP_LOGW(TAG, "【自动】已关机，等待复位重启，不能重新开启");
            return ESP_ERR_INVALID_STATE;
        }
        voice_auto_set(on);
        ESP_LOGI(TAG, "【自动】自动对话%s", on ? "已开启" : "已暂停");
        return ESP_OK;
    }

    if (strcmp(line, "#shutdown") == 0) {
        voice_shutdown("串口 #shutdown");
        return ESP_OK;
    }

    if (strcmp(line, "#talk") == 0) {
        ESP_LOGI(TAG, "【语音】开始 3 秒录音对话");
        return voice_start_talk(3);
    }

    if (strncmp(line, "#ask", 4) == 0) {
        char *text = line + 4;
        while (*text == ' ' || *text == '\t') {
            text++;
        }
        if (*text == '\0') {
            ESP_LOGW(TAG, "【语音】用法：#ask 你好");
            return ESP_ERR_INVALID_ARG;
        }
        ESP_LOGI(TAG, "【语音】文字对话：%s", text);
        return voice_ask(text);
    }

    if (strncmp(line, "#say", 4) == 0) {
        char *text = line + 4;
        while (*text == ' ' || *text == '\t') {
            text++;
        }
        if (*text == '\0') {
            ESP_LOGW(TAG, "【串口】用法：#say 你好");
            return ESP_ERR_INVALID_ARG;
        }
        ESP_LOGI(TAG, "【串口】播报：%s", text);
        speak_feed((const uint8_t *)text, strlen(text));
        return ESP_OK;
    }

    if (strcmp(line, "#status") == 0) {
        app_cfg_t c;
        if (cfg_load(&c) != ESP_OK) {
            cfg_set_defaults(&c);
        }
        ESP_LOGI(TAG, "【状态】WiFi=%s Key=%s 音色=%s",
                 wifi_sta_connected() ? "已连接" : "未连接",
                 c.api_key[0] ? "已设置" : "未设置",
                 c.voice);
        return ESP_OK;
    }

    /* 其余 # 命令交给 BLE 同一套解析（#wifi/#key/#voice/#erase/#help） */
    if (!ble_svc_submit_cmd(line)) {
        ESP_LOGW(TAG, "【串口】命令队列忙，稍后再试");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static void serial_task(void *arg)
{
    (void)arg;
    uint8_t ch;
    char line[CMD_LINE_MAX];
    size_t n = 0;

    for (;;) {
        int r = uart_read_bytes(UART_PORT, &ch, 1, portMAX_DELAY);
        if (r != 1) {
            continue;
        }

        if (ch == '\r' || ch == '\n') {
            if (n == 0) {
                continue;       /* 串口工具常把 \r\n 发两次 */
            }
            line[n] = '\0';
            n = 0;
            run_command(line);
        } else if (ch == 0x08 || ch == 0x7F) {
            if (n > 0) {
                n--;
            }
        } else if (n < CMD_LINE_MAX - 1) {
            line[n++] = (char)ch;
        }
    }
}

esp_err_t serial_cmd_init(void)
{
    const uart_config_t cfg = {
        .baud_rate  = 115200,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_RETURN_ON_ERROR(uart_driver_install(UART_PORT, 2048, 0, 0, NULL, 0),
                        TAG, "串口驱动安装失败");
    ESP_RETURN_ON_ERROR(uart_param_config(UART_PORT, &cfg),
                        TAG, "串口参数配置失败");

    if (xTaskCreate(serial_task, "serial_cmd", TASK_STACK, NULL, TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "【错误】创建串口命令任务失败");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "【串口】本机命令已就绪：输入 #test 或 #say 你好");
    return ESP_OK;
}
