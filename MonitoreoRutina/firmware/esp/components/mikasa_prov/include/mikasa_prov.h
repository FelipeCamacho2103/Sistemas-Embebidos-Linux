#ifndef MIKASA_PROV_H
#define MIKASA_PROV_H

#include <stdbool.h>
#include "esp_err.h"
#include "esp_http_server.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Inicializa NVS, vigila el boton BOOT (GPIO 0) durante 5 s para Factory Reset,
 * y arranca el modo correspondiente:
 *  - Si no hay Wi-Fi en NVS ni en menuconfig: levanta SoftAP de Bring-Up (192.168.4.1)
 *    y bloquea hasta que el usuario guarde la configuracion y reinicie.
 *  - Si hay configuracion valida: conecta en modo STA e invoca register_endpoints_cb
 *    cuando el servidor HTTP este listo.
 */
esp_err_t mikasa_prov_start(const char *node_label,
                            const char *default_ssid,
                            const char *default_pass,
                            esp_err_t (*register_endpoints_cb)(httpd_handle_t server));

/**
 * Verifica el encabezado X-Mikasa-Token frente al token guardado en NVS.
 * Si no hay token configurado en NVS, permite el paso (compatibilidad con pruebas).
 * Si falla, responde HTTP 401 y retorna false.
 */
bool mikasa_prov_check_auth(httpd_req_t *req);

/**
 * Ejecuta Factory Reset: borra NVS ("mikasa_cfg") y reinicia la placa.
 */
void mikasa_prov_factory_reset(void);

#ifdef __cplusplus
}
#endif

#endif // MIKASA_PROV_H

