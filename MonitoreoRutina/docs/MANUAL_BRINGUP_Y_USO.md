# Manual de Usuario, Bring-Up y Arquitectura del Sistema MIKASA

## 1. Propósito y Descripción del Sistema
**MIKASA** (*Monitoreo Inteligente y Cuidado Autónomo en el Hogar*) es un sistema embebido distribuido orientado al seguimiento no intrusivo de rutinas diarias (como el cuidado de adultos mayores o personas que viven solas) sin utilizar cámaras ni grabación de voz.

El sistema opera bajo una arquitectura híbrida en dos niveles:
1. **Capa de Adquisición Periférica (Microcontroladores ESP32 en C / ESP-IDF):** Tres nodos inalámbricos distribuidos en puntos clave de la vivienda monitorean variables físicas binarias y exponen su estado mediante servidores HTTP ligeros protegidos por token:
   * **Nodo 1 (`Entrada`):** Sensor magnético de apertura de puerta (Reed Switch MC-38).
   * **Nodo 2 (`Bano`):** Sensor infrarrojo de presencia/paso (E18-D80NK) con conteo acumulado de activaciones.
   * **Nodo 3 (`Habitacion`):** Sensor infrarrojo pasivo de movimiento (PIR HC-SR501) combinado con detector acústico digital por umbral (KY-038).
2. **Capa de Orquestación y Almacenamiento Local (SBC Milk-V Duo S con Linux):** Centraliza el muestreo periódico de los nodos por Wi-Fi, almacena histórico en **SQLite** (modo WAL), evalúa ventanas de cumplimiento de rutinas programadas y envía alertas oportunas vía **Telegram** cuando una rutina no se cumple o pierde conectividad.
3. **Capa de Visualización Remota (Supabase + Dashboard Web):** Sincroniza lecturas y reglas con PostgreSQL en la nube (protegido con Row-Level Security) y ofrece un panel web responsivo para familiares o cuidadores.

---

## 2. Análisis de Requerimientos

### Requerimientos Funcionales
* **RF-01 (Adquisición multi-zona):** El sistema debe muestrear en tiempo real apertura de puerta, presencia en baño y movimiento/sonido en habitación con filtrado antirrebote por software.
* **RF-02 (Configuración inicial sin consola / Bring-Up):** Un usuario sin conocimientos de programación debe poder vincular los nodos a la red Wi-Fi del hogar y registrar sus direcciones en la unidad central desde un navegador web.
* **RF-03 (Restauración de fábrica / Factory Reset):** El sistema debe permitir borrar credenciales, reglas e historial local mediante una acción física o por interfaz para retornar al estado inicial de bring-up.
* **RF-04 (Gestión de rutinas diarias):** El usuario puede crear, habilitar o deshabilitar rutinas con hora objetivo (`HH:MM`) y ventana de tolerancia (10 s a 6 h).
* **RF-05 (Notificación de anomalías):** Si transcurre la ventana de tolerancia sin detección positiva, la SBC debe emitir una alerta preventiva por Telegram diferenciando entre *rutina no cumplida* y *no verificable* (fallo de red/sensor).
* **RF-06 (Instrumentación soft):** La unidad central debe monitorear continuamente uso de CPU, memoria RAM, tráfico de red (RX/TX), tiempo de actividad y disponibilidad de los nodos.

### Requerimientos No Funcionales
* **RNF-01 (Bajo consumo y huella mínima):** Firmware compilado nativamente en C sobre ESP-IDF (sin máquinas virtuales ni capas interpretadas en los nodos) y orquestador en Python estándar apoyado directamente en `/proc` y SQLite.
* **RNF-02 (Autonomía y tolerancia a fallos):** Operación continua con reconexión automática ante caídas de Wi-Fi y persistencia local en SQLite si se interrumpe el acceso a Internet.
* **RNF-03 (Seguridad y privacidad):** Autenticación mutua por token (`X-Mikasa-Token`) en la red local, almacenamiento con permisos restrictivos (`0600`) y ausencia total de captura de imágenes o audio ambiental.
* **RNF-04 (Encapsulamiento prototipo):** Carcasa física protectora con ventilación, acceso al pulsador de reset (`BOOT`), apertura para lente Fresnel del PIR y fijación mecánica segura.

---

## 3. Diagrama de Conexiones Hardware

### Tabla de Asignación de Pines (ESP32)

| Nodo | Sensor / Periférico | Pin en ESP32 | Alimentación | Acondicionamiento / Notas |
| :--- | :--- | :--- | :--- | :--- |
| **Nodo 1 (`Entrada`)** | Reed Switch MC-38 | `GPIO 4` | GND (contacto seco) | Resistencia *pull-up* interna habilitada (`GPIO_PULLUP_ENABLE`). Abierto = `1`. |
| **Nodo 2 (`Bano`)** | Infrarrojo E18-D80NK | `GPIO 27` (configurable en `Kconfig`) | 5 V (`VIN`) / GND | Salida NPN colector abierto; requiere resistencia *pull-up* a **3.3 V** (nunca conectar 5 V directo al GPIO). |
| **Nodo 3 (`Habitacion`)** | PIR HC-SR501 (Salida `OUT`) | `GPIO 27` | 5 V (`VIN`) / GND | Lógica nativa de 3.3 V en salida digital; tiempo de estabilización inicial de 60 s. |
| **Nodo 3 (`Habitacion`)** | Micrófono KY-038 (`D0`) | `GPIO 26` | 3.3 V / GND | Disparo por flanco mediante interrupción hardware (`sound_isr`); umbral ajustado por potenciómetro. |
| **Todos los Nodos** | Botón `BOOT` (Factory Reset) | `GPIO 0` | Integrado en placa | *Pull-up* interno activo; pulsación continua de **5 segundos** borra la partición NVS. |

