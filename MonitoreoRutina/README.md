# MIKASA — guía técnica de reproducción (versión rápida)

**Propósito:** monitorear actividad doméstica y verificar rutinas diarias configuradas por un usuario autorizado, notificando incumplimientos o falta de datos por Telegram. No es un sistema certificado de emergencia ni demuestra la ubicación exacta de una persona.

## 1. Arquitectura y antecedentes

Tres ESP32 ejecutan firmware C/ESP-IDF; la Milk-V Duo S (Debian) consulta sus endpoints HTTP por Wi-Fi. `mikasa.py` adquiere datos concurrentemente, guarda muestras y reglas en SQLite, evalúa horarios en UTC-5, mide recursos de Linux y comunica con Supabase y Telegram. El navegador público aloja únicamente HTML/CSS/JS en Netlify: lee `lecturas` y crea/desactiva `rutinas` en Supabase con Auth. La Milk descarga las reglas y las evalúa aun sin navegador abierto. No hay agente independiente ni se necesita `http.server`. El servidor integrado queda en loopback 127.0.0.1:8081.

Partimos de los ZIP `MIKASA_Publico.zip` (versión autenticada) y `MIKASA_3_Nodos.zip` (firmwares Entrada/Habitación). El E18 ya funcionó con el endpoint `/presencia`; no se recibió su fuente original ni su GPIO. El firmware opcional `nodo2_bano_opcional` se escribió para reproducir ese protocolo si se parte de una placa vacía: no sustituir el que funciona sin necesidad. No fue compilado en ESP-IDF ni probado en hardware.

### Mejora de velocidad aplicada

| Operación | Antes | Ahora |
|---|---:|---:|
| Consulta por ESP32 | 0.5 s | 0.2 s |
| Pausa tras POST Supabase | 4 s | 1 s |
| Consulta navegador | 2 s | 0.5 s |
| Pausa tras sincronización de rutinas | 5 s | 2 s |
| Evaluación local | 0.5 s | 0.5 s |
| Telemetría | 5 s | 5 s |

La suma nominal de intervalos de lectura/publicación/consulta baja de 6.5 a 1.7 s; no es una cota real: hay latencia Wi-Fi/TLS, consultas bloqueadas y tiempos físicos. Las consultas a los nodos son independientes. El POST conserva snapshots; las activaciones breves pueden perderse en el historial remoto. A cuatro filas por lote y una pausa de 1 s, el techo teórico es 345600 filas/día, y una pestaña a 500 ms puede hacer hasta 172800 consultas/día (sin incluir latencias). Modo rápido para pruebas; medir recursos y cuotas antes de operación permanente. Para producción conviene eventos, heartbeat, retención y Realtime; no implementados aquí. La rutina local usa muestras, no necesita que el evento llegue al dashboard.

## 2. Materiales y conexiones (apagado)

- Milk-V Duo S con Debian instalado, alimentación adecuada, red Wi-Fi y enlace USB/SSH.
- Dos ESP32-WROOM y una ESP32-S3 N16R8; cables USB de datos, fuentes y red Wi-Fi 2.4 GHz.
- Nodo Entrada: MC-38 entre GPIO4 y GND. Pull-up interno; normalmente imán cerca = 0/cerrado, separado = 1/abierto; verificar.
- Nodo Baño: E18-D80NK conectado a ESP32-S3 según el montaje que ya funcionó. Confirmar tensión de alimentación de la variante y GPIO real. Compartir GND; la salida a GPIO no debe superar 3.3 V nominales. Si salida NPN colector abierto confirmada, usar pull-up externo de 4.7–10 kΩ a 3.3 V (no a 5 V); si no, acondicionar el nivel según medición/datasheet. No aplicar 5 V a GPIO. No se conoce el pin original; en firmware opcional GPIO4 es solo valor de ejemplo configurable y requiere confirmación explícita. Evitar pines reservados para flash/PSRAM, USB o arranque según placa.
- Nodo Habitación, shield WROOM: micrófono G→GND, +→3.3 V, D0→GPIO26; HC-SR501 GND→GND, VCC→5 V, OUT→GPIO27. Verificar salida a 3.3 V nominal antes de conectar. PIR se estabiliza 60 s. Ajustar potenciómetros; D0 del micrófono es un umbral binario, no audio/decibelios. No es el INMP441.

