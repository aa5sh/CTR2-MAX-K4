idf_component_register(SRCS "probe.c"
                       PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_usb_serial_jtag esp_hw_support esp_timer)
