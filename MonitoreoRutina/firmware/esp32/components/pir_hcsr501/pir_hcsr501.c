
#include "pir_hcsr501.h"

#include "esp_timer.h"
#include "sensor_event.h"

static gpio_num_t s_gpio = GPIO_NUM_NC;

static QueueHandle_t s_queue = NULL;

static bool s_initialized = false;
static bool s_started = false;

static uint32_t s_dropped = 0;

static portMUX_TYPE s_lock =
    portMUX_INITIALIZER_UNLOCKED;


/* GPIO interrupt service routine */

static void pir_isr(void *arg)
{
    sensor_event_t event = {
        .type = SENSOR_TYPE_PIR,
        .state = gpio_get_level(s_gpio) != 0,
        .timestamp_us = esp_timer_get_time()
    };

    BaseType_t higher_priority_task_woken = pdFALSE;

    if (xQueueSendFromISR(
            s_queue,
            &event,
            &higher_priority_task_woken
        ) != pdPASS)
    {
        portENTER_CRITICAL_ISR(&s_lock);

        s_dropped++;

        portEXIT_CRITICAL_ISR(&s_lock);
    }

    if (higher_priority_task_woken == pdTRUE)
    {
        portYIELD_FROM_ISR();
    }
}


/* Initialize GPIO */

esp_err_t pir_init(const pir_config_t *config)
{
    if (config == NULL ||
        config->event_queue == NULL ||
        !GPIO_IS_VALID_GPIO(config->gpio))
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
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t err = gpio_config(&io_config);

    if (err != ESP_OK)
    {
        return err;
    }

    s_gpio = config->gpio;
    s_queue = config->event_queue;

    s_dropped = 0;
    s_initialized = true;

    return ESP_OK;
}


/* Start event acquisition */

esp_err_t pir_start(void)
{
    if (!s_initialized || s_started)
    {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = gpio_isr_handler_add(
        s_gpio,
        pir_isr,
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

    if (err != ESP_OK)
    {
        gpio_isr_handler_remove(s_gpio);
        return err;
    }

    err = gpio_intr_enable(s_gpio);

    if (err != ESP_OK)
    {
        gpio_isr_handler_remove(s_gpio);
        return err;
    }

    s_started = true;

    return ESP_OK;
}


/* Stop event acquisition */

esp_err_t pir_stop(void)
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

    s_started = false;

    return ESP_OK;
}


/* Read current GPIO state */

esp_err_t pir_read_status(bool *state)
{
    if (state == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    *state = gpio_get_level(s_gpio) != 0;

    return ESP_OK;
}


/* Read number of discarded events */

uint32_t pir_get_dropped_events(void)
{
    uint32_t dropped;

    portENTER_CRITICAL(&s_lock);

    dropped = s_dropped;

    portEXIT_CRITICAL(&s_lock);

    return dropped;
}


/* Release GPIO resources */

esp_err_t pir_deinit(void)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_started)
    {
        esp_err_t err = pir_stop();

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

    s_gpio = GPIO_NUM_NC;
    s_queue = NULL;
    s_initialized = false;

    return ESP_OK;
}
