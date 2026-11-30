/*
 * mic.c - ES8389 板载麦克风录音（只使用 ADC 输入，不用板载 DAC/PA）
 */
#include "mic.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"

#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "es8389_codec.h"

static const char *TAG = "mic";

#define MIC_I2C_PORT        I2C_NUM_0
#define MIC_I2C_SDA         0
#define MIC_I2C_SCL         1
#define MIC_I2S_PORT        I2S_NUM_1
#define MIC_I2S_BCLK        3
#define MIC_I2S_WS          4
#define MIC_I2S_DIN         6
#define MIC_SAMPLE_RATE     16000
#define MIC_CHANNEL         2           /* ES8389 ADC 输出立体声，读左声道 */

static i2s_chan_handle_t             s_rx;
static const audio_codec_data_if_t  *s_data_if;
static const audio_codec_ctrl_if_t  *s_ctrl_if;
static const audio_codec_if_t       *s_codec_if;
static esp_codec_dev_handle_t        s_in_dev;

bool mic_ready(void)
{
    return s_in_dev != NULL;
}

esp_err_t mic_init(void)
{
    if (s_in_dev != NULL) {
        return ESP_OK;
    }

    /* I2C0：SDA=GPIO0 / SCL=GPIO1，ES8389 地址 0x20 */
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port          = MIC_I2C_PORT,
        .sda_io_num        = MIC_I2C_SDA,
        .scl_io_num        = MIC_I2C_SCL,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &bus), TAG, "I2C 初始化失败");

    /* I2S1 只收：BCLK=3 WS=4 DIN=6，codec 从模式，无 MCLK */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(MIC_I2S_PORT, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num  = 8;
    chan_cfg.dma_frame_num = 240;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, NULL, &s_rx), TAG, "新建 I2S1 RX 失败");

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(MIC_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                        I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = MIC_I2S_BCLK,
            .ws   = MIC_I2S_WS,
            .dout = I2S_GPIO_UNUSED,
            .din  = MIC_I2S_DIN,
            .invert_flags = { false, false, false },
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_rx, &std_cfg), TAG, "I2S1 初始化失败");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_rx), TAG, "I2S1 使能失败");

    audio_codec_i2c_cfg_t i2c_cfg = {
        .addr           = ES8389_CODEC_DEFAULT_ADDR,
        .bus_handle     = bus,
        .clock_speed_hz = 100000,
    };
    s_ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    ESP_RETURN_ON_FALSE(s_ctrl_if != NULL, ESP_FAIL, TAG, "创建 ES8389 I2C 控制接口失败");

    audio_codec_i2s_cfg_t i2s_cfg = {
        .port      = MIC_I2S_PORT,
        .rx_handle = s_rx,
        .tx_handle = NULL,
        .clk_src   = I2S_CLK_SRC_DEFAULT,
    };
    s_data_if = audio_codec_new_i2s_data(&i2s_cfg);
    ESP_RETURN_ON_FALSE(s_data_if != NULL, ESP_FAIL, TAG, "创建 I2S 数据接口失败");

    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();
    ESP_RETURN_ON_FALSE(gpio_if != NULL, ESP_FAIL, TAG, "创建 GPIO 接口失败");

    es8389_codec_cfg_t codec_cfg = {
        .ctrl_if = s_ctrl_if,
        .gpio_if = gpio_if,
        .sys_cfg = {
            .is_master = false,
            .no_mclk   = true,
        },
        .adc_cfg = {
            .digital_mic = false,
            .label       = "FL,FR",
        },
        .dac_cfg = {
            .ref_enable = false,
        },
        .pa_cfg = {
            .pa_pin        = -1,
            .pa_active_low = false,
        },
    };
    s_codec_if = es8389_codec_new(&codec_cfg);
    ESP_RETURN_ON_FALSE(s_codec_if != NULL, ESP_FAIL, TAG, "创建 ES8389 codec 失败");

    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN,
        .codec_if = s_codec_if,
        .data_if  = s_data_if,
    };
    s_in_dev = esp_codec_dev_new(&dev_cfg);
    ESP_RETURN_ON_FALSE(s_in_dev != NULL, ESP_FAIL, TAG, "创建录音设备失败");

    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = 16,
        .channel         = MIC_CHANNEL,
        .channel_mask    = 0x03,
        .sample_rate     = MIC_SAMPLE_RATE,
    };
    int ret = esp_codec_dev_open(s_in_dev, &fs);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "打开 ES8389 ADC 失败：%d", ret);
        s_in_dev = NULL;
        return ESP_FAIL;
    }

    /* MEMS 麦克风电平偏低，加 30dB 数字增益，ASR 才容易识别 */
    esp_codec_dev_set_in_gain(s_in_dev, 30.0f);

    ESP_LOGI(TAG, "ES8389 麦克风就绪：I2S1 BCLK=GPIO%d WS=GPIO%d DIN=GPIO%d @%dHz",
             MIC_I2S_BCLK, MIC_I2S_WS, MIC_I2S_DIN, MIC_SAMPLE_RATE);
    return ESP_OK;
}

esp_err_t mic_record(int16_t *pcm, size_t samples)
{
    if (s_in_dev == NULL || pcm == NULL || samples == 0) {
        return ESP_ERR_INVALID_STATE;
    }

    enum { FRAMES = 512 };
    int16_t tmp[FRAMES * MIC_CHANNEL];
    size_t done = 0;

    while (done < samples) {
        size_t n = samples - done;
        if (n > FRAMES) {
            n = FRAMES;
        }
        int ret = esp_codec_dev_read(s_in_dev, tmp, n * MIC_CHANNEL * sizeof(int16_t));
        if (ret != ESP_CODEC_DEV_OK) {
            ESP_LOGE(TAG, "读麦克风失败：%d", ret);
            return ESP_FAIL;
        }
        for (size_t i = 0; i < n; i++) {
            pcm[done + i] = tmp[i * MIC_CHANNEL];      /* 左声道 */
        }
        done += n;
    }
    return ESP_OK;
}
