
#include "sensor_manager.h"

#include "pir_hcsr501.h"
#include "reed_switch.h"

#include "esp_timer.h"

#include "freertos/task.h"
#include "freertos/queue.h"

#define SM_INPUT_QUEUE_LENGTH  128
#define SM_OUTPUT_QUEUE_LENGTH 256

#define SM_TASK_STACK_SIZE 4096
#define SM_TASK_PRIORITY   6


/* Private resources */

static QueueHandle_t s_input_queue = NULL;
static QueueHandle_t s_output_queue = NULL;

static bool s_initialized = false;

static sensor_status_t s_status[SM_SENSOR_COUNT];

static uint64_t s_sequence = 0;

static uint32_t s_output_dropped = 0;

static portMUX_TYPE s_lock =
    portMUX_INITIALIZER_UNLOCKED;


/* Central event processing task */

static void sensor_manager_task(void *arg)
{
    (void)arg;

    sensor_event_t event;

    while (true)
    {
        if (xQueueReceive(
                s_input_queue,
                &event,
                portMAX_DELAY
            ) != pdTRUE)
        {
            continue;
        }

        unsigned int index =
            (unsigned int)event.type;

        if (index >= SM_SENSOR_COUNT)
        {
            continue;
        }

        node_event_t output;

        portENTER_CRITICAL(&s_lock);

        sensor_status_t *status =
            &s_status[index];

        status->event_count++;

        /*
         * Protect the latest state from
         * events carrying older timestamps.
         */

        if (event.timestamp_us >=
            status->last_event_us)
        {
            status->state = event.state;

            status->last_event_us =
                event.timestamp_us;
        }

        output.sequence = ++s_sequence;
        output.event = event;

        portEXIT_CRITICAL(&s_lock);

        /*
         * Never block acquisition waiting
         * for the communication consumer.
         */

        if (xQueueSend(
                s_output_queue,
                &output,
                0
            ) != pdPASS)
        {
            portENTER_CRITICAL(&s_lock);

            s_output_dropped++;

            portEXIT_CRITICAL(&s_lock);
        }
    }
}


/* Initialize the complete sensory node */

esp_err_t sensor_manager_init(
    const sensor_manager_config_t *config)
{
    if (config == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (config->pir_gpio == config->reed_gpio ||
        config->pir_gpio == config->mic_gpio ||
        config->reed_gpio == config->mic_gpio)
    {
        return ESP_ERR_INVALID_ARG;
    }

    s_input_queue = xQueueCreate(
        SM_INPUT_QUEUE_LENGTH,
        sizeof(sensor_event_t)
    );

    if (s_input_queue == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    s_output_queue = xQueueCreate(
        SM_OUTPUT_QUEUE_LENGTH,
        sizeof(node_event_t)
    );

    if (s_output_queue == NULL)
    {
        vQueueDelete(s_input_queue);

        s_input_queue = NULL;

        return ESP_ERR_NO_MEM;
    }

    /*
     * Install the shared GPIO interrupt
     * service exactly once.
     */

    ESP_ERROR_CHECK(
        gpio_install_isr_service(0)
    );


    /* PIR configuration */

    pir_config_t pir_config = {
        .gpio = config->pir_gpio,
        .event_queue = s_input_queue
    };


    /* Reed configuration */

    reed_config_t reed_config = {
        .gpio = config->reed_gpio,
        .event_queue = s_input_queue,

        .debounce_ms =
            config->reed_debounce_ms
    };


    /* Microphone configuration */

    mic_config_t mic_config = {
        .gpio = config->mic_gpio,
        .event_queue = s_input_queue,

        .active_low =
            config->mic_active_low,

        .detection =
            config->mic_detection
    };


    /* Initialize all drivers */

    ESP_ERROR_CHECK(
        pir_init(&pir_config)
    );

    ESP_ERROR_CHECK(
        reed_init(&reed_config)
    );

    ESP_ERROR_CHECK(
        mic_init(&mic_config)
    );


    /* Obtain initial sensor states */

    bool pir_state;
    bool reed_state;
    bool mic_state;

    ESP_ERROR_CHECK(
        pir_read_status(&pir_state)
    );

    ESP_ERROR_CHECK(
        reed_read_status(&reed_state)
    );

    ESP_ERROR_CHECK(
        mic_read_status(&mic_state)
    );

    s_status[SENSOR_TYPE_PIR] =
        (sensor_status_t) {
            .state = pir_state,
            .configured = true,
            .last_event_us = -1
        };

    s_status[SENSOR_TYPE_REED] =
        (sensor_status_t) {
            .state = reed_state,
            .configured = true,
            .last_event_us = -1
        };

    s_status[SENSOR_TYPE_MICROPHONE] =
        (sensor_status_t) {
            .state = mic_state,
            .configured = true,
            .last_event_us = -1
        };

    s_sequence = 0;
    s_output_dropped = 0;


    /* Start the central consumer */

    BaseType_t result = xTaskCreate(
        sensor_manager_task,
        "sensor_manager",
        SM_TASK_STACK_SIZE,
        NULL,
        SM_TASK_PRIORITY,
        NULL
    );

    if (result != pdPASS)
    {
        /*
         * Fail-fast during node initialization.
         * Full resource rollback is deferred.
         */

        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    }


    /* Start all sensor drivers */

    ESP_ERROR_CHECK(pir_start());

    ESP_ERROR_CHECK(reed_start());

    ESP_ERROR_CHECK(mic_start());

    s_initialized = true;

    return ESP_OK;
}


/* Obtain current node status */

esp_err_t sensor_manager_get_snapshot(
    node_snapshot_t *snapshot)
{
    if (snapshot == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    *snapshot = (node_snapshot_t){0};

    /*
     * Obtain a consistent copy of the
     * manager's logical state.
     */

    portENTER_CRITICAL(&s_lock);

    snapshot->timestamp_us =
        esp_timer_get_time();

    snapshot->pir =
        s_status[SENSOR_TYPE_PIR];

    snapshot->microphone =
        s_status[SENSOR_TYPE_MICROPHONE];

    snapshot->reed =
        s_status[SENSOR_TYPE_REED];

    snapshot->total_events = s_sequence;

    snapshot->output_dropped =
        s_output_dropped;

    portEXIT_CRITICAL(&s_lock);


    /* Obtain driver diagnostics */

    snapshot->pir_dropped =
        pir_get_dropped_events();

    snapshot->reed_dropped =
        reed_get_dropped_events();

    snapshot->mic_dropped =
        mic_get_dropped_events();

    snapshot->output_pending =
        uxQueueMessagesWaiting(s_output_queue);

    esp_err_t err = mic_get_stats(
        &snapshot->mic_stats
    );

    return err;
}


/* Consume the next event for transport */

esp_err_t sensor_manager_receive_event(
    node_event_t *event,
    TickType_t timeout)
{
    if (event == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (xQueueReceive(
            s_output_queue,
            event,
            timeout
        ) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    return ESP_OK;
}
