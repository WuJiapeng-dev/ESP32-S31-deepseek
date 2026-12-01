idf_component_register(
    SRCS "main.c"
         "ble_svc.c"
         "cfg_store.c"
         "wifi_sta.c"
         "audio_out.c"
         "ds_tts.c"
         "speak.c"
         "serial_cmd.c"
         "mic.c"
         "voice.c"
         "log_ring.c"
         "web_api.c"
    INCLUDE_DIRS "."
    REQUIRES bt
             nvs_flash
             esp_driver_i2s
             esp_driver_gpio
             esp_driver_uart
             esp_driver_i2c
             esp_codec_dev
             esp_http_server
             esp_http_client
             esp_timer
             esp_wifi
             esp_netif
             esp_event
             mbedtls
)
