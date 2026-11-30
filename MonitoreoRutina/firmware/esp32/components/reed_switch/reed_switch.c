
#include "reed_switch.h"

#include "esp_timer.h"
#include "sensor_event.h"
#include "freertos/task.h"

#define REED_RAW_QUEUE_LENGTH 64
#define REED_TASK_STACK_SIZE  3072
#define REED_TASK_PRIORITY    5

typedef struct
{
    bool state;
    int64_t timestamp_us;

} reed_raw_event_t;


/* Private driver resources */

static gpio_num_t s_gpio = GPIO_NUM_NC;

static QueueHandle_t s_event_queue = NULL;
static QueueHandle_t s_raw_queue = NULL;

static TaskHandle_t s_task = NULL;

static uint32_t s_debounce_ms = 20;

static bool s_initialized = false;
static bool s_started = false;
static bool s_stable_state = false;

static uint32_t s_dropped = 0;
static uint32_t s_raw_edges = 0;

static portMUX_TYPE s_lock =
    portMUX_INITIALIZER_UNLOCKED;


/* GPIO interrupt handler */

static void reed_isr(void *arg)
{
    reed_raw_event_t raw = {
        .state = gpio_get_level(s_gpio) != 0,
        .timestamp_us = esp_timer_get_time()
    };

    BaseType_t task_woken = pdFALSE;

    portENTER_CRITICAL_ISR(&s_lock);

    s_raw_edges++;

    portEXIT_CRITICAL_ISR(&s_lock);

    if (xQueueSendFromISR(
            s_raw_queue,
            &raw,
            &task_woken
        ) != pdPASS)
    {
        portENTER_CRITICAL_ISR(&s_lock);

        s_dropped++;

        portEXIT_CRITICAL_ISR(&s_lock);
    }

    if (task_woken == pdTRUE)
    {
        portYIELD_FROM_ISR();
    }
}


/* Debounce processing task */

static void reed_debounce_task(void *arg)
{
    reed_raw_event_t candidate;
    reed_raw_event_t next;

    const int64_t debounce_us =
        (int64_t)s_debounce_ms * 1000;

    while (true)
    {
        if (xQueueReceive(
                s_raw_queue,
                &candidate,
                portMAX_DELAY
            ) != pdTRUE)
        {
            continue;
        }

        while (true)
        {
            int64_t elapsed =
                esp_timer_get_time()
                - candidate.timestamp_us;

            int64_t remaining =
                debounce_us - elapsed;

            TickType_t wait_ticks = 0;

            if (remaining > 0)
            {
                wait_ticks = (TickType_t)(
                    (remaining * configTICK_RATE_HZ
                     + 999999) / 1000000
                );
            }

            if (xQueueReceive(
                    s_raw_queue,
                    &next,
                    wait_ticks
                ) == pdTRUE)
            {
                candidate = next;
                continue;
            }

            if (esp_timer_get_time()
                - candidate.timestamp_us
                < debounce_us)
            {
                continue;
            }

            bool physical_state =
                gpio_get_level(s_gpio) != 0;

            if (physical_state != candidate.state)
            {
                candidate.state = physical_state;
                candidate.timestamp_us =
                    esp_timer_get_time();

                continue;
            }

            break;
        }

        bool changed;

        portENTER_CRITICAL(&s_lock);

        changed =
            candidate.state != s_stable_state;

        if (changed)
        {
            s_stable_state = candidate.state;
        }

        portEXIT_CRITICAL(&s_lock);

        if (changed)
        {
            sensor_event_t event = {
                .type = SENSOR_TYPE_REED,
                .state = candidate.state,
                .timestamp_us =
                    candidate.timestamp_us
            };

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
    }
}


/* Initialize driver */

esp_err_t reed_init(const reed_config_t *config)
{
    if (config == NULL ||
        config->event_queue == NULL ||
        !GPIO_IS_VALID_GPIO(config->gpio) ||
        config->debounce_ms == 0 ||
        config->debounce_ms > 1000)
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
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t err = gpio_config(&io_config);

    if (err != ESP_OK)
    {
        return err;
    }

    s_raw_queue = xQueueCreate(
        REED_RAW_QUEUE_LENGTH,
        sizeof(reed_raw_event_t)
    );

    if (s_raw_queue == NULL)
    {
        gpio_reset_pin(config->gpio);

        return ESP_ERR_NO_MEM;
    }

    s_gpio = config->gpio;
    s_event_queue = config->event_queue;
    s_debounce_ms = config->debounce_ms;

    s_stable_state =
        gpio_get_level(s_gpio) != 0;

    s_dropped = 0;
    s_raw_edges = 0;

    s_initialized = true;

    return ESP_OK;
}


/* Start acquisition */

esp_err_t reed_start(void)
{
    if (!s_initialized || s_started)
    {
        return ESP_ERR_INVALID_STATE;
    }

    xQueueReset(s_raw_queue);

    portENTER_CRITICAL(&s_lock);

    s_stable_state =
        gpio_get_level(s_gpio) != 0;

    portEXIT_CRITICAL(&s_lock);

    BaseType_t result = xTaskCreate(
        reed_debounce_task,
        "reed_debounce",
        REED_TASK_STACK_SIZE,
        NULL,
        REED_TASK_PRIORITY,
        &s_task
    );

    if (result != pdPASS)
    {
        s_task = NULL;

        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = gpio_isr_handler_add(
        s_gpio,
        reed_isr,
        NULL
    );

    if (err != ESP_OK)
    {
        vTaskDelete(s_task);
        s_task = NULL;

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

        vTaskDelete(s_task);
        s_task = NULL;

        return err;
    }

    s_started = true;

    return ESP_OK;
}


/* Stop acquisition */

esp_err_t reed_stop(void)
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

    if (s_task != NULL)
    {
        vTaskDelete(s_task);
        s_task = NULL;
    }

    s_started = false;

    return ESP_OK;
}


/* Read confirmed state */

esp_err_t reed_read_status(bool *state)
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

    *state = s_stable_state;

    portEXIT_CRITICAL(&s_lock);

    return ESP_OK;
}


/* Diagnostic counters */

uint32_t reed_get_dropped_events(void)
{
    uint32_t result;

    portENTER_CRITICAL(&s_lock);

    result = s_dropped;

    portEXIT_CRITICAL(&s_lock);

    return result;
}

uint32_t reed_get_raw_edges(void)
{
    uint32_t result;

    portENTER_CRITICAL(&s_lock);

    result = s_raw_edges;

    portEXIT_CRITICAL(&s_lock);

    return result;
}


/* Release resources */

esp_err_t reed_deinit(void)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_started)
    {
        esp_err_t err = reed_stop();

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

    vQueueDelete(s_raw_queue);

    s_raw_queue = NULL;
    s_event_queue = NULL;
    s_gpio = GPIO_NUM_NC;

    s_initialized = false;

    return ESP_OK;
}
