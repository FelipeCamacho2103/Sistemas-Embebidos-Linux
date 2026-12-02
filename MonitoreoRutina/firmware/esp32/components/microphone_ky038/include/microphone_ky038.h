#ifndef MICROPHONE_KY038_H
#define MICROPHONE_KY038_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"


/* Detection parameters */

typedef struct
{
    uint32_t window_ms;
    uint32_t min_activations;
    uint32_t min_duty_permille;
    uint32_t inactive_windows;

} mic_detection_config_t;


/* Hardware configuration */

typedef struct
{
    gpio_num_t gpio;
    QueueHandle_t event_queue;

    bool active_low;

    mic_detection_config_t detection;

} mic_config_t;


/* Diagnostic information */

typedef struct
{
    int64_t window_start_us;
    int64_t window_end_us;

    uint64_t active_time_us;

    uint32_t activations;
    uint32_t raw_edges;
    uint32_t duty_permille;

    bool relevant;
    bool acoustic_state;

    uint32_t dropped_events;

} mic_stats_t;


/* Public interface */

esp_err_t mic_init(const mic_config_t *config);

esp_err_t mic_start(void);

esp_err_t mic_stop(void);

esp_err_t mic_deinit(void);

esp_err_t mic_read_status(bool *state);

esp_err_t mic_get_stats(mic_stats_t *stats);

esp_err_t mic_set_detection_config(
    const mic_detection_config_t *config
);

uint32_t mic_get_dropped_events(void);

#endif
