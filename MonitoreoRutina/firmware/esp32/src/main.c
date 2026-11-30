
#include <stdio.h>
#include <inttypes.h>

#include "esp_err.h"
#include "esp_timer.h"
#include "driver/gpio.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "sensor_event.h"
#include "pir_hcsr501.h"

#define PIR_GPIO GPIO_NUM_27
#define QUEUE_LENGTH 64

void app_main(void)
{
    printf("\n");
    printf("HC-SR501 driver test\n");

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

    pir_config_t config = {
        .gpio = PIR_GPIO,
        .event_queue = event_queue
    };

    ESP_ERROR_CHECK(
        pir_init(&config)
    );

    bool initial_state;

    ESP_ERROR_CHECK(
        pir_read_status(&initial_state)
    );

    int64_t initial_time = esp_timer_get_time();

    ESP_ERROR_CHECK(
        pir_start()
    );

    printf("PIR GPIO: %d\n", PIR_GPIO);

    printf(
        "Initial state: %d | Time: %" PRId64 " us\n",
        (int)initial_state,
        initial_time
    );

    printf("Waiting for PIR events...\n");

    sensor_event_t event;

    while (true)
    {
        if (xQueueReceive(
                event_queue,
                &event,
                portMAX_DELAY
            ) == pdTRUE)
        {
            printf(
                "Sensor: %d | State: %d | Time: %" PRId64
                " us | Dropped: %" PRIu32 "\n",
                (int)event.type,
                (int)event.state,
                event.timestamp_us,
                pir_get_dropped_events()
            );
        }
    }
}
