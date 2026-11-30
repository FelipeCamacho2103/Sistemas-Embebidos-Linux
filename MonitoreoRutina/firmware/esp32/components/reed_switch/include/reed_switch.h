
#ifndef REED_SWITCH_H
#define REED_SWITCH_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef struct
{
    gpio_num_t gpio;
    QueueHandle_t event_queue;
    uint32_t debounce_ms;

} reed_config_t;

esp_err_t reed_init(const reed_config_t *config);

esp_err_t reed_start(void);

esp_err_t reed_stop(void);

esp_err_t reed_read_status(bool *state);

esp_err_t reed_deinit(void);

uint32_t reed_get_dropped_events(void);

uint32_t reed_get_raw_edges(void);

#endif
