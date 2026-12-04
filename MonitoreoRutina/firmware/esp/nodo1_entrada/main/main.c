#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "mikasa_prov.h"

static const char *TAG = "MIKASA";
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static int state_main = 0, state_sound = 0, state_ready = 0;
static TaskHandle_t sampler_task;

#if NODE_BEDROOM
#define MAIN_PIN GPIO_NUM_27
#define SOUND_PIN GPIO_NUM_26
#define NODE_NAME "Habitacion"
#else
#define MAIN_PIN GPIO_NUM_4
#define NODE_NAME "Entrada"
#endif

#if NODE_BEDROOM
static void IRAM_ATTR sound_isr(void *arg) {
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(sampler_task, &wake);
    if (wake) portYIELD_FROM_ISR();
}
#endif

static void sampler(void *arg) {
    int prev = -1, stable = 0, streak = 0, last_main = -1, last_sound = -1, last_ready = -1;
#if NODE_BEDROOM
    int64_t boot = esp_timer_get_time(), sound_until = 0;
#endif
    for (;;) {
        int raw = gpio_get_level(MAIN_PIN);
        if (raw == prev) {
            if (streak < 5) streak++;
        } else {
            prev = raw;
            streak = 1;
        }
        if (streak >= 5) stable = raw;

        int main_value = 0, sound_value = 0, ready = 0;
#if NODE_BEDROOM
        int64_t now = esp_timer_get_time();
        if (ulTaskNotifyTake(pdTRUE, 0) || gpio_get_level(SOUND_PIN) == CONFIG_MIKASA_SOUND_ACTIVE_LEVEL) {
            sound_until = now + 1500000;
        }
        sound_value = now < sound_until;
        ready = (now - boot) >= 60000000LL;
        main_value = (stable == 1);
#else
        ready = streak >= 5 || last_ready == 1;
        main_value = (stable == CONFIG_MIKASA_DOOR_OPEN_LEVEL);
#endif
        portENTER_CRITICAL(&mux);
        state_main = main_value;
        state_sound = sound_value;
        state_ready = ready;
        portEXIT_CRITICAL(&mux);

        if (main_value != last_main || sound_value != last_sound || ready != last_ready) {
            ESP_LOGI(TAG, "%s raw=%d estado=%d sonido=%d listo=%d", NODE_NAME, raw, main_value, sound_value, ready);
            last_main = main_value;
            last_sound = sound_value;
            last_ready = ready;
        }
        vTaskDelay(pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1);
    }
}

static esp_err_t estado(httpd_req_t *req) {
    if (!mikasa_prov_check_auth(req)) return ESP_FAIL;

    int m, s, r;
    char buf[160];
    portENTER_CRITICAL(&mux);
    m = state_main;
    s = state_sound;
    r = state_ready;
    portEXIT_CRITICAL(&mux);

#if NODE_BEDROOM
    snprintf(buf, sizeof(buf), "{\"node\":\"Habitacion\",\"presence\":%d,\"sound\":%d,\"ready\":%d}", m, s, r);
#else
    snprintf(buf, sizeof(buf), "{\"node\":\"Entrada\",\"door_open\":%d,\"ready\":%d}", m, r);
#endif
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t registrar_rutas(httpd_handle_t server) {
    httpd_uri_t uri = {
        .uri = "/estado",
        .method = HTTP_GET,
        .handler = estado,
        .user_ctx = NULL
    };
    return httpd_register_uri_handler(server, &uri);
}

void app_main(void) {
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << MAIN_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
#if !NODE_BEDROOM
    io.pull_up_en = GPIO_PULLUP_ENABLE;
#endif
    ESP_ERROR_CHECK(gpio_config(&io));

    if (xTaskCreate(sampler, "sample", 3072, NULL, 5, &sampler_task) != pdPASS) {
        ESP_LOGE(TAG, "No se pudo iniciar adquisición");
        return;
    }

#if NODE_BEDROOM
    gpio_config_t mic = {
        .pin_bit_mask = 1ULL << SOUND_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = CONFIG_MIKASA_SOUND_ACTIVE_LEVEL ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE
    };
    ESP_ERROR_CHECK(gpio_config(&mic));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(SOUND_PIN, sound_isr, NULL));
#endif

    ESP_ERROR_CHECK(mikasa_prov_start(NODE_NAME,
                                      CONFIG_MIKASA_WIFI_SSID,
                                      CONFIG_MIKASA_WIFI_PASSWORD,
                                      registrar_rutas));
}
