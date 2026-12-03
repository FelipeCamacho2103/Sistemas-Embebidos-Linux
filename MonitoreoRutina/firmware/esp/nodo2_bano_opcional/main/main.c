#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_attr.h"
#include "esp_netif_ip_addr.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG="MIKASA";
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static int active=0, ready=0;
static unsigned long count=0;
static void sampler(void *arg) {
    int prev=-1, streak=0, last=-1;
    for (;;) {
        int raw=gpio_get_level(CONFIG_MIKASA_E18_GPIO);
        if(raw==prev){if(streak<5)streak++;}else{prev=raw;streak=1;}
        if(streak>=5){
            int v=(raw==CONFIG_MIKASA_E18_ACTIVE_LEVEL);
            if(v!=last){
                portENTER_CRITICAL(&mux);
                if(last==0 && v==1)count++;
                active=v;ready=1;
                unsigned long n=count;
                portEXIT_CRITICAL(&mux);
                ESP_LOGI(TAG,"Bano raw=%d presencia=%d entradas=%lu",raw,v,n);
                last=v;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10)>0?pdMS_TO_TICKS(10):1);
    }
}
static esp_err_t presencia(httpd_req_t *req){
    int v,r; unsigned long n; char buf[128];
    portENTER_CRITICAL(&mux);v=active;r=ready;n=count;portEXIT_CRITICAL(&mux);
    if(!r){httpd_resp_set_status(req,"503 Service Unavailable");return httpd_resp_sendstr(req,"Inicializando");}
    snprintf(buf,sizeof(buf),"zona=bano presencia=%s entradas=%lu",v?"DETECTADA":"LIBRE",n);
    httpd_resp_set_type(req,"text/plain");httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req,buf);
}
static void wifi_events(void *arg, esp_event_base_t base,int32_t id,void *data) {
    if(base==WIFI_EVENT && (id==WIFI_EVENT_STA_START || id==WIFI_EVENT_STA_DISCONNECTED)) {
        esp_err_t e=esp_wifi_connect(); if(e!=ESP_OK) ESP_LOGW(TAG,"wifi connect: %s",esp_err_to_name(e));
    } else if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev=data;
        ESP_LOGI(TAG,"NODO %s: http://" IPSTR "/presencia","Bano",IP2STR(&ev->ip_info.ip));
    }
}
void app_main(void){
#if !defined(CONFIG_MIKASA_E18_WIRING_CONFIRMED)
    ESP_LOGE(TAG,"Confirme el GPIO y los niveles electricos en menuconfig antes de usar E18");return;
#endif
    esp_err_t err=nvs_flash_init();
    if(err==ESP_ERR_NVS_NO_FREE_PAGES || err==ESP_ERR_NVS_NEW_VERSION_FOUND){ESP_ERROR_CHECK(nvs_flash_erase());err=nvs_flash_init();}
    ESP_ERROR_CHECK(err);
    if(!GPIO_IS_VALID_GPIO(CONFIG_MIKASA_E18_GPIO)){ESP_LOGE(TAG,"GPIO no valido");return;}
    gpio_config_t io={.pin_bit_mask=1ULL<<CONFIG_MIKASA_E18_GPIO,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_DISABLE,.intr_type=GPIO_INTR_DISABLE};
    ESP_ERROR_CHECK(gpio_config(&io));
    if(xTaskCreate(sampler,"sample",3072,NULL,5,NULL)!=pdPASS){ESP_LOGE(TAG,"No se pudo iniciar adquisicion");return;}
    ESP_ERROR_CHECK(esp_netif_init());ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_events,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_events,NULL));
    wifi_config_t cfg={0};
    if(strlen(CONFIG_MIKASA_WIFI_SSID)>=sizeof(cfg.sta.ssid) || strlen(CONFIG_MIKASA_WIFI_PASSWORD)>=sizeof(cfg.sta.password) || !strlen(CONFIG_MIKASA_WIFI_SSID)){ESP_LOGE(TAG,"SSID/clave no válidos: revise menuconfig");return;}
    memcpy(cfg.sta.ssid,CONFIG_MIKASA_WIFI_SSID,strlen(CONFIG_MIKASA_WIFI_SSID));
    memcpy(cfg.sta.password,CONFIG_MIKASA_WIFI_PASSWORD,strlen(CONFIG_MIKASA_WIFI_PASSWORD));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg));ESP_ERROR_CHECK(esp_wifi_start());ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    httpd_config_t hc=HTTPD_DEFAULT_CONFIG();httpd_handle_t server=NULL;
    ESP_ERROR_CHECK(httpd_start(&server,&hc));httpd_uri_t uri={.uri="/presencia",.method=HTTP_GET,.handler=presencia,.user_ctx=NULL};ESP_ERROR_CHECK(httpd_register_uri_handler(server,&uri));
}
