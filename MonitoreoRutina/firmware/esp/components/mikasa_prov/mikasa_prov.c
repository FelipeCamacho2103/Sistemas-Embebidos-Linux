#include "mikasa_prov.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"

static const char *TAG = "MIKASA_PROV";
static const char *NVS_NS = "mikasa_cfg";

#define RESET_GPIO      GPIO_NUM_0
#define RESET_HOLD_MS   5000

static char s_ssid[33];
static char s_pass[65];
static char s_token[49];
static const char *s_node_label = "Nodo";

static const char *BRINGUP_HTML =
    "<!doctype html><html lang='es'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>MIKASA · Bring-Up</title>"
    "<style>body{font-family:system-ui,sans-serif;max-width:420px;margin:2rem auto;padding:1rem;background:#f4f5f0;color:#1b2421}"
    ".card{background:#fff;padding:1.5rem;border-radius:18px;box-shadow:0 8px 24px rgba(0,0,0,.07)}"
    "label{display:block;font-weight:700;margin-top:1rem;font-size:.88rem}"
    "input,button{width:100%;padding:.72rem;margin-top:.35rem;border-radius:10px;border:1px solid #cbd2ce;box-sizing:border-box;font-size:.95rem}"
    "button{background:#182623;color:#fff;font-weight:700;border:0;margin-top:1.4rem;cursor:pointer}</style></head>"
    "<body><div class='card'><h2>Configuración inicial MIKASA</h2>"
    "<p style='font-size:.9rem;color:#52605b'>Conecta este nodo sensor a la red Wi-Fi del hogar.</p>"
    "<form method='POST' action='/save'>"
    "<label>Nombre de red Wi-Fi (SSID)</label><input name='ssid' maxlength='32' required>"
    "<label>Contraseña Wi-Fi</label><input name='pass' type='password' maxlength='64'>"
    "<label>Token de seguridad local (opcional)</label><input name='token' maxlength='48' placeholder='Mismo token configurado en Milk-V'>"
    "<button type='submit'>Guardar y activar nodo</button></form></div></body></html>";

static void url_decode(char *dst, const char *src, size_t max_len) {
    size_t i = 0;
    while (*src && i + 1 < max_len) {
        if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            unsigned int hex = 0;
            if (sscanf(src + 1, "%2x", &hex) == 1) {
                dst[i++] = (char)hex;
                src += 3;
                continue;
            }
            dst[i++] = *src++;
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

static void form_field(const char *body, const char *key, char *out, size_t out_len) {
    out[0] = '\0';
    char pat[24];
    snprintf(pat, sizeof(pat), "%s=", key);
    const char *p = strstr(body, pat);
    if (!p) return;
    p += strlen(pat);
    char enc[192] = {0};
    size_t j = 0;
    while (*p && *p != '&' && j + 1 < sizeof(enc)) enc[j++] = *p++;
    url_decode(out, enc, out_len);
}

void mikasa_prov_factory_reset(void) {
    ESP_LOGW(TAG, "FACTORY RESET ejecutado: borrando NVS (%s)...", NVS_NS);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    vTaskDelay(pdMS_TO_TICKS(250));
    esp_restart();
}

static void reset_btn_task(void *arg) {
    uint32_t held_ms = 0;
    for (;;) {
        if (gpio_get_level(RESET_GPIO) == 0) {
            held_ms += 50;
            if (held_ms == 1000) {
                ESP_LOGW(TAG, "Boton BOOT presionado; manten 5 s para Factory Reset...");
            }
            if (held_ms >= RESET_HOLD_MS) {
                mikasa_prov_factory_reset();
            }
        } else {
            held_ms = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

bool mikasa_prov_check_auth(httpd_req_t *req) {
    if (s_token[0] == '\0') return true;
    char hdr[64] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-Mikasa-Token", hdr, sizeof(hdr)) != ESP_OK) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_sendstr(req, "{\"error\":\"Token requerido\"}");
        return false;
    }
    size_t expected_len = strlen(s_token);
    size_t got_len = strlen(hdr);
    unsigned char diff = (unsigned char)(expected_len ^ got_len);
    for (size_t i = 0; i < expected_len && i < got_len; i++) {
        diff |= (unsigned char)(s_token[i] ^ hdr[i]);
    }
    if (diff != 0) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_sendstr(req, "{\"error\":\"Token invalido\"}");
        return false;
    }
    return true;
}

static esp_err_t post_factory_reset_handler(httpd_req_t *req) {
    if (!mikasa_prov_check_auth(req)) return ESP_FAIL;
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true,\"status\":\"rebooting_to_bringup\"}");
    mikasa_prov_factory_reset();
    return ESP_OK;
}

static esp_err_t bringup_get_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, BRINGUP_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t bringup_post_save_handler(httpd_req_t *req) {
    char buf[384] = {0};
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(buf)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Formulario invalido");
        return ESP_FAIL;
    }
    int r = httpd_req_recv(req, buf, len);
    if (r <= 0) return ESP_FAIL;
    buf[r] = '\0';

    char ssid[33] = {0}, pass[65] = {0}, token[49] = {0};
    form_field(buf, "ssid", ssid, sizeof(ssid));
    form_field(buf, "pass", pass, sizeof(pass));
    form_field(buf, "token", token, sizeof(token));

    if (ssid[0] == '\0') {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "SSID obligatorio");
        return ESP_FAIL;
    }

    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open(NVS_NS, NVS_READWRITE, &h));
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_set_str(h, "token", token);
    nvs_set_u8(h, "prov", 1);
    ESP_ERROR_CHECK(nvs_commit(h));
    nvs_close(h);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req, "<h3>Guardado. Reiniciando nodo en modo operación...</h3>");
    vTaskDelay(pdMS_TO_TICKS(350));
    esp_restart();
    return ESP_OK;
}

