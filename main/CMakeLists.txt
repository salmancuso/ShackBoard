idf_component_register(
    SRCS "main.c" "board.c" "gfx.c" "settings.c" "net.c" "wx.c"
         "afont.c" "sw_theme.c" "cal_tz.c" "psk.c" "solar.c" "alerts.c" "grey.c" "feeds.c" "screen.c" "screen_task.c" "night.c"
    INCLUDE_DIRS "."
    REQUIRES esp_lcd esp_driver_i2c esp_driver_gpio esp_wifi esp_netif esp_event nvs_flash
             esp_http_client esp_http_server esp-tls mbedtls app_update json esp_timer
             esp_partition pngle)
