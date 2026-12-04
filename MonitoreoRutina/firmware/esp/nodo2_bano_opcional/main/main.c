#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "sdkconfig.h"
#include "mikasa_prov.h"

static const char *TAG = "MIKASA";
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static int active = 0, ready = 0;
static unsigned long count = 0;

static void sampler(void *arg) {
    int prev = -1, streak = 0, last = -1;
    for (;;) {
        int raw = gpio_get_level(CONFIG_MIKASA_E18_GPIO);
        if (raw == prev) {
            if (streak < 5) streak++;
        } else {
            prev = raw;
            streak = 1;
        }
        if (streak >= 5) {
            int v = (raw == CONFIG_MIKASA_E18_ACTIVE_LEVEL);
            if (v != last) {
                portENTER_CRITICAL(&mux);
                if (last == 0 && v == 1) count++;
                active = v;
                ready = 1;
                unsigned long n = count;
                portEXIT_CRITICAL(&mux);
                ESP_LOGI(TAG, "Bano raw=%d presencia=%d entradas=%lu", raw, v, n);
                last = v;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1);
    }
}

static esp_err_t presencia(httpd_req_t *req) {
    if (!mikasa_prov_check_auth(req)) return ESP_FAIL;

    int v, r;
    unsigned long n;
    char buf[128];
    portENTER_CRITICAL(&mux);
    v = active;
    r = ready;
    n = count;
    portEXIT_CRITICAL(&mux);

    if (!r) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "Inicializando");
    }
    snprintf(buf, sizeof(buf), "zona=bano presencia=%s entradas=%lu", v ? "DETECTADA" : "LIBRE", n);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t registrar_rutas(httpd_handle_t server) {
    httpd_uri_t uri = {
        .uri = "/presencia",
        .method = HTTP_GET,
        .handler = presencia,
        .user_ctx = NULL
    };
    return httpd_register_uri_handler(server, &uri);
}

void app_main(void) {
#if !defined(CONFIG_MIKASA_E18_WIRING_CONFIRMED)
    ESP_LOGE(TAG, "Confirme el GPIO y los niveles electricos en menuconfig antes de usar E18");
    return;
#endif
    if (!GPIO_IS_VALID_GPIO(CONFIG_MIKASA_E18_GPIO)) {
        ESP_LOGE(TAG, "GPIO no valido");
        return;
    }
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_MIKASA_E18_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    if (xTaskCreate(sampler, "sample", 3072, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "No se pudo iniciar adquisicion");
        return;
    }

    ESP_ERROR_CHECK(mikasa_prov_start("Bano",
                                      CONFIG_MIKASA_WIFI_SSID,
                                      CONFIG_MIKASA_WIFI_PASSWORD,
                                      registrar_rutas));
}
