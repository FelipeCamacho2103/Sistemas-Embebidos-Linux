# Sistemas Embebidos Linux

Repositorio de proyectos desarrollados para la asignatura **Programación de Sistemas Linux Embebidos** (semestre 2026-2).

## Integrantes
- Felipe Camacho
- Valeria Corredor
- Sergio González

## Proyectos

### 1. [Servidor de Chat](./Servidor%20Chat)
Sistema de chat empresarial para red local (LAN) diseñado para ejecutarse como servicio en sistemas basados en Debian/Ubuntu.
- **Arquitectura:** Cliente-servidor sobre TCP con protocolo JSON (UTF-8).
- **Características:** Hasta 10 usuarios simultáneos, asignación automática de nombres únicos, orden global de mensajes e historial persistente en SQLite.
- **Tecnologías y empaquetado:** Python 3, Tkinter, `systemd`, paquetes `.deb` (servidor y cliente Linux) y ejecutable `.exe` para Windows.

### 2. [Monitoreo de Rutina](./MonitoreoRutina)
Sistema domótico distribuido y modular orientado a la adquisición y procesamiento de datos sensoriales para el seguimiento de rutinas y el apoyo a personas que viven solas.
- **Arquitectura:** Tres nodos sensores basados en **ESP32-WROOM-32** comunicados por Wi-Fi/MQTT hacia una unidad central **Milk-V Duo S**.
- **Hardware:** Sensor PIR (HC-SR501), sensor acústico (KY-038) y contacto magnético de puerta.
- **Firmware:** Desarrollado en C con ESP-IDF y PlatformIO (interrupciones GPIO, marcas temporales y colas de eventos).