static void sta_wifi_events(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = data;
        ESP_LOGI(TAG, "NODO %s listo en IP: " IPSTR, s_node_label, IP2STR(&ev->ip_info.ip));
    }
}

esp_err_t mikasa_prov_start(const char *node_label,
                            const char *default_ssid,
                            const char *default_pass,
                            esp_err_t (*register_endpoints_cb)(httpd_handle_t server)) {
    s_node_label = node_label ? node_label : "Nodo";

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    gpio_config_t btn = {
        .pin_bit_mask = (1ULL << RESET_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&btn));
    xTaskCreate(reset_btn_task, "factory_rst", 2048, NULL, 4, NULL);

    bool provisioned = false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t prov = 0;
        if (nvs_get_u8(h, "prov", &prov) == ESP_OK && prov == 1) {
            size_t l1 = sizeof(s_ssid), l2 = sizeof(s_pass), l3 = sizeof(s_token);
            nvs_get_str(h, "ssid", s_ssid, &l1);
            nvs_get_str(h, "pass", s_pass, &l2);
            nvs_get_str(h, "token", s_token, &l3);
            provisioned = (s_ssid[0] != '\0');
        }
        nvs_close(h);
    }

    /* Fallback a menuconfig si no se ha usado el portal web aun */
    if (!provisioned && default_ssid && default_ssid[0] != '\0') {
        strncpy(s_ssid, default_ssid, sizeof(s_ssid) - 1);
        if (default_pass) strncpy(s_pass, default_pass, sizeof(s_pass) - 1);
        provisioned = true;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));

    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server = NULL;

    if (!provisioned) {
        esp_netif_create_default_wifi_ap();
        uint8_t mac[6];
        esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
        wifi_config_t ap = {
            .ap = {.channel = 6, .max_connection = 2, .authmode = WIFI_AUTH_OPEN}
        };
        snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "MIKASA-%s-%02X%02X", s_node_label, mac[4], mac[5]);
        ap.ap.ssid_len = strlen((char *)ap.ap.ssid);
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
        ESP_ERROR_CHECK(esp_wifi_start());

        ESP_ERROR_CHECK(httpd_start(&server, &hc));
        httpd_uri_t u_get = {.uri = "/", .method = HTTP_GET, .handler = bringup_get_handler};
        httpd_uri_t u_post = {.uri = "/save", .method = HTTP_POST, .handler = bringup_post_save_handler};
        httpd_register_uri_handler(server, &u_get);
        httpd_register_uri_handler(server, &u_post);
        ESP_LOGW(TAG, "MODO BRING-UP: conectate al Wi-Fi '%s' y abre http://192.168.4.1/", ap.ap.ssid);
        return ESP_OK;
    }

    esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, sta_wifi_events, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, sta_wifi_events, NULL));

    wifi_config_t sta = {0};
    memcpy(sta.sta.ssid, s_ssid, strlen(s_ssid));
    memcpy(sta.sta.password, s_pass, strlen(s_pass));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    ESP_ERROR_CHECK(httpd_start(&server, &hc));
    httpd_uri_t u_rst = {.uri = "/factory-reset", .method = HTTP_POST, .handler = post_factory_reset_handler};
    httpd_register_uri_handler(server, &u_rst);
    if (register_endpoints_cb) {
        ESP_ERROR_CHECK(register_endpoints_cb(server));
    }
    return ESP_OK;
}
