# Matriz de Verificación e Instrumentación — Proyecto MIKASA

## 1. Matriz de Pruebas (Unitarias, Integración, Bring-Up y Factory Reset)

| ID | Tipo de Prueba | Caso de Prueba y Criterio de Aceptación (Sí / No) | Implementador | Verificador | Herramienta de Inspección | Cumple (Sí / No) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **PV-01** | Unitaria (Hardware/Firmware) | **Lectura estable de sensor de puerta (`D27`):** Al abrir/cerrar el contacto magnético, el filtro antirrebote (5 muestras consecutivas a 10 ms) cambia `door_open` entre `0` y `1` sin rebotes espurios. | Sergio González | Valeria Corredor | Monitor serial ESP-IDF (`ESP_LOGI`) y multímetro digital | *Pendiente confirmar* |
| **PV-02** | Unitaria (Hardware/Firmware) | **Detección PIR (`D25`) y acústica (`D26`):** El PIR respeta los 60 s de estabilización (`ready=1`) y el micrófono KY-038 dispara la interrupción `sound_isr` manteniendo `sound=1` durante 1.5 s. | Sergio González | Valeria Corredor | Monitor serial ESP-IDF y osciloscopio / analizador lógico | *Pendiente confirmar* |
| **PV-03** | Unitaria (Backend Python) | **Motor de rutinas, validación de entradas y persistencia SQLite:** Ejecución de la suite automatizada de 11 pruebas (`test_mikasa.py`) cubriendo `Store`, ventanas de tolerancia, estado *no verificable* y API REST. | Felipe Camacho / Sergio González | Valeria Corredor | `python3 -m unittest test_mikasa.py` | *Pendiente confirmar* |
| **PV-04** | Integración (Comunicaciones) | **Transporte Wi-Fi/MQTT/HTTP entre ESP32 y Milk-V Duo S:** La Milk-V consulta periódicamente los nodos configurados y actualiza `live` en SQLite con latencia menor al intervalo de muestreo (`0.2 s` – `2.0 s`). | Valeria Corredor | Felipe Camacho | Logs `[Sensor]` en terminal Milk-V y `ss -tnp` | *Pendiente confirmar* |
| **PV-05** | Integración (Seguridad) | **Autenticación por token (`X-Mikasa-Token`):** Una petición `GET /estado` o `POST /factory-reset` sin token o con token erróneo es rechazada con código HTTP `401 Unauthorized`. | Sergio González | Felipe Camacho | `curl -i http://<IP_NODO>/estado` | *Pendiente confirmar* |
| **PV-06** | Integración (Cloud y Alertas) | **Sincronización Supabase (RLS) y notificación Telegram:** Las muestras se insertan en Supabase y una rutina incumplida dispara el aviso preventivo por Telegram con reintento automático ante fallo de red. | Felipe Camacho | Sergio González | Panel Supabase, Bot de Telegram y logs `[Rutina]` | *Pendiente confirmar* |
| **PV-07** | Sistema (**Bring-Up**) | **Puesta en marcha sin consola:** Un nodo recién flasheado levanta el SoftAP `MIKASA-<Zona>-XXXX`, permite guardar SSID/clave/token en `http://192.168.4.1/`, se reinicia y se conecta a la red LAN; la Milk-V completa su registro en `/bringup`. | Sergio González | Valeria Corredor | Navegador móvil/PC y monitor serial ESP32 | *Pendiente confirmar* |
| **PV-08** | Sistema (**Factory Reset**) | **Restauración de fábrica:** Mantener presionado `BOOT` (`GPIO 0`) durante 5 s borra NVS y reactiva el portal SoftAP; ejecutar `mikasa.py --factory-reset` borra SQLite y credenciales locales dejando la SBC en modo Bring-Up. | Sergio González | Felipe Camacho | Monitor serial ESP32 y verificación de archivos (`ls -la ~/.config/mikasa`) | *Pendiente confirmar* |

---

## 2. Instrumentación Soft y Justificación de Herramientas

### Métricas de Instrumentación Implementadas
El módulo `telemetry_worker` en `mikasa.py` recolecta cada 5 segundos métricas nativas directamente desde el sistema de archivos virtual del kernel Linux (`/proc`) sin instalar demonios pesados de terceros:
* **Uso de CPU (`CPU_pct`):** Calculado diferencialmente a partir de los contadores de ticks en `/proc/stat`.
* **Consumo de Memoria RAM (`RAM_pct`):** Calculado mediante `1 - (MemAvailable / MemTotal)` desde `/proc/meminfo`.
* **Tráfico de Red (`RX_kB`, `TX_kB`):** Bytes acumulados en interfaces activas (excluyendo `lo`) desde `/proc/net/dev`.
* **Disponibilidad y Uptime (`Uptime_s`, `WiFi_sensores_activos`):** Tiempo continuo de operación desde `/proc/uptime` y conteo de nodos ESP32 con respuesta válida en los últimos 5 segundos.

### Justificación Técnica del Stack y Herramientas de Inspección
1. **Firmware compilado en C nativo (ESP-IDF) vs. intérpretes (MicroPython):** Al compilar directamente en C sobre FreeRTOS, cada nodo ocupa menos de ~840 KB de Flash y mantiene determinismo en las interrupciones de hardware (`IRAM_ATTR` para el micrófono KY-038) sin pausas de recolección de basura (*garbage collection*).
2. **Orquestador en Python estándar + SQLite WAL en Milk-V Duo S:** Dado que la Milk-V Duo S cuenta con recursos acotados de RAM, evitar servidores web pesados o bases de datos cliente-servidor (como PostgreSQL local) mediante SQLite embebido y lectura directa de `/proc` mantiene el consumo de memoria del proceso por debajo de ~25 MB.
3. **Herramientas de inspección:** Se empleó `unittest` para verificación automatizada de lógica de negocio, `curl` para auditoría de encabezados HTTP y códigos de estado `401/403`, el monitor serial de ESP-IDF para depuración de particiones NVS y heap libre, y multímetro/osciloscopio para validar niveles eléctricos de sensores antes de conectarlos a los pines GPIO de 3.3 V.