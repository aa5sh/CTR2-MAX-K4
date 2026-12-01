idf_component_register(
    SRCS "main.c" "display.c" "inputs.c" "settings.c" "net.c" "ui.c" "console_cmds.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_spi esp_driver_ledc esp_driver_pcnt
                  esp_lcd esp_wifi esp_netif esp_event nvs_flash console esp_timer lwip)
