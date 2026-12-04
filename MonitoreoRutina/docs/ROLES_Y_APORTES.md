# Reporte de Roles, Actividades y Aportes del Equipo — Proyecto MIKASA

## Integrantes del Equipo
* **Sergio González**
* **Felipe Camacho**
* **Valeria Corredor**

---

## Distribución de Responsabilidades y Aportes Técnicos

| Integrante | Rol Principal | Módulos y Componentes Desarrollados | Actividades Clave y Evidencia en el Repositorio |
| :--- | :--- | :--- | :--- |
| **Sergio González** | **Ingeniería de Sensores, Drivers, Bring-Up y Seguridad Local** | • Adquisición hardware y drivers GPIO (`main.c` en `nodo1_entrada` y `nodo3_habitacion`)<br>• Componente compartido `mikasa_prov` (`mikasa_prov.h`, `mikasa_prov.c`)<br>• Flujo de Bring-Up y Factory Reset en `mikasa.py` | • Selección, caracterización eléctrica (niveles lógicos 3.3 V / 5 V, tiempos de estabilización PIR) y desarrollo de drivers con antirrebote e interrupciones (`sound_isr`) para el sensor magnético de puerta (`D27`), detector acústico (`D26`) y PIR de presencia (`D25`).<br>• Implementación del portal cautivo SoftAP (`192.168.4.1`) y almacenamiento persistente en NVS para la puesta en marcha inicial (*Bring-Up*) sin consola.<br>• Desarrollo del mecanismo de *Factory Reset* físico (pulsación continua de 5 s en botón `BOOT` / `GPIO 0`) y remoto (`POST /factory-reset` y `--factory-reset`), además de la autenticación por token `X-Mikasa-Token`. |
| **Valeria Corredor** | **Arquitectura de Comunicaciones entre Placas (ESP32 ↔ Milk-V Duo S)** | • Conectividad Wi-Fi STA/AP en nodos ESP32<br>• Protocolos de mensajería y transporte entre nodos y unidad central (`sensor_worker`, `read_node`, comunicación Wi-Fi/MQTT)<br>• Enlace de red local en Milk-V Duo S | • Configuración de las pilas de red Wi-Fi y protocolos de transporte/mensajería (MQTT/HTTP sobre Wi-Fi) para enlazar los microcontroladores ESP32 con la SBC Milk-V Duo S.<br>• Definición de rutas de intercambio de estado (`/estado`), manejo de tiempos de espera (*timeouts*), detección de desconexión de nodos y reconexión automática ante pérdidas de señal en la red doméstica. |
| **Felipe Camacho** | **Dashboard Web, Orquestación Central y Persistencia Cloud** | • Frontend responsivo (`index.html` en `firmware/milk/` y `frontend/dashboard/`)<br>• Motor de rutinas y SQLite en `mikasa.py`<br>• Integración con Supabase (`supabase.sql`, `supabase_sender.py`) y Telegram (`aviso_telegram.py`) | • Diseño e implementación de la interfaz web de monitoreo en tiempo real, gestión de rutinas diarias y visualización de telemetría del sistema.<br>• Desarrollo del esquema relacional en SQLite (modo WAL), evaluación de ventanas de tolerancia de rutinas, sincronización bidireccional con PostgreSQL/Supabase bajo políticas RLS y despacho de alertas por Telegram. |