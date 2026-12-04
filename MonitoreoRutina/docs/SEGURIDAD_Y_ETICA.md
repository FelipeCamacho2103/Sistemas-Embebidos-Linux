# Análisis de Ciberseguridad y Consideraciones Éticas — Proyecto MIKASA

## 1. Arquitectura de Ciberseguridad Implementada

Dado que MIKASA opera dentro de un entorno doméstico sensible y procesa patrones de presencia humana, el diseño incorpora controles de seguridad por capas desde el hardware hasta la nube:

| Superficie de Ataque | Riesgo Identificado | Control Técnico Implementado en MIKASA |
| :--- | :--- | :--- |
| **Red Wi-Fi Local (Nodos ESP32)** | Lectura no autorizada del estado de ocupación del hogar o ejecución maliciosa de *factory reset* desde otro dispositivo en la LAN. | Autenticación mediante encabezado **`X-Mikasa-Token`** validado con comparación en tiempo constante (`mikasa_prov_check_auth`) en todos los endpoints (`/estado`, `/presencia`, `/factory-reset`). |
| **Almacenamiento en Microcontrolador** | Exposición de credenciales Wi-Fi en el código fuente público de GitHub. | Aprovisionamiento dinámico en partición **NVS** (`mikasa_cfg`) durante el Bring-Up; cero credenciales quemadas en el repositorio. |
| **Unidad Central (Milk-V Duo S)** | Acceso no autorizado a la API de control local o lectura de archivos de configuración por otros procesos. | Servidor HTTP restringido exclusivamente a interfaz *loopback* (`127.0.0.1`), validación estricta de cabeceras `Host` y `Origin` (protección CSRF), `umask 0o077` y permisos `0600` sobre SQLite y `config.json`. |
| **Base de Datos en la Nube (Supabase)** | Modificación o lectura cruzada de rutinas y telemetría por usuarios anónimos. | Políticas **Row-Level Security (RLS)** activas en PostgreSQL (`supabase.sql`), donde solo usuarios autenticados (`authenticated`) pueden consultar/gestionar rutinas y únicamente la clave de servicio controlada en la SBC inserta lecturas. |
| **Frontend Web (Dashboard)** | Robo de sesión mediante XSS en `localStorage`. | Persistencia de sesión configurada en memoria (`sessionStorage` / `persistSession: false` en `index.html`) y sanitización de texto renderizado (`escapeHtml`). |

---

## 2. Planteamiento Ético: Vigilancia vs. Autonomía en el Hogar

### Dilema Ético Central
El monitoreo remoto de personas mayores o en situación de vulnerabilidad plantea una tensión directa entre dos principios bioéticos y de ingeniería:
* **Beneficencia y seguridad:** Detectar oportunamente caídas, desorientación o inactividad prolongada permite intervenir a tiempo y brinda tranquilidad a los familiares.
* **Autonomía, dignidad y privacidad:** Instalar sistemas de vigilancia continua dentro del dormitorio o el baño de una persona puede percibirse como una invasión a su intimidad, infantilización o pérdida de control sobre su propio espacio vital.

### Decisiones de Diseño Ético Adoptadas en MIKASA
1. **Minimización de datos por diseño (*Privacy by Design*):** Se descartó explícitamente el uso de cámaras IP o micrófonos de grabación continua. Los sensores utilizados (magnético en puerta, PIR de movimiento, infrarrojo puntual y detector acústico binario por umbral) únicamente transmiten estados lógicos (`0` o `1`) sin capturar rostros, conversaciones ni identidad biométrica.
2. **Consentimiento informado y transparencia física:** El prototipo incorpora carcasas visibles e indicadores LED propios de las placas que evidencian cuándo el dispositivo está encendido y operando, evitando el monitoreo encubierto.
3. **Derecho a la desconexión y control local (Factory Reset):** Tanto la persona monitoreada como su cuidador pueden restablecer físicamente cualquier nodo en 5 segundos mediante el botón `BOOT` o desactivar rutinas específicas en cualquier momento, devolviendo el control total al residente.
4. **Claridad en el alcance clínico (No sustitución médica):** Todas las notificaciones emitidas por Telegram incluyen explícitamente la leyenda *"Es un aviso de seguimiento, no una emergencia confirmada"*, evitando que los cuidadores deleguen responsabilidades médicas críticas exclusivamente en un sistema IoT doméstico o que sufran fatiga por falsas alarmas.