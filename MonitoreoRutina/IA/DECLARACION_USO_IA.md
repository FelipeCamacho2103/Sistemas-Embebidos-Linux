# Declaración Explícita de Uso de Inteligencia Artificial — Proyecto MIKASA

## 1. Alcance y Transparencia
En cumplimiento con las directrices del curso de Sistemas Embebidos Linux, este documento detalla de forma explícita los momentos, herramientas, mecanismos de interacción y métodos de verificación empleados por **Sergio González** durante el desarrollo de sus módulos del sistema **MIKASA**.

---

## 2. Resumen de Herramientas y Momentos de Intervención

| Etapa del Proyecto | Herramienta IA | Propósito / Mecanismo de Uso | Resultado Obtenido | Verificación Técnica Aplicada |
| :--- | :--- | :--- | :--- | :--- |
| **1. Diseño de Sensores y Drivers ESP32** | ChatGPT / Gemini | Consulta de hojas de datos, configuración de registros GPIO en ESP-IDF, manejo de interrupciones por flanco (`IRAM_ATTR`) y filtrado antirrebote por software. | Código base de adquisición (`sampler`) para contacto magnético (`D27`), PIR (`D25`) y micrófono KY-038 (`D26`). | Medición eléctrica con multímetro en pines de salida (confirmando 3.3 V seguros hacia GPIO), pruebas de disparo físico y monitoreo de logs seriales sin rebotes falsos. |
| **2. Refactorización a ESP-IDF Nativo y Compilación** | Gemini | Resolución de conflictos entre PlatformIO y CMake/Ninja de ESP-IDF v6.1, y configuración de dependencias (`REQUIRES`) en `CMakeLists.txt`. | Compilación limpia de imágenes independientes (`nodo1_entrada.bin` y `nodo3_habitacion.bin`). | Ejecución directa de `cmake --build build` comprobando generación exitosa de binarios y márgenes libres en partición Flash. |
| **3. Implementación de Bring-Up, Factory Reset y Seguridad** | Gemini | Diseño e integración del componente reutilizable `mikasa_prov` (portal cautivo SoftAP + NVS + botón `BOOT` 5 s + `X-Mikasa-Token`) y extensión del modo `--bringup` / `--factory-reset` en `mikasa.py`. | Sistema completo de aprovisionamiento sin terminal y restauración de fábrica en nodos ESP32 y Milk-V Duo S. | Ejecución de suite de pruebas unitarias (`python3 -m unittest test_mikasa.py`), pruebas de acceso HTTP con y sin token (`curl`), y borrado real de NVS/SQLite. |

---

## 3. Ejemplos Representativos de Interacción (Prompt → Respuesta → Verificación)

### Ejemplo A: Integración de Bring-Up y Factory Reset en los nodos ESP32
* **Consulta realizada (Prompt):**  
  *"Estoy tratando de colocar los archivos del componente `mikasa_prov` en `firmware/esp/`. Avancé hasta colocar la línea `EXTRA_COMPONENT_DIRS` en los `CMakeLists.txt` de cada nodo, pero no he cambiado los `main.c` para evitar errores. ¿Puedes pasarme los `main.c` corregidos conservando la lectura de los sensores?"*
* **Respuesta / Aporte de la IA:**  
  Entregó la integración completa en `main.c` preservando la tarea FreeRTOS `sampler` y la interrupción `sound_isr`, añadiendo la validación de encabezado HTTP `mikasa_prov_check_auth(req)` antes de responder `/estado` y reemplazando la inicialización estática de Wi-Fi por `mikasa_prov_start(...)`.
* **Cómo se verificó y ajustó manualmente:**  
  1. Se ajustaron manualmente las macros de pines (`MAIN_PIN` y `SOUND_PIN`) para que coincidieran con el cableado físico real (`GPIO_NUM_27` para puerta, `GPIO_NUM_25` para PIR y `GPIO_NUM_26` para micrófono).
  2. Se corrigió el `main/CMakeLists.txt` declarando `REQUIRES esp_driver_gpio esp_http_server esp_timer mikasa_prov` hasta lograr la compilación limpia con Ninja.

### Ejemplo B: Depuración de pruebas unitarias tras añadir Bring-Up en `mikasa.py`
* **Consulta realizada (Prompt):**  
  Tras integrar el modo `--bringup` y `--factory-reset` en `mikasa.py`, se reportó el error `http.client.RemoteDisconnected` al ejecutar `python3 -m unittest test_mikasa.py` en `test_dashboard_api`.
* **Respuesta / Aporte de la IA:**  
  Identificó que `test_mikasa.py` instancia directamente la clase `Server` sin pasar por `main()`, por lo que faltaban los atributos de clase por defecto `bringup_mode = False`, `cfg_path` y `db_path`.
* **Cómo se verificó:**  
  Se añadieron los atributos por defecto en `class Server` y se re-ejecutó `python3 -m unittest test_mikasa.py`, confirmando el paso exitoso de las 11 pruebas unitarias (`Ran 11 tests ... OK`).