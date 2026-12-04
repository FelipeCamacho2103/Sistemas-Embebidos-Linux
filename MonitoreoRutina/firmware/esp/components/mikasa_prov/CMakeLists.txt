idf_component_register(
    SRCS "mikasa_prov.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash esp_driver_gpio esp_wifi esp_http_server esp_netif esp_event esp_system freertos
)
