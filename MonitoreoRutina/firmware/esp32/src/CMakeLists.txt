
idf_component_register(
    SRCS "main.c"

    INCLUDE_DIRS "."

    REQUIRES
        sensor_manager
        esp_timer
        freertos
)

