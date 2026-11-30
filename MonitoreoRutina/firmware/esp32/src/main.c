
#include <stdio.h>
#include <inttypes.h>

#include "esp_err.h"
#include "esp_timer.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "sensor_event.h"
#include "reed_switch.h"

#define REED_GPIO GPIO_NUM_25
#define QUEUE_LENGTH 64
#define REED_DEBOUNCE_MS 20

void app_main(void)
{
    printf("\n");
    printf("Reed switch driver test\n");

    QueueHandle_t event_queue = xQueueCreate(
        QUEUE_LENGTH,
        sizeof(sensor_event_t)
    );

    if (event_queue == NULL)
    {
        printf("Error creating event queue\n");
        return;
    }

    ESP_ERROR_CHECK(
        gpio_install_isr_service(0)
    );

    reed_config_t config = {
        .gpio = REED_GPIO,
        .event_queue = event_queue,
        .debounce_ms = REED_DEBOUNCE_MS
    };

    ESP_ERROR_CHECK(
        reed_init(&config)
    );

    ESP_ERROR_CHECK(
        reed_start()
    );

    bool initial_state;

    ESP_ERROR_CHECK(
        reed_read_status(&initial_state)
    );

    printf("Reed GPIO: %d\n", REED_GPIO);

    printf(
        "Debounce: %d ms\n",
        REED_DEBOUNCE_MS
    );

    printf(
        "Initial state: %d | %s | Time: %" PRId64
        " us\n",
        (int)initial_state,
        initial_state ? "OPEN" : "CLOSED",
        esp_timer_get_time()
    );

    printf("Waiting for reed events...\n");

    sensor_event_t event;

    uint32_t confirmed_events = 0;

    while (true)
    {
        if (xQueueReceive(
                event_queue,
                &event,
                portMAX_DELAY
            ) == pdTRUE)
        {
            confirmed_events++;

            int64_t processing_delay =
                esp_timer_get_time()
                - event.timestamp_us;

            printf(
                "Sensor: %d | State: %d | %s"
                " | Time: %" PRId64 " us"
                " | Raw: %" PRIu32
                " | Valid: %" PRIu32
                " | Delay: %" PRId64 " us"
                " | Dropped: %" PRIu32 "\n",

                (int)event.type,
                (int)event.state,

                event.state ? "OPEN" : "CLOSED",

                event.timestamp_us,

                reed_get_raw_edges(),

                confirmed_events,

                processing_delay,

                reed_get_dropped_events()
            );
        }
    }
}

