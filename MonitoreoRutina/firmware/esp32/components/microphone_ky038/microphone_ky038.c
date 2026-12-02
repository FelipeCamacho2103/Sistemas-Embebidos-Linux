
#include "microphone_ky038.h"

#include "esp_timer.h"
#include "sensor_event.h"

#include "freertos/task.h"
#include "freertos/semphr.h"

#define MIC_TASK_STACK_SIZE 3072
#define MIC_TASK_PRIORITY   5


/* Private resources */

static gpio_num_t s_gpio = GPIO_NUM_NC;

static QueueHandle_t s_event_queue = NULL;
static TaskHandle_t s_task = NULL;

static SemaphoreHandle_t s_task_done = NULL;

static bool s_initialized = false;
static bool s_started = false;
static bool s_running = false;

static bool s_active_low = false;
static bool s_raw_state = false;
static bool s_acoustic_state = false;

static uint32_t s_activations = 0;
static uint32_t s_raw_edges = 0;
static uint32_t s_dropped = 0;

static uint64_t s_active_time_us = 0;

static int64_t s_last_update_us = 0;
static int64_t s_window_start_us = 0;

static mic_detection_config_t s_detection;
static mic_stats_t s_stats;

static portMUX_TYPE s_lock =
    portMUX_INITIALIZER_UNLOCKED;


/* Validate detection parameters */

static bool mic_valid_detection(
    const mic_detection_config_t *config)
{
    return config != NULL &&
           config->window_ms >= 20 &&
           config->window_ms <= 5000 &&
           config->min_activations > 0 &&
           config->min_duty_permille > 0 &&
           config->min_duty_permille <= 1000 &&
           config->inactive_windows > 0 &&
           config->inactive_windows <= 100;
}


/* Normalize electrical polarity */

static bool mic_read_gpio(void)
{
    bool level = gpio_get_level(s_gpio) != 0;

    return s_active_low ? !level : level;
}


/* GPIO interrupt service routine */

static void mic_isr(void *arg)
{
    (void)arg;

    portENTER_CRITICAL_ISR(&s_lock);

    int64_t now = esp_timer_get_time();

    bool state = mic_read_gpio();

    if (s_raw_state)
    {
        s_active_time_us +=
            (uint64_t)(now - s_last_update_us);
    }

    s_raw_edges++;

    if (state && !s_raw_state)
    {
        s_activations++;
    }

    s_raw_state = state;
    s_last_update_us = now;

    portEXIT_CRITICAL_ISR(&s_lock);
}


/* Obtain and reset window accumulators */

static void mic_snapshot(mic_stats_t *stats)
{
    portENTER_CRITICAL(&s_lock);

    int64_t now = esp_timer_get_time();

    if (s_raw_state)
    {
        s_active_time_us +=
            (uint64_t)(now - s_last_update_us);
    }

    *stats = (mic_stats_t) {
        .window_start_us = s_window_start_us,
        .window_end_us = now,

        .active_time_us = s_active_time_us,

        .activations = s_activations,
        .raw_edges = s_raw_edges,

        .dropped_events = s_dropped
    };

    s_activations = 0;
    s_raw_edges = 0;
    s_active_time_us = 0;

    s_last_update_us = now;
    s_window_start_us = now;

    portEXIT_CRITICAL(&s_lock);
}


/* Acoustic processing task */

