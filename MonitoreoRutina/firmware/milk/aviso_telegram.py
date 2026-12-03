#!/usr/bin/env python3
"""Avisos desde la Milk-V. Ejemplos: aviso_telegram.py --usb vincular
y aviso_telegram.py --usb enviar "Mensaje de prueba". Con Internet directo
en la Milk-V, omite --usb. Solo usa módulos estándar de Python 3.
"""
import argparse
import getpass
import http.client
import json
import os
from pathlib import Path
import re
import secrets
import socket
import ssl
import tempfile
import time

HOST = "api.telegram.org"
CONFIG = Path.home() / ".config" / "avisos_milkv" / "telegram.json"


def api(token, metodo, datos, usb=False):
    if not isinstance(token, str) or not re.fullmatch(r"[0-9]+:[A-Za-z0-9_-]+", token):
        raise ValueError("Revisa el token entregado por BotFather.")
    contexto = ssl.create_default_context()
    conexion = http.client.HTTPSConnection(HOST, timeout=20, context=contexto)
    try:
        if usb:
            # El túnel transporta TCP. La propia Milk-V verifica el certificado de Telegram.
            with socket.create_connection(("127.0.0.1", 8443), timeout=20) as tcp:
                conexion.sock = contexto.wrap_socket(tcp, server_hostname=HOST)
        conexion.request("POST", "/bot" + token + "/" + metodo,
                         json.dumps(datos).encode("utf-8"),
                         {"Content-Type": "application/json"})
        respuesta = conexion.getresponse()
        if respuesta.status != 200:
            raise RuntimeError("Telegram respondió HTTP %d al llamar %s." % (respuesta.status, metodo))
        valor = json.load(respuesta)
        if not valor.get("ok"):
            raise RuntimeError("Telegram rechazó la operación " + metodo)
        return valor["result"]
    finally:
        conexion.close()


def guardar(token, chat):
    CONFIG.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", dir=CONFIG.parent, delete=False) as f:
        tmp = f.name
        try:
            json.dump({"token": token, "chat_id": chat}, f)
            f.flush()
            os.fsync(f.fileno())
        except BaseException:
            os.unlink(tmp)
            raise
    try:
        os.replace(tmp, CONFIG)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


def vincular(usb):
    token = getpass.getpass("Token de BotFather (entrada oculta): ").strip()
    bot = api(token, "getMe", {}, usb)
    codigo = secrets.token_urlsafe(18)
    print("Comparte este enlace únicamente con quien recibirá los avisos.")
    print("Esa persona debe abrirlo y pulsar Iniciar en los próximos 3 minutos.")
    print("https://t.me/%s?start=%s" % (bot["username"], codigo), flush=True)
    limite = time.monotonic() + 180
    offset = 0
    while time.monotonic() < limite:
        mensajes = api(token, "getUpdates", {"offset": offset, "timeout": 8,
                                             "allowed_updates": ["message"]}, usb)
        for novedad in mensajes:
            offset = novedad["update_id"] + 1
            msj = novedad.get("message", {})
            chat = msj.get("chat", {})
            if chat.get("type") == "private" and msj.get("text") == "/start " + codigo:
                guardar(token, chat["id"])
                print("Destinatario vinculado. Ya puedes enviar la prueba.")
                return
    raise RuntimeError("Tiempo agotado. Repite vincular para generar otro enlace.")


def enviar(texto, usb):
    if not 1 <= len(texto.strip()) <= 4096:
        raise ValueError("Escribe un aviso de entre 1 y 4096 caracteres.")
    if not CONFIG.exists():
        raise RuntimeError("Primero ejecuta vincular desde esta cuenta de la Milk-V.")
    datos = json.loads(CONFIG.read_text(encoding="utf-8"))
    resultado = api(datos["token"], "sendMessage",
                    {"chat_id": datos["chat_id"], "text": texto}, usb)
    print("Telegram aceptó el aviso. ID del mensaje:", resultado["message_id"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--usb", action="store_true", help="usar el túnel USB/SSH del portátil")
    orden = parser.add_subparsers(dest="orden", required=True)
    orden.add_parser("vincular", help="asociar un chat privado al bot dedicado a este proyecto")
    orden.add_parser("enviar", help="enviar un solo aviso").add_argument("texto")
    args = parser.parse_args()
    try:
        if args.orden == "vincular":
            vincular(args.usb)
        else:
            enviar(args.texto, args.usb)
    except (OSError, ValueError, RuntimeError, KeyError, http.client.HTTPException) as err:
        parser.exit(1, "Aviso sin completar: %s\n" % err)


if __name__ == "__main__":
    main()
