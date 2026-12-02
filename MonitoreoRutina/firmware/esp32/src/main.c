
#include <stdio.h>
#include <inttypes.h>

#include "esp_err.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sensor_manager.h"

#define PIR_GPIO  GPIO_NUM_27
#define MIC_GPIO  GPIO_NUM_26
#define REED_GPIO GPIO_NUM_25

#define REPORT_PERIOD_MS 1000

/*
 * Set the polarity used in your
 * successful individual microphone test.
 */

#define MIC_ACTIVE_LOW false

/*
 * Set to 0 to simulate a disconnected
 * communication consumer.
 */

#define CONSUME_EVENTS 1


/* Convert sensor type into a label */

static const char *sensor_name(
    sensor_type_t type)
{
    switch (type)
    {
        case SENSOR_TYPE_PIR:
            return "PIR";

        case SENSOR_TYPE_MICROPHONE:
            return "MIC";

        case SENSOR_TYPE_REED:
            return "REED";

        default:
            return "UNKNOWN";
    }
}


/* Communication test: event output */

static void print_event(
    const node_event_t *event)
{
    printf(
        "EVENT"
        " | Seq: %" PRIu64
        " | Sensor: %s"
        " | State: %d"
        " | Time: %" PRId64 " us\n",

        event->sequence,

        sensor_name(event->event.type),

        (int)event->event.state,

        event->event.timestamp_us
    );
}


/* Communication test: periodic status */

static void print_snapshot(
    const node_snapshot_t *snapshot)
{
    printf(
        "STATUS"
        " | Time: %" PRId64 " us"
        " | PIR: %d"
        " | MIC: %d"
        " | REED: %d"
        " | Total: %" PRIu64
        " | Pending: %" PRIu32 "\n",

        snapshot->timestamp_us,

        (int)snapshot->pir.state,
        (int)snapshot->microphone.state,
        (int)snapshot->reed.state,

        snapshot->total_events,
        snapshot->output_pending
    );

    printf(
        "COUNTERS"
        " | PIR: %" PRIu64
        " | MIC: %" PRIu64
        " | REED: %" PRIu64 "\n",

        snapshot->pir.event_count,
        snapshot->microphone.event_count,
        snapshot->reed.event_count
    );

    printf(
        "DROPPED"
        " | PIR: %" PRIu32
        " | MIC: %" PRIu32
        " | REED: %" PRIu32
        " | OUTPUT: %" PRIu32 "\n",

        snapshot->pir_dropped,
        snapshot->mic_dropped,
        snapshot->reed_dropped,
        snapshot->output_dropped
    );

    printf(
        "MIC_STATS"
        " | WindowEnd: %" PRId64
        " | Activations: %" PRIu32
        " | Active: %" PRIu64 " us"
        " | Duty: %" PRIu32 "/1000"
        " | Relevant: %d\n",

        snapshot->mic_stats.window_end_us,

        snapshot->mic_stats.activations,

        snapshot->mic_stats.active_time_us,

        snapshot->mic_stats.duty_permille,

        (int)snapshot->mic_stats.relevant
    );

    printf("--------------------------------\n");
}


void app_main(void)
{
    printf("\n");
    printf("Integrated sensory node test\n");

    sensor_manager_config_t config = {
        .pir_gpio = PIR_GPIO,
        .mic_gpio = MIC_GPIO,
        .reed_gpio = REED_GPIO,

        .mic_active_low = MIC_ACTIVE_LOW,

        .reed_debounce_ms = 20,

        .mic_detection = {
            .window_ms = 100,
            .min_activations = 3,
            .min_duty_permille = 50,
            .inactive_windows = 3
        }
    };

    ESP_ERROR_CHECK(
        sensor_manager_init(&config)
    );

    printf("Sensor manager initialized\n");

    printf(
        "PIR: GPIO %d"
        " | MIC: GPIO %d"
        " | REED: GPIO %d\n",

        PIR_GPIO,
        MIC_GPIO,
        REED_GPIO
    );

    printf(
        "Sensor event size: %zu bytes\n",
        sizeof(sensor_event_t)
    );

    printf(
        "Node event size: %zu bytes\n",
        sizeof(node_event_t)
    );

    printf(
        "Snapshot size: %zu bytes\n",
        sizeof(node_snapshot_t)
    );

    node_event_t event;
    node_snapshot_t snapshot;

    TickType_t last_wake =
        xTaskGetTickCount();

    while (true)
    {
        ESP_ERROR_CHECK(
            sensor_manager_get_snapshot(
                &snapshot
            )
        );

        /*
         * Process a bounded batch.
         * New events can continue arriving.
         */

        if (CONSUME_EVENTS)
        {
            uint32_t batch =
                snapshot.output_pending;

            for (uint32_t i = 0;
                 i < batch;
                 i++)
            {
                esp_err_t err =
                    sensor_manager_receive_event(
                        &event,
                        0
                    );

                if (err != ESP_OK)
                {
                    break;
                }

                print_event(&event);
            }
        }

        ESP_ERROR_CHECK(
            sensor_manager_get_snapshot(
                &snapshot
            )
        );

        print_snapshot(&snapshot);

        vTaskDelayUntil(
            &last_wake,
            pdMS_TO_TICKS(REPORT_PERIOD_MS)
        );
    }
}