static void mic_processing_task(void *arg)
{
    (void)arg;

    uint32_t inactive_count = 0;

    while (true)
    {
        mic_detection_config_t config;
        bool running;

        portENTER_CRITICAL(&s_lock);

        config = s_detection;
        running = s_running;

        portEXIT_CRITICAL(&s_lock);

        if (!running)
        {
            break;
        }

        TickType_t ticks =
            pdMS_TO_TICKS(config.window_ms);

        if (ticks == 0)
        {
            ticks = 1;
        }

        /*
         * Block until the observation period ends,
         * or until mic_stop() wakes this task.
         */

        ulTaskNotifyTake(pdTRUE, ticks);

        portENTER_CRITICAL(&s_lock);

        running = s_running;

        portEXIT_CRITICAL(&s_lock);

        if (!running)
        {
            break;
        }

        mic_stats_t stats;

        mic_snapshot(&stats);

        int64_t window_us =
            stats.window_end_us -
            stats.window_start_us;

        if (window_us <= 0)
        {
            continue;
        }

        stats.duty_permille = (uint32_t)(
            stats.active_time_us * 1000ULL /
            (uint64_t)window_us
        );

        stats.relevant =
            stats.activations >=
                config.min_activations ||

            stats.duty_permille >=
                config.min_duty_permille;

        bool previous_state;

        portENTER_CRITICAL(&s_lock);

        previous_state = s_acoustic_state;

        portEXIT_CRITICAL(&s_lock);

        bool next_state = previous_state;

        if (stats.relevant)
        {
            inactive_count = 0;
            next_state = true;
        }
        else if (previous_state)
        {
            inactive_count++;

            if (inactive_count >=
                config.inactive_windows)
            {
                next_state = false;
                inactive_count = 0;
            }
        }
        else
        {
            inactive_count = 0;
        }

        stats.acoustic_state = next_state;

        if (next_state != previous_state)
        {
            sensor_event_t event = {
                .type = SENSOR_TYPE_MICROPHONE,

                .state = next_state,

                .timestamp_us =
                    stats.window_end_us
            };

            portENTER_CRITICAL(&s_lock);

            s_acoustic_state = next_state;

            portEXIT_CRITICAL(&s_lock);

            if (xQueueSend(
                    s_event_queue,
                    &event,
                    0
                ) != pdPASS)
            {
                portENTER_CRITICAL(&s_lock);

                s_dropped++;

                portEXIT_CRITICAL(&s_lock);
            }
        }

        portENTER_CRITICAL(&s_lock);

        stats.dropped_events = s_dropped;
        s_stats = stats;

        portEXIT_CRITICAL(&s_lock);
    }

    /*
     * Cooperative shutdown:
     * notify the controlling task before exiting.
     */

    xSemaphoreGive(s_task_done);

    vTaskDelete(NULL);
}


/* Initialize microphone driver */

