"""
Módulo para enviar lecturas desde la Milk-V Duo S hacia Supabase.
Usa únicamente la librería estándar de Python 3 (sin dependencias externas).
"""

import argparse
import http.client
import json
import os
import socket
import ssl
from urllib.parse import urlsplit

SUPABASE_URL = "https://fmajjpweefjgoxdlnkfr.supabase.co/rest/v1/lecturas"
SUPABASE_RUTINAS_URL = "https://fmajjpweefjgoxdlnkfr.supabase.co/rest/v1/rutinas?select=id,name,region,hhmm,grace,enabled&order=id.asc"
SUPABASE_KEY = os.environ.get("MIKASA_SUPABASE_SECRET", "")

def auth_headers():
    if not SUPABASE_KEY.startswith("sb_secret_"):
        raise ValueError("Define MIKASA_SUPABASE_SECRET con una clave secret de Supabase")
    return {"apikey": SUPABASE_KEY}
GATEWAY_ID = "mikasa_3_nodos"

# El portátil reenvía este puerto al host HTTPS del proyecto.
PUERTO_USB = 8444


def _post_supabase(payload_obj, timeout=5, *, usb=False):
    url = urlsplit(SUPABASE_URL)
    contexto = ssl.create_default_context()
    conexion = http.client.HTTPSConnection(url.hostname, port=url.port or 443,
                                           context=contexto, timeout=timeout)
    try:
        if usb:
            with socket.create_connection(("127.0.0.1", PUERTO_USB), timeout) as tcp:
                conexion.sock = contexto.wrap_socket(tcp, server_hostname=url.hostname)
        datos = json.dumps(payload_obj, allow_nan=False).encode("utf-8")
        conexion.request("POST", url.path, body=datos, headers={
            "Content-Type": "application/json", **auth_headers(),
            "Prefer": "return=minimal",
        })
        respuesta = conexion.getresponse()
        if respuesta.status in (200, 201, 204):
            return True
        detalle = respuesta.read(512).decode("utf-8", errors="replace")
        print(f"[Supabase] HTTP {respuesta.status}: {detalle}", flush=True)
    except (OSError, http.client.HTTPException, ValueError) as exc:
        print(f"[Supabase] Error de envío: {exc}", flush=True)
    finally:
        conexion.close()
    return False


def enviar_region(region, sensores, alerta=None, conectado=True, gateway=GATEWAY_ID, *, usb=False):
    """
    Envía el estado de una sola región a Supabase.

    Ejemplo:
        enviar_region("Entrada", {"Presencia": 1}, alerta="Presencia detectada")
    """
    payload = {
        "gateway": gateway,
        "region": str(region),
        "conectado": bool(conectado),
        "alerta": alerta,
        "sensores": sensores,
    }
    return _post_supabase(payload, usb=usb)


def enviar_lote(regiones, gateway=GATEWAY_ID, *, usb=False):
    """
    Envía varias regiones en una sola petición HTTP a Supabase.

    Ejemplo:
        enviar_lote([
            {"region": "Sala", "conectado": True, "alerta": None, "sensores": {"Temperatura_C": 23.4}},
            {"region": "Cocina", "conectado": True, "alerta": "Sonido alto", "sensores": {"Sonido_dB": 88}},
        ])
    """
    payload = []
    for item in regiones:
        payload.append({
            "gateway": item.get("gateway", gateway),
            "region": str(item["region"]),
            "conectado": bool(item.get("conectado", True)),
            "alerta": item.get("alerta", None),
            "sensores": item.get("sensores", {}),
        })
    if not payload:
        return True
    return _post_supabase(payload, usb=usb)


def obtener_rutinas(timeout=5, *, usb=False):
    """Lee la lista de rutinas guardadas en Supabase."""
    url = urlsplit(SUPABASE_RUTINAS_URL)
    contexto = ssl.create_default_context()
    conexion = http.client.HTTPSConnection(url.hostname, port=url.port or 443,
                                           context=contexto, timeout=timeout)
    try:
        if usb:
            with socket.create_connection(("127.0.0.1", PUERTO_USB), timeout) as tcp:
                conexion.sock = contexto.wrap_socket(tcp, server_hostname=url.hostname)
        path = url.path + ("?" + url.query if url.query else "")
        conexion.request("GET", path, headers=auth_headers())
        respuesta = conexion.getresponse()
        if respuesta.status == 200:
            return json.loads(respuesta.read().decode("utf-8"))
        detalle = respuesta.read(512).decode("utf-8", errors="replace")
        print(f"[Supabase] Error leyendo rutinas HTTP {respuesta.status}: {detalle}", flush=True)
    except (OSError, http.client.HTTPException, ValueError) as exc:
        print(f"[Supabase] Error leyendo rutinas: {exc}", flush=True)
    finally:
        conexion.close()
    return None


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description="Publica una lectura simulada para probar el dashboard.")
    cli.add_argument("--usb", action="store_true", help="usar el túnel SSH del portátil")
    args = cli.parse_args()
    ok = enviar_region("Entrada", {"Presencia": 1},
                       alerta="Prueba de enlace desde Milk-V (dato simulado)", usb=args.usb)
    print("Resultado prueba:", "OK" if ok else "ERROR")
    raise SystemExit(0 if ok else 1)
