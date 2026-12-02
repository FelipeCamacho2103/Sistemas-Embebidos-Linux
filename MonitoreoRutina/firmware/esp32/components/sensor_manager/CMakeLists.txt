
idf_component_register(
    SRCS "sensor_manager.c"

    INCLUDE_DIRS "include"

    REQUIRES
        sensor_common
        microphone_ky038
        esp_driver_gpio
        esp_common
        freertos

    PRIV_REQUIRES
        pir_hcsr501
        reed_switch
        esp_timer
)