esp_err_t mic_init(const mic_config_t *config)
{
    if (config == NULL ||
        config->event_queue == NULL ||
        !GPIO_IS_VALID_GPIO(config->gpio) ||
        !mic_valid_detection(&config->detection))
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    gpio_config_t io_config = {
        .pin_bit_mask = 1ULL << config->gpio,

        .mode = GPIO_MODE_INPUT,

        .pull_up_en = config->active_low
            ? GPIO_PULLUP_ENABLE
            : GPIO_PULLUP_DISABLE,

        .pull_down_en = config->active_low
            ? GPIO_PULLDOWN_DISABLE
            : GPIO_PULLDOWN_ENABLE,

        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t err = gpio_config(&io_config);

    if (err != ESP_OK)
    {
        return err;
    }

    s_task_done = xSemaphoreCreateBinary();

    if (s_task_done == NULL)
    {
        gpio_reset_pin(config->gpio);

        return ESP_ERR_NO_MEM;
    }

    s_gpio = config->gpio;
    s_event_queue = config->event_queue;

    s_active_low = config->active_low;
    s_detection = config->detection;

    s_raw_state = mic_read_gpio();

    s_acoustic_state = false;

    s_activations = 0;
    s_raw_edges = 0;
    s_dropped = 0;

    s_active_time_us = 0;

    s_stats = (mic_stats_t){0};

    s_initialized = true;

    return ESP_OK;
}


/* Stop worker task cooperatively */

static void mic_stop_worker(void)
{
    portENTER_CRITICAL(&s_lock);

    s_running = false;

    portEXIT_CRITICAL(&s_lock);

    if (s_task != NULL)
    {
        xTaskNotifyGive(s_task);

        xSemaphoreTake(
            s_task_done,
            portMAX_DELAY
        );

        s_task = NULL;
    }
}


/* Start acquisition */

esp_err_t mic_start(void)
{
    if (!s_initialized || s_started)
    {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_lock);

    int64_t now = esp_timer_get_time();

    s_raw_state = mic_read_gpio();

    s_acoustic_state = false;

    s_raw_edges = 0;
    s_activations = 0;

    s_active_time_us = 0;

    s_last_update_us = now;
    s_window_start_us = now;

    s_stats = (mic_stats_t){0};

    portEXIT_CRITICAL(&s_lock);

    esp_err_t err = gpio_isr_handler_add(
        s_gpio,
        mic_isr,
        NULL
    );

    if (err != ESP_OK)
    {
        return err;
    }

    err = gpio_set_intr_type(
        s_gpio,
        GPIO_INTR_ANYEDGE
    );

    if (err == ESP_OK)
    {
        err = gpio_intr_enable(s_gpio);
    }

    if (err != ESP_OK)
    {
        gpio_intr_disable(s_gpio);
        gpio_isr_handler_remove(s_gpio);

        return err;
    }

    portENTER_CRITICAL(&s_lock);

    s_running = true;

    portEXIT_CRITICAL(&s_lock);

    BaseType_t result = xTaskCreate(
        mic_processing_task,
        "mic_processing",
        MIC_TASK_STACK_SIZE,
        NULL,
        MIC_TASK_PRIORITY,
        &s_task
    );

    if (result != pdPASS)
    {
        gpio_intr_disable(s_gpio);
        gpio_isr_handler_remove(s_gpio);

        portENTER_CRITICAL(&s_lock);

        s_running = false;

        portEXIT_CRITICAL(&s_lock);

        s_task = NULL;

        return ESP_ERR_NO_MEM;
    }

    s_started = true;

    return ESP_OK;
}


/* Stop acquisition */

esp_err_t mic_stop(void)
{
    if (!s_initialized || !s_started)
    {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = gpio_intr_disable(s_gpio);

    if (err != ESP_OK)
    {
        return err;
    }

    err = gpio_isr_handler_remove(s_gpio);

    if (err != ESP_OK)
    {
        return err;
    }

    mic_stop_worker();

    s_started = false;

    return ESP_OK;
}


/* Read logical acoustic state */

esp_err_t mic_read_status(bool *state)
{
    if (state == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_lock);

    *state = s_acoustic_state;

    portEXIT_CRITICAL(&s_lock);

    return ESP_OK;
}


/* Read latest diagnostic window */

esp_err_t mic_get_stats(mic_stats_t *stats)
{
    if (stats == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_lock);

    *stats = s_stats;

    portEXIT_CRITICAL(&s_lock);

    return ESP_OK;
}


/* Change detection parameters */

esp_err_t mic_set_detection_config(
    const mic_detection_config_t *config)
{
    if (!mic_valid_detection(config))
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_lock);

    s_detection = *config;

    portEXIT_CRITICAL(&s_lock);

    return ESP_OK;
}


/* Diagnostic counter */

uint32_t mic_get_dropped_events(void)
{
    uint32_t dropped;

    portENTER_CRITICAL(&s_lock);

    dropped = s_dropped;

    portEXIT_CRITICAL(&s_lock);

    return dropped;
}


/* Release driver resources */

esp_err_t mic_deinit(void)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_started)
    {
        esp_err_t err = mic_stop();

        if (err != ESP_OK)
        {
            return err;
        }
    }

    esp_err_t err = gpio_reset_pin(s_gpio);

    if (err != ESP_OK)
    {
        return err;
    }

    vSemaphoreDelete(s_task_done);

    s_task_done = NULL;
    s_event_queue = NULL;
    s_gpio = GPIO_NUM_NC;

    s_initialized = false;

    return ESP_OK;
}
