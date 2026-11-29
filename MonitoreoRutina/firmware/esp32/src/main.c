
#include <stdio.h>
#include <inttypes.h>

#include "esp_timer.h"
#include "sensor_event.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void app_main(void)
{
    sensor_event_t event = {
        .type = SENSOR_TYPE_PIR,
        .state = false,
        .timestamp_us = 0
    };

    printf("\nSensor interface test\n");

    printf("Event size: %zu bytes\n",
           sizeof(sensor_event_t));

    while (true)
    {
        event.state = !event.state;

        event.timestamp_us = esp_timer_get_time();

        printf(
            "Sensor: %d | State: %d | Time: %" PRId64 " us\n",
            (int)event.type,
            (int)event.state,
            event.timestamp_us
        );

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
