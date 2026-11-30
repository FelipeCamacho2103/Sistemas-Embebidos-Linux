
idf_component_register(
    SRCS "reed_switch.c"
    INCLUDE_DIRS "include"
    REQUIRES
        esp_driver_gpio
        freertos
        esp_common
    PRIV_REQUIRES
        esp_timer
        sensor_common
)
