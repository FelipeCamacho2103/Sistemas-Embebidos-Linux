
idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        sensor_common
        pir_hcsr501
        reed_switch
        esp_timer
        esp_driver_gpio
        freertos
)