| Nodo | Última IP conocida | Endpoint | Campos |
|---|---|---|---|
| Entrada | 192.168.0.165 | /estado | door_open, ready, node=Entrada |
| Bano | 192.168.0.162 | /presencia | zona=..., presencia=LIBRE/DETECTADA, entradas=N |
| Habitacion | 192.168.0.166 | /estado | presence, sound, ready, node=Habitacion |

IPs obtenidas anteriormente por DHCP, no garantizadas. Reservarlas en el router si se puede. Los nombres sin tildes son los identificadores técnicos. E18 cuenta activaciones, no dirección de paso; PIR detecta movimiento, no presencia inmóvil; contacto detecta puerta abierta, no entrada/salida de persona.

## 3. Preparar el portátil Debian

En terminal del portátil:

```bash
cd ~/Downloads
unzip MIKASA_Guia_Rapida.zip
cd MIKASA_Guia_Rapida
```

Si ESP-IDF 5.5.x ya existe, no reinstalar. En Fish entrar a Bash (`bash`); en Bash ejecutar:

```bash
source ~/esp/esp-idf/export.sh
idf.py --version
```

Si falta, instalación típica (consultar guía oficial y espacio disponible):

```bash
sudo apt update
sudo apt install git wget flex bison gperf python3 python3-pip python3-venv cmake ninja-build ccache libffi-dev libssl-dev dfu-util libusb-1.0-0
mkdir -p ~/esp
cd ~/esp
git clone -b v5.5.2 --recursive https://github.com/espressif/esp-idf.git
cd esp-idf
./install.sh esp32,esp32s3
source ./export.sh
idf.py --version
```

Si el usuario no tiene permisos sobre el dispositivo serial, comprobar grupo del dispositivo (`ls -l /dev/ttyUSB0`), añadir a dialout si corresponde (`sudo usermod -aG dialout "$USER"`), cerrar sesión y volver a entrar. No usar sudo para compilar. Revisar espacio con `df -h ~`.

## 4. Programar nodos con ESP-IDF

Conectar solo una ESP32 por vez. Identificar el puerto con `ls /dev/ttyUSB* /dev/ttyACM* 2>/dev/null` o `ls /dev/serial/by-id/`. Sustituir `/dev/ttyUSB0` según resultado. `Ctrl+]` sale del monitor, la placa sigue ejecutando el firmware.

### 4.1 Entrada

```bash
cd ~/Downloads/MIKASA_Guia_Rapida/firmware/nodo1_entrada
idf.py set-target esp32
idf.py menuconfig
```

En MIKASA - Configuracion del nodo: SSID y clave Wi-Fi de la red (antes ISIA-Lab); GPIO4 puerta abierta = 1 inicialmente. Guardar. No publicar sdkconfig con contraseña.

```bash
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

Anotar IP del log `NODO Entrada`. Acercar/separar imán y verificar `estado=0/1`. Si invertido, cambiar nivel en menuconfig, recompilar y flashear.

### 4.2 Baño

Si la ESP32-S3 ya devuelve `/presencia`, conservar el firmware. Si se parte de cero, usar el código opcional (no compilado todavía), tras confirmar cableado y nivel eléctrico:

```bash
cd ~/Downloads/MIKASA_Guia_Rapida/firmware/nodo2_bano_opcional
idf.py set-target esp32s3
idf.py menuconfig
```

Configurar Wi-Fi, GPIO real, nivel activo (0/1 según medida), marcar confirmación del cableado y nivel seguro. El firmware no arranca si no se confirma. No se requiere PSRAM para esta aplicación; conservar ajustes de flash compatibles con la placa. Usar puerto real (ejemplo ttyACM0):

```bash
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

Endpoint de ejemplo `zona=bano presencia=DETECTADA entradas=3`. Contador de RAM reinicia al apagar; cuenta transiciones estables de libre a detectada. Confirmar polaridad en banco. No asumir que GPIO4 era el pin del montaje anterior.

### 4.3 Habitación