### Unidad Central (SBC Milk-V Duo S)
* **Alimentación:** 5 V DC / 2 A mediante puerto USB-C.
* **Conectividad:** Interfaz Wi-Fi integrada conectada a la misma red LAN de los nodos ESP32 (o enlace USB RNDIS `192.168.42.1` en modo laboratorio/taller).

---

## 4. Guía de Puesta en Marcha (Bring-Up) para Usuario Final

### Paso 1: Configuración inicial de cada Nodo Sensor (ESP32)
1. Conecte el nodo sensor a la corriente eléctrica mediante su cargador USB de 5 V.
2. Si el dispositivo es nuevo o fue restaurado de fábrica, creará automáticamente una red Wi-Fi temporal abierta llamada **`MIKASA-Entrada-XXXX`** (o `MIKASA-Bano-XXXX` / `MIKASA-Habitacion-XXXX`).
3. Desde un teléfono móvil o computador, conéctese a dicha red Wi-Fi y abra en el navegador la dirección:
   `http://192.168.4.1/`
4. Complete el formulario web de configuración inicial:
   * **Nombre de red Wi-Fi (SSID):** Nombre exacto de la red Wi-Fi del hogar (banda 2.4 GHz).
   * **Contraseña Wi-Fi:** Clave de acceso de la red doméstica.
   * **Token de seguridad local:** Escriba una clave compartida (ej. `mikasa-hogar-2026`) que identificará a sus dispositivos en la red local.
5. Pulse **"Guardar y activar nodo"**. El dispositivo almacenará los datos en memoria no volátil (NVS), se reiniciará automáticamente y se conectará al Wi-Fi del hogar. Repita el proceso para los demás nodos.

### Paso 2: Configuración inicial de la Unidad Central (Milk-V Duo S)
1. Encienda la Milk-V Duo S. Al iniciar sin configuración previa, el servicio arranca en modo **Bring-Up** en `http://127.0.0.1:8081/bringup` (accesible mediante túnel local o navegador en la red configurada).
2. Ingrese las direcciones IP asignadas por su router a cada nodo (`http://<IP_NODO>/estado` o `/presencia`), el **mismo Token de seguridad local** definido en el Paso 1 y la clave de sincronización nube (si desea acceso remoto).
3. Pulse **"Guardar configuración e iniciar MIKASA"**. A partir de este momento, el sistema inicia el monitoreo autónomo 24/7.

---

## 5. Procedimiento de Factory Reset (Retorno a Bring-Up)

### En los Nodos Sensores (ESP32)
* **Método Físico (Recomendado para usuario final):** Con el nodo encendido, mantenga presionado el botón físico **`BOOT`** ubicado en el borde de la carcasa durante **5 segundos continuos** y suéltelo. El dispositivo borrará la partición NVS (`mikasa_cfg`) y se reiniciará inmediatamente volviendo a emitir su red Wi-Fi de configuración `MIKASA-<Zona>-XXXX`.
* **Método Remoto (Mantenimiento):** Enviar una petición autenticada `POST http://<IP_NODO>/factory-reset` incluyendo el encabezado `X-Mikasa-Token`.

### En la Unidad Central (Milk-V Duo S)
* **Desde la API / Interfaz:** Enviar `POST /api/factory-reset` con el cuerpo JSON `{"confirm": "RESET_MIKASA"}`.
* **Desde consola de mantenimiento:** Ejecutar `python3 mikasa.py --factory-reset`.
* Ambas acciones eliminan de forma segura la base de datos SQLite local, las credenciales de Supabase y la vinculación de Telegram, dejando la unidad lista para un nuevo proceso de Bring-Up.

---

## 6. Casos de Uso Principales
1. **Inicio de jornada matutina:** Se programa una rutina *"Despertar y salida de habitación"* a las `08:30` con tolerancia de `1800` segundos (30 min) en `Habitacion`. Si el sensor PIR detecta movimiento antes de las `09:00`, la rutina se marca como **Cumplida** sin molestar a los familiares.
2. **Omisión de actividad habitual (Alerta preventiva):** Si llega las `09:00` sin registro de movimiento y con el sensor en línea, MIKASA clasifica el evento como **No cumplida** y envía un mensaje automático por Telegram al cuidador aclarando que se trata de un aviso de seguimiento preventivo.
3. **Pérdida de conectividad o fallo eléctrico:** Si un nodo deja de responder durante la ventana de observación, el sistema no genera una falsa alarma médica, sino que reporta **No verificable** indicando interrupción del sensor o de la red.