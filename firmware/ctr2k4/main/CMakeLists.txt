idf_component_register(
    SRCS "main.c" "display.c" "inputs.c" "settings.c" "net.c" "ui.c" "console_cmds.c"
         "k4proto.c" "k4link.c" "radio.c" "controls.c" "sidetone.c" "keyer.c" "settings_ui.c" "battery.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_spi esp_driver_ledc esp_driver_pcnt esp_driver_i2s esp_adc esp_app_format
                  esp_lcd esp_wifi esp_netif esp_event nvs_flash console esp_timer lwip mbedtls)
