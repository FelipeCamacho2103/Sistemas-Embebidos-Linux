
#ifndef PIR_HCSR501_H
#define PIR_HCSR501_H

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

} pir_config_t;

esp_err_t pir_init(const pir_config_t *config);

esp_err_t pir_start(void);

esp_err_t pir_stop(void);

esp_err_t pir_read_status(bool *state);

esp_err_t pir_deinit(void);

uint32_t pir_get_dropped_events(void);

#endif