```bash
cd ~/Downloads/MIKASA_Guia_Rapida/firmware/nodo3_habitacion
idf.py set-target esp32
idf.py menuconfig
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

Configurar Wi-Fi y nivel activo del sonido GPIO26 (0 inicial). Esperar 60 s. Probar movimiento PIR y palmada. El firmware retiene el evento acústico 1.5 s. Anotar IP. Ajustar umbral del micrófono y tiempo del PIR; no son parámetros de velocidad de Internet.

## 5. Preparar Milk-V y verificar enlaces

Desde portátil:

```bash
ssh debian@10.42.0.1
```

Si esta IP cambió, descubrir la interfaz USB con `ip -4 addr` e `ip route` en portátil y revisar documentación del montaje. No se incluye instalación de imagen Debian desde cero: se presupone la Milk operativa, SSH habilitado y NetworkManager si se usan estos comandos.

Dentro de Milk:

```bash
python3 --version
nmcli device status
sudo nmcli --ask device wifi connect ISIA-Lab
ip -4 addr show wlan0
ip route
 date -Is
```

El comando de conexión solo si falta Wi-Fi; adaptar SSID. Verificar reloj con `timedatectl status` si existe; sincronizar antes de programar rutinas (el motor interpreta UTC-5 aunque Linux use UTC). No copiar contraseña al repositorio.

Probar cada endpoint sin curl, sustituyendo IPs si cambiaron:

```bash
python3 -c 'import sys,urllib.request; print(urllib.request.urlopen(sys.argv[1],timeout=5).read().decode())' http://192.168.0.165/estado
python3 -c 'import sys,urllib.request; print(urllib.request.urlopen(sys.argv[1],timeout=5).read().decode())' http://192.168.0.162/presencia
python3 -c 'import sys,urllib.request; print(urllib.request.urlopen(sys.argv[1],timeout=5).read().decode())' http://192.168.0.166/estado
```

Esperado: Entrada `{"node":"Entrada","door_open":0,"ready":1}`; Baño `zona=entrada presencia=LIBRE entradas=2` (zona original puede ser entrada); Habitación `{"node":"Habitacion","presence":0,"sound":0,"ready":1}`. Activar físicamente cada sensor. Si timeout, verificar IP, SSID, aislamiento entre clientes del AP, alimentación y firmware.

## 6. Supabase (administrador del proyecto)

Si ya se configuró para la versión pública, no volver a ejecutar SQL ni recrear usuario. Usar proyecto existente con permiso del propietario. Para proyecto nuevo: crear proyecto, crear usuario confirmado en Authentication > Users, copiar UID. Desactivar registro público si no se necesita. Hacer backup de tablas existentes, comprobar columnas/tipos. Reemplazar todos los UUID `00000000-0000-0000-0000-000000000000` del archivo `supabase.sql` con UID autorizado y ejecutarlo en SQL Editor. No ejecutar sobre tablas de terceros sin revisar: revoca acceso anónimo y usa políticas RLS de un hogar. Verificar que no haya vistas/RPC que expongan datos. Comprobar que sin login y con un segundo usuario no autorizado no se puedan leer/escribir los datos.

`lecturas`: gateway, region, conectado, alerta, sensores JSONB, created_at. Gateway = `mikasa_3_nodos`.
`rutinas`: id, name, region, hhmm, grace (segundos), enabled. Las reglas se descargan a SQLite y no se duplican por el ID cloud. Desactivar y crear nueva para editar; no borrar filas directamente.

Proyecto diferente: cambiar host Supabase en `milk/supabase_sender.py`, `web/index.html`, `milk/index.html` y comando de túnel 8444; sustituir en ambos HTML la clave publicable. El código contiene la URL y clave publicable del proyecto anterior, no su clave secret. `sb_secret_...` se usa exclusivamente en Milk-V y permite eludir RLS; no publicarla. Un nuevo proyecto requiere sus propias credenciales y SQL.

## 7. Instalar archivos en Milk-V

En portátil (ruta de extracción):

```bash
cd ~/Downloads/MIKASA_Guia_Rapida
ssh debian@10.42.0.1 'mkdir -p ~/mikasa_publico'
scp milk/*.py milk/index.html debian@10.42.0.1:~/mikasa_publico/
```

Esto actualiza código sin borrar SQLite en `~/.local/share/mikasa/rutinas_publico.sqlite3` ni configuración Telegram. Si ya existe instalación, detener la versión previa antes y hacer respaldo de código/DB mientras está detenida (incluidos WAL/SHM si existen). No ejecutar dos motores simultáneamente.

## 8. Internet y Telegram

Si Milk tiene Internet directo comprobado, no usar `--usb` (probar Supabase/Telegram sin ese argumento). Para conexión conocida por USB/portátil, dentro de Milk:

```bash
sudo ss -lntp | grep -E ':8443|:8444'
```

Si faltan ambos túneles, desde una terminal del portátil:

```bash
ssh -N -o ExitOnForwardFailure=yes -o ServerAliveInterval=30 \
  -R 127.0.0.1:8444:fmajjpweefjgoxdlnkfr.supabase.co:443 \
  -R 127.0.0.1:8443:api.telegram.org:443 \
  debian@10.42.0.1
```

Si solo falta uno, omitir la línea `-R` completa del puerto existente. Mantener sesión abierta; `-N` no muestra shell. `8443` Telegram; `8444` Supabase. El TLS se verifica en Milk. Un puerto en escucha no garantiza conectividad: ejecutar pruebas. El portátil requiere Internet.

En otra sesión SSH a Milk:

```bash
cd ~/mikasa_publico
read -rsp 'Clave secret de Supabase: ' MIKASA_SUPABASE_SECRET; echo
export MIKASA_SUPABASE_SECRET
python3 supabase_sender.py --usb
```

Resultado `Resultado prueba: OK`; esta prueba escribe un dato simulado explícitamente etiquetado en Entrada. No hacer durante una rutina de prueba. El motor local no usa esa fila cloud para evaluar.

Para vincular un bot nuevo: crear con @BotFather (`/newbot`) y guardar token de forma privada; en Milk:

```bash
python3 aviso_telegram.py --usb vincular
```

Introducir token oculto; abrir enlace privado que genera y pulsar Iniciar dentro de 3 min. Si ya está vinculado bajo el mismo usuario Debian, no repetir. Configuración privada `~/.config/avisos_milkv/telegram.json`. Probar:

```bash
python3 aviso_telegram.py --usb enviar 'MIKASA: prueba de conectividad'
```

Telegram aceptado no significa leído por la persona.

Opcional, persistir clave secret con permisos restrictivos en Milk (Bash):

```bash
mkdir -p ~/.config/mikasa
chmod 700 ~/.config/mikasa
(umask 077; printf 'export MIKASA_SUPABASE_SECRET=%q\n' "$MIKASA_SUPABASE_SECRET" > ~/.config/mikasa/env)
chmod 600 ~/.config/mikasa/env
```

En futuras sesiones `source ~/.config/mikasa/env`. No ejecutar con sudo ni copiar a Netlify/GitHub.

## 9. Arrancar el sistema rápido

En Milk, verificar y detener solo procesos viejos identificados (Ctrl+C en sus sesiones o `kill PID_REAL`); no matar túneles:

```bash
pgrep -af 'mikasa.py|milk_agent.py|publicar_sensores.py'
sudo ss -lntp | grep ':8081'
cd ~/mikasa_publico
# Si guardó la clave antes:
# source ~/.config/mikasa/env
python3 mikasa.py --usb --interval 0.2 \
  --sensor Entrada=http://192.168.0.165/estado \
  --sensor Bano=http://192.168.0.162/presencia \
  --sensor Habitacion=http://192.168.0.166/estado
```

Sin `--usb` si acceso directo verificado. Mantener proceso vivo. Ver estados por consola; `MIKASA local: http://127.0.0.1:8081/`. No ejecutar agente ni servidor adicional. El servidor público NO es el puerto 8081. Si se ocupa, identificar con `sudo ss -lntp` y `sudo ps -p PID -o pid,ppid,user,args`; no terminar procesos ajenos. Se puede usar `--port 8082` y adaptar el túnel local.

Para depurar la API local (opcional) desde portátil:

```bash
ssh -N -o ExitOnForwardFailure=yes -L 127.0.0.1:8081:127.0.0.1:8081 debian@10.42.0.1
```

Abrir `http://127.0.0.1:8081/` en portátil; el HTML sigue consultando Supabase. En otra sesión a Milk, consultar estado local `python3 -c 'import urllib.request; print(urllib.request.urlopen("http://127.0.0.1:8081/api/state").read().decode())'`. No exponer puerto 8081 a LAN/Internet: la API no tiene autenticación de usuario. El acceso directo a `10.42.0.1:8081` no funciona en esta variante por diseño.

## 10. Publicar el dashboard

En portátil abrir https://app.netlify.com/drop, iniciar sesión, arrastrar SOLO `MIKASA_Guia_Rapida/web/` (no milk, no firmware ni SQL). Si ya hay sitio, usar Deploys del sitio existente y subir esa carpeta para mantener URL. Abrir URL HTTPS asignada por Netlify. Iniciar sesión con correo y contraseña Supabase (usuario autorizado). Si expira sesión, volver a entrar. Probar con celular usando datos móviles. No es necesario abrir puerto del router. Página pública, datos protegidos por RLS/Auth. No se necesita un navegador abierto permanentemente.

## 11. Probar rutinas

Crear desde Netlify una rutina diaria para dentro de 2–3 minutos, tolerancia 30 s; esperar confirmación por log `[Rutinas Cloud] Sincronizada #...` antes de la hora prevista (si se importa después, el motor puede programarla para el día siguiente). Verificar reloj. Entrada: puerta observada abierta; Baño: E18 activo; Habitación: PIR activo. Micrófono no cuenta como presencia. Al observar un estado positivo dentro de la ventana, `cumplida`, sin alerta. Si vence sin detección y datos suficientes, `no cumplida`, Telegram. Si datos insuficientes, `no verificable`, aviso técnico. Reintentos de envíos fallidos ~30 s, sin garantía de exactamente una entrega si hay fallos de red. Desactivar rutinas de prueba después.

El usuario configura horarios, no se aprende automáticamente la rutina. No hay confirmación de bienestar ni escalamiento a segundo contacto implementado. El dashboard cloud no presenta todos los resultados de evaluación/envío; consultar logs/API local/SQLite.

## 12. Verificación, diagnóstico y uso de IA

Desde Milk:

```bash
cd ~/mikasa_publico
python3 -m unittest -v test_mikasa
free -m
cat /proc/loadavg
cat /proc/net/dev
sudo ss -lntp
```

Medir 10 activaciones por nodo con reloj/video, del estímulo al cambio local y a la visualización pública, registrar mínimo/mediana/máximo. Comparar intervalos antiguos y rápidos con CPU/RAM/tráfico. Para volver a ritmo moderado, cambiar `--interval 0.5`, en `cloud_worker` `STOP.wait(1)` a `STOP.wait(4)`, en `sync_rutinas_worker` `STOP.wait(2)` a `STOP.wait(5)` y ambos HTML `setInterval(actualizar, 500)` a 2000; reiniciar y redeploy. No cambiar `STOP.wait(1)` de notificaciones. Medir almacenamiento y cuotas de Supabase antes de usar continuamente el modo rápido.

| Prueba | Criterio | Instrumento | Implementador/verificador |
|---|---|---|---|
| GPIO magnético | 0/1 al mover imán | multímetro/monitor ESP-IDF | por asignar |
| E18 | respuesta LIBRE/DETECTADA | monitor/HTTP | por asignar |
| PIR y micrófono | cambios independientes | monitor/HTTP | por asignar |
| Integración | tres regiones correctas | logs/API/dashboard | por asignar |
| Rutina cumplida | sin alerta | log/SQLite/Telegram | por asignar |
| Rutina incumplida | aviso por Telegram | log/celular | por asignar |
| Desconexión | no verificable, otros nodos activos | desconexión/log | por asignar |
| Persistencia | reinicio sin duplicados | SQLite/log | por asignar |
| Acceso público | funciona en datos móviles, sin acceso anónimo | navegador/Auth | por asignar |
| Velocidad | registrar tiempos y carga | video, /proc, ss | por asignar |

Registrar fecha, commit, evidencia, salida esperada/observada y PASS/FAIL. No declarar pruebas físicas superadas sin evidencia. IA usada para diseño, generación/adaptación de código, guía y pruebas automatizadas; archivar conversaciones, responsables y resultados. En host: 11 tests Python superados y sintaxis JS comprobada; no se ha compilado ESP-IDF ni probado SQL/Netlify, Telegram o latencia en hardware con esta variante. Pendientes del curso: bring-up guiado, factory reset, arranque autónomo, carcasa, LED, instrumentación más completa de periféricos/puertos, roles finales y video. No confundir guía técnica de instalación con bring-up de usuario final. Con --usb depende del portátil. No publicar secretos ni datos reales sin validar permisos.

## Referencias técnicas

- ESP-IDF 5.5 Linux: https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32/get-started/linux-macos-setup.html
- ESP-IDF ESP32-S3: https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/get-started/linux-macos-start-project.html
- Supabase API keys: https://supabase.com/docs/guides/getting-started/api-keys
- RLS: https://supabase.com/docs/guides/database/postgres/row-level-security
- Netlify: https://docs.netlify.com/deploy/create-deploys/
