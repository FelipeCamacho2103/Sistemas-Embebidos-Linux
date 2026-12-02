
#ifndef SENSOR_MANAGER_H
#define SENSOR_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"

#include "sensor_event.h"
#include "microphone_ky038.h"

#define SM_SENSOR_COUNT 3


/* Hardware configuration */

typedef struct
{
    gpio_num_t pir_gpio;
    gpio_num_t reed_gpio;
    gpio_num_t mic_gpio;

    bool mic_active_low;

    uint32_t reed_debounce_ms;

    mic_detection_config_t mic_detection;

} sensor_manager_config_t;


/* Individual sensor status */

typedef struct
{
    bool state;
    bool configured;

    int64_t last_event_us;

    uint64_t event_count;

} sensor_status_t;


/* Event available for communication */

typedef struct
{
    uint64_t sequence;

    sensor_event_t event;

} node_event_t;


/* Current node status */

typedef struct
{
    int64_t timestamp_us;

    sensor_status_t pir;
    sensor_status_t microphone;
    sensor_status_t reed;

    mic_stats_t mic_stats;

    uint64_t total_events;

    uint32_t pir_dropped;
    uint32_t mic_dropped;
    uint32_t reed_dropped;

    uint32_t output_dropped;
    uint32_t output_pending;

} node_snapshot_t;


/* Public interface */

esp_err_t sensor_manager_init(
    const sensor_manager_config_t *config
);

esp_err_t sensor_manager_get_snapshot(
    node_snapshot_t *snapshot
);

esp_err_t sensor_manager_receive_event(
    node_event_t *event,
    TickType_t timeout
);

#endif
