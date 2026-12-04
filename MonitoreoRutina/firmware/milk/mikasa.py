#!/usr/bin/env python3
"""MIKASA: servidor local, adquisición E18, bring-up, factory reset, rutinas diarias y salidas asíncronas."""
import argparse
import contextlib
import datetime as dt
import html
import http.server
import json
import os
import re
import sqlite3
import threading
import time
from pathlib import Path
from urllib.request import Request, build_opener, ProxyHandler
from urllib.parse import parse_qs, urlsplit
from supabase_sender import enviar_lote, obtener_rutinas
from aviso_telegram import enviar as telegram_enviar

TZ = dt.timezone(dt.timedelta(hours=-5), 'America/Bogota')
GATEWAY = 'mikasa_3_nodos'
REGIONS = ('Entrada', 'Bano', 'Habitacion')
HEARTBEAT = 2.0
MAX_GAP = 4.0
STOP = threading.Event()
DEFAULT_CFG_PATH = Path.home() / '.config/mikasa/config.json'
TELEGRAM_CFG_PATH = Path.home() / '.config/avisos_milkv/telegram.json'

BRINGUP_HTML = """<!doctype html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>MIKASA · Configuración Inicial (Bring-Up)</title>
<style>body{font-family:system-ui,sans-serif;max-width:480px;margin:2rem auto;padding:1rem;background:#f4f5f0;color:#1b2421}
.card{background:#fff;padding:1.6rem;border-radius:18px;box-shadow:0 8px 24px rgba(0,0,0,.07)}
label{display:block;font-weight:700;margin-top:1rem;font-size:.88rem}
input,button{width:100%;padding:.72rem;margin-top:.35rem;border-radius:10px;border:1px solid #cbd2ce;box-sizing:border-box;font-size:.95rem}
button{background:#182623;color:#fff;font-weight:700;border:0;margin-top:1.4rem;cursor:pointer}</style></head>
<body><div class="card"><h2>Configuración inicial MIKASA</h2>
<p style="font-size:.9rem;color:#52605b">Registra los nodos ESP32 previamente provisionados y las credenciales de seguridad.</p>
<form method="POST" action="/bringup/save">
<label>URL Nodo Entrada (ej. http://192.168.1.51/estado)</label><input name="Entrada" placeholder="http://192.168.1.51/estado">
<label>URL Nodo Baño (ej. http://192.168.1.52/presencia)</label><input name="Bano" placeholder="http://192.168.1.52/presencia">
<label>URL Nodo Habitación (ej. http://192.168.1.53/estado)</label><input name="Habitacion" placeholder="http://192.168.1.53/estado">
<label>Token de seguridad compartido con ESP32</label><input name="node_token" maxlength="48" placeholder="Mismo token configurado en el portal SoftAP">
<label>Clave secreta Supabase (opcional si usas --sin-cloud)</label><input name="supabase_secret" type="password" placeholder="sb_secret_...">
<button type="submit">Guardar configuración e iniciar MIKASA</button></form></div></body></html>"""


def iso(ts):
    return dt.datetime.fromtimestamp(ts, dt.timezone.utc).isoformat()


def row(region, sensors, online, ts):
    return dict(gateway=GATEWAY, region=region, conectado=online, alerta=None, sensores=sensors, created_at=iso(ts))


def load_config(cfg_path=DEFAULT_CFG_PATH):
    p = Path(cfg_path)
    if not p.exists():
        return {}
    try:
        data = json.loads(p.read_text(encoding='utf-8'))
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def save_config(data, cfg_path=DEFAULT_CFG_PATH):
    p = Path(cfg_path)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding='utf-8')
    os.chmod(p, 0o600)


def perform_factory_reset(db_path, cfg_path=DEFAULT_CFG_PATH):
    for suffix in ('', '-wal', '-shm'):
        target = Path(str(db_path) + suffix)
        if target.exists():
            target.unlink()
    for secret_file in (Path(cfg_path), TELEGRAM_CFG_PATH):
        if secret_file.exists():
            secret_file.unlink()
    print('[Factory Reset] Base de datos SQLite y credenciales locales eliminadas.', flush=True)


def open_node(url, timeout=1.2):
    headers = {'Accept': 'application/json, text/plain'}
    token = os.environ.get('MIKASA_NODE_TOKEN', '').strip()
    if token:
        headers['X-Mikasa-Token'] = token
    req = Request(url, headers=headers)
    opener = build_opener(ProxyHandler({}))
    return opener.open(req, timeout=timeout)


def read_e18(url, timeout=1.2):
    with open_node(url, timeout=timeout) as resp:
        raw = resp.read(2049)
    if len(raw) > 2048:
        raise ValueError('respuesta demasiado larga')
    fields = dict(x.split('=', 1) for x in raw.decode().split())
    value = {'DETECTADA': 1, 'LIBRE': 0}[fields['presencia']]
    count = int(fields['entradas'])
    if count < 0:
        raise ValueError('contador negativo')
    return {'Presencia': value, 'Entradas': count}


def read_node(region, url, timeout=1.2):
    if region == 'Bano':
        return read_e18(url, timeout)
    with open_node(url, timeout=timeout) as resp:
        raw = resp.read(2049)
    if len(raw) > 2048:
        raise ValueError('respuesta demasiado larga')
    obj = json.loads(raw)
    if obj.get('node') != region:
        raise ValueError('Nodo incorrecto')

    def bit(k):
        v = obj[k]
        if type(v) is not int or v not in (0, 1):
            raise ValueError(k)
        return v

    if region == 'Entrada':
        if bit('ready') != 1:
            raise ValueError('Contacto estabilizándose')
        return {'Puerta_abierta': bit('door_open')}
    if bit('ready') != 1:
        raise ValueError('PIR estabilizándose')
    return {'Presencia': bit('presence'), 'Sonido': bit('sound')}


class Store:
    def __init__(self, path, sensors):
        self.path = str(path)
        self.sensors = sensors
        self.lock = threading.RLock()
        self.live = {}
        self.last_saved = {}
        self.cloud = 'Pendiente'
        self.telegram = 'Sin envíos todavía'
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with self.db() as c:
            c.execute('PRAGMA journal_mode=WAL')
            c.executescript('''
            CREATE TABLE IF NOT EXISTS samples(id INTEGER PRIMARY KEY, region TEXT, ts REAL, online INTEGER, presence INTEGER, data TEXT);
            CREATE INDEX IF NOT EXISTS samples_region_time ON samples(region,ts);
            CREATE TABLE IF NOT EXISTS rules(id INTEGER PRIMARY KEY, name TEXT, region TEXT, hhmm TEXT, grace INTEGER, next_start REAL, enabled INTEGER DEFAULT 1);
            CREATE TABLE IF NOT EXISTS runs(id INTEGER PRIMARY KEY, rule_id INTEGER, name TEXT, region TEXT, start REAL, deadline REAL, result TEXT, detail TEXT, delivery TEXT, attempts INTEGER DEFAULT 0, retry REAL DEFAULT 0, UNIQUE(rule_id,start));
            ''')
            if 'cloud_id' not in [r[1] for r in c.execute('PRAGMA table_info(rules)')]:
                c.execute('ALTER TABLE rules ADD COLUMN cloud_id INTEGER')
            c.execute('CREATE UNIQUE INDEX IF NOT EXISTS rules_cloud_id ON rules(cloud_id)')
        os.chmod(path, 0o600)

    @contextlib.contextmanager
    def db(self):
        c = sqlite3.connect(self.path, timeout=5)
        c.row_factory = sqlite3.Row
        try:
            with c:
                yield c
        finally:
            c.close()

    def observe(self, region, sensors, online, ts=None):
        ts = time.time() if ts is None else ts
        with self.lock:
            old = self.live.get(region)
            r = row(region, sensors, online, ts)
            if old is None or old['sensores'] != sensors or old['conectado'] != online or ts - self.last_saved.get(region, 0) >= HEARTBEAT:
                with self.db() as c:
                    c.execute('INSERT INTO samples(region,ts,online,presence,data) VALUES(?,?,?,?,?)',
                              (region, ts, int(online), (sensors.get('Puerta_abierta') if region == 'Entrada' else sensors.get('Presencia')), json.dumps(r, ensure_ascii=False)))
                self.last_saved[region] = ts
                if old is None or old['sensores'] != sensors or old['conectado'] != online:
                    print(f'[Sensor] {region} | {"en línea" if online else "sin conexión"} | {sensors}', flush=True)
            self.live[region] = r

    def add_rule(self, obj, now=None, cloud_id=None):
        now = time.time() if now is None else now
        if not isinstance(obj, dict):
            raise ValueError('Objeto inválido')
        name = obj.get('name')
        region = obj.get('region')
        hhmm = obj.get('hhmm')
        grace = obj.get('grace')
        if not isinstance(name, str) or not 1 <= len(name.strip()) <= 80:
            raise ValueError('Nombre de 1 a 80 caracteres')
        if region not in self.sensors:
            raise ValueError('Selecciona un sensor configurado')
        if not isinstance(hhmm, str) or not re.fullmatch(r'(?:[01]\d|2[0-3]):[0-5]\d', hhmm):
            raise ValueError('Hora HH:MM inválida')
        if type(grace) is not int or not 10 <= grace <= 21600:
            raise ValueError('Tolerancia: 10 a 21600 segundos')
        local = dt.datetime.fromtimestamp(now, TZ)
        h, m = map(int, hhmm.split(':'))
        start = local.replace(hour=h, minute=m, second=0, microsecond=0)
        if start.timestamp() < now:
            start += dt.timedelta(days=1)
        with self.lock, self.db() as c:
            if cloud_id is not None:
                old = c.execute('SELECT id,next_start FROM rules WHERE cloud_id=?', (cloud_id,)).fetchone()
                if old:
                    return {'id': old['id'], 'next_start': iso(old['next_start'])}
            if c.execute('SELECT count(*) FROM rules WHERE enabled=1').fetchone()[0] >= 32:
                raise ValueError('Máximo 32 rutinas activas')
            cur = c.execute('INSERT INTO rules(name,region,hhmm,grace,next_start,cloud_id) VALUES(?,?,?,?,?,?)',
                            (name.strip(), region, hhmm, grace, start.timestamp(), cloud_id))
            return {'id': cur.lastrowid, 'next_start': iso(start.timestamp())}

    def disable(self, rid):
        with self.lock, self.db() as c:
            c.execute('UPDATE rules SET enabled=0 WHERE id=?', (rid,))
            c.execute("UPDATE runs SET delivery='cancelado' WHERE rule_id=? AND delivery='pendiente'", (rid,))

    def evaluate(self, now=None):
        now = time.time() if now is None else now
        with self.lock, self.db() as c:
            rules = c.execute('SELECT * FROM rules WHERE enabled=1 AND next_start<=?', (now,)).fetchall()
            for rule in rules:
                start = rule['next_start']
                end = start + rule['grace']
                if now - end >= 86400:
                    start += int((now - end) // 86400) * 86400
                    end = start + rule['grace']
                    c.execute('UPDATE rules SET next_start=? WHERE id=?', (start, rule['id']))
                samples = c.execute('SELECT ts,online,presence FROM samples WHERE region=? AND ts>=? AND ts<=? ORDER BY ts',
                                    (rule['region'], start, min(now, end))).fetchall()
                positive = next((s for s in samples if s['online'] and s['presence'] == 1), None)
                if positive:
                    result = 'cumplida'
                    detail = ('Puerta abierta observada a las ' if rule['region'] == 'Entrada' else 'Detección registrada a las ') + dt.datetime.fromtimestamp(positive['ts'], TZ).strftime('%H:%M:%S')
                    delivery = 'no aplica'
                elif now < end:
                    continue
                else:
                    valid = bool(samples) and all(s['online'] and s['presence'] == 0 for s in samples)
                    times = [start] + [s['ts'] for s in samples] + [end]
                    covered = valid and max(b - a for a, b in zip(times, times[1:])) <= MAX_GAP
                    result = 'no cumplida' if covered else 'no verificable'
                    detail = 'Sin detecciones en la ventana observada' if covered else 'Datos insuficientes o interrupción del sensor/sistema'
                    delivery = 'pendiente'
                c.execute('INSERT OR IGNORE INTO runs(rule_id,name,region,start,deadline,result,detail,delivery,retry) VALUES(?,?,?,?,?,?,?,?,?)',
                          (rule['id'], rule['name'], rule['region'], start, end, result, detail, delivery, now))
                c.execute('UPDATE rules SET next_start=? WHERE id=?', (start + 86400, rule['id']))
                print(f'[Rutina] {rule["name"]}: {result}', flush=True)

    def pending(self, now=None):
        now = time.time() if now is None else now
        with self.db() as c:
            r = c.execute("SELECT * FROM runs WHERE delivery='pendiente' AND retry<=? ORDER BY id LIMIT 1", (now,)).fetchone()
            return dict(r) if r else None

    def sent(self, rid, success):
        with self.lock, self.db() as c:
            c.execute("UPDATE runs SET delivery=?,attempts=attempts+1,retry=? WHERE id=? AND delivery='pendiente'",
                      ('aceptado por Telegram' if success else 'pendiente', time.time() + 30, rid))

    def state(self):
        with self.lock, self.db() as c:
            hist = [json.loads(r[0]) for r in c.execute('SELECT data FROM samples ORDER BY id DESC LIMIT 240')]
            latest = list(self.live.values())
            current_keys = {(r['region'], r['created_at']) for r in latest}
            hist = latest + [r for r in hist if (r['region'], r['created_at']) not in current_keys]
            rules = [dict(r) for r in c.execute('SELECT * FROM rules WHERE enabled=1 ORDER BY hhmm,id')]
            runs = [dict(r) for r in c.execute('SELECT * FROM runs ORDER BY id DESC LIMIT 60')]
            for rule in rules:
                rule['next_iso'] = iso(rule['next_start'])
                rule['status'] = 'En ventana' if rule['next_start'] <= time.time() else 'Programada'
            for run in runs:
                run['start_iso'] = iso(run['start'])
                run['deadline_iso'] = iso(run['deadline'])
            return dict(rows=hist, rules=rules, runs=runs, sensors=list(self.sensors), cloud=self.cloud, telegram=self.telegram, now=iso(time.time()))

    def prune(self):
        with self.lock, self.db() as c:
            c.execute('DELETE FROM samples WHERE ts<?', (time.time() - 3 * 86400,))


def sensor_worker(store, region, url, interval):
    while not STOP.is_set():
        t = time.monotonic()
        try:
            data = read_node(region, url)
            online = True
        except Exception:
            data = {}
            online = False
        store.observe(region, data, online)
        STOP.wait(max(0, interval - (time.monotonic() - t)))


def scheduler(store):
    last_prune = 0
    while not STOP.is_set():
        try:
            store.evaluate()
            if time.monotonic() - last_prune > 3600 or last_prune == 0:
                store.prune()
                last_prune = time.monotonic()
        except Exception as e:
            print('[Rutina] Error local:', type(e).__name__, flush=True)
        STOP.wait(.5)


def telemetry_worker(store):
    previous = None
    while not STOP.is_set():
        s = {}
        try:
            v = list(map(int, Path('/proc/stat').read_text().splitlines()[0].split()[1:9]))
            cur = (sum(v), v[3] + v[4])
            if previous and cur[0] > previous[0]:
                s['CPU_pct'] = round(100 * (1 - (cur[1] - previous[1]) / (cur[0] - previous[0])), 1)
            previous = cur
            m = {line.split(':')[0]: int(line.split()[1]) for line in Path('/proc/meminfo').read_text().splitlines() if len(line.split()) >= 2}
            s['RAM_pct'] = round(100 * (1 - m['MemAvailable'] / m['MemTotal']), 1)
            net = [line.split(':')[1].split() for line in Path('/proc/net/dev').read_text().splitlines()[2:] if line.split(':')[0].strip() != 'lo']
            s['RX_kB'] = sum(int(x[0]) for x in net) // 1024
            s['TX_kB'] = sum(int(x[8]) for x in net) // 1024
            s['Uptime_s'] = int(float(Path('/proc/uptime').read_text().split()[0]))
        except (OSError, ValueError, KeyError, IndexError, ZeroDivisionError):
            pass
        with store.lock:
            s['WiFi_sensores_activos'] = sum(r['conectado'] and time.time() - dt.datetime.fromisoformat(r['created_at']).timestamp() < 5 for n, r in store.live.items() if n in store.sensors)
        store.observe('Sistema', s, True)
        STOP.wait(5)


def cloud_worker(store, usb):
    while not STOP.is_set():
        with store.lock:
            batch = [{k: v for k, v in r.items() if k != 'created_at'} for r in store.live.values() if time.time() - dt.datetime.fromisoformat(r['created_at']).timestamp() < 10]
        try:
            ok = bool(batch) and enviar_lote(batch, usb=usb)
        except Exception:
            ok = False
        with store.lock:
            store.cloud = 'Último POST aceptado' if ok else 'Sin envío reciente / error'
        STOP.wait(1)


def notify_worker(store, usb):
    while not STOP.is_set():
        r = store.pending()
        if r:
            hora = dt.datetime.fromtimestamp(r['start'], TZ).strftime('%d/%m %H:%M')
            msg = f'MIKASA · Aviso de rutina #{r["id"]}\n{r["name"]} — {r["region"]}\nHora prevista: {hora}\nResultado: {r["result"]}. {r["detail"]}.\nEs un aviso de seguimiento, no una emergencia confirmada.'
            try:
                telegram_enviar(msg, usb)
                ok = True
            except Exception as e:
                print('[Telegram] Envío fallido:', type(e).__name__, flush=True)
                ok = False
            store.sent(r['id'], ok)
            with store.lock:
                store.telegram = 'Último aviso aceptado' if ok else 'Error; reintento en 30 s'
        STOP.wait(1)


class Handler(http.server.BaseHTTPRequestHandler):
    def setup(self):
        super().setup()
        self.connection.settimeout(5)

    def log_message(self, *args):
        pass

    def send_data(self, status, data, ctype='application/json; charset=utf-8'):
        if not isinstance(data, bytes):
            data = json.dumps(data, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Access-Control-Allow-Headers', 'Content-Type')
        self.send_header('Access-Control-Allow-Methods', 'GET, POST, OPTIONS')
        self.end_headers()
        self.wfile.write(data)

    def do_OPTIONS(self):
        self.send_data(200, b'')

    def allowed_host(self):
        host = (self.headers.get('Host') or '').lower()
        return host in self.server.hosts

    def do_GET(self):
        if not self.allowed_host():
            return self.send_data(403, {'error': 'Host no permitido'})
        p = urlsplit(self.path).path
        if p == '/bringup':
            return self.send_data(200, BRINGUP_HTML.encode('utf-8'), 'text/html; charset=utf-8')
        if p in ('/', '/index.html'):
            if self.server.bringup_mode:
                return self.send_data(200, BRINGUP_HTML.encode('utf-8'), 'text/html; charset=utf-8')
            return self.send_data(200, self.server.html, 'text/html; charset=utf-8')
        if p == '/api/state':
            if self.server.bringup_mode:
                return self.send_data(503, {'error': 'Pendiente configuración inicial (bring-up)'})
            return self.send_data(200, self.server.store.state())
        return self.send_data(404, {'error': 'Ruta no disponible'})

    def do_POST(self):
        origin = self.headers.get('Origin') or ''
        host = self.headers.get('Host') or ''
        origin_ok = (origin == 'http://' + host)
        ctype = self.headers.get('Content-Type', '').split(';')[0]
        p = urlsplit(self.path).path

        if not self.allowed_host() or not origin_ok:
            return self.send_data(403, {'error': 'Origen no permitido'})

        try:
            size = int(self.headers.get('Content-Length', '0'))
            if not 0 < size <= 4096:
                raise ValueError('Tamaño inválido')
            raw = self.rfile.read(size)

            if p == '/bringup/save' and ctype == 'application/x-www-form-urlencoded':
                form = {k: v[0].strip() for k, v in parse_qs(raw.decode('utf-8')).items()}
                sensors = {}
                for reg in REGIONS:
                    u = form.get(reg, '')
                    if u:
                        parsed = urlsplit(u)
                        if parsed.scheme != 'http' or not parsed.hostname:
                            raise ValueError(f'URL inválida para {reg}')
                        sensors[reg] = u
                if not sensors:
                    raise ValueError('Configura al menos un nodo sensor')
                cfg = {
                    'sensors': sensors,
                    'node_token': form.get('node_token', ''),
                    'supabase_secret': form.get('supabase_secret', ''),
                }
                save_config(cfg, self.server.cfg_path)
                msg = '<h3>Configuración guardada en Milk-V. Reinicia el servicio para operar.</h3>'
                return self.send_data(200, msg.encode('utf-8'), 'text/html; charset=utf-8')

            if ctype != 'application/json':
                return self.send_data(403, {'error': 'Tipo de contenido no permitido'})

            body = json.loads(raw)
            if p == '/api/factory-reset':
                if body.get('confirm') != 'RESET_MIKASA':
                    raise ValueError('Confirmación inválida')
                perform_factory_reset(self.server.db_path, self.server.cfg_path)
                threading.Thread(target=lambda: (time.sleep(0.3), STOP.set(), self.server.shutdown()), daemon=True).start()
                return self.send_data(200, {'ok': True, 'status': 'factory_reset_completed'})

            if self.server.bringup_mode:
                return self.send_data(503, {'error': 'Sistema en modo bring-up'})

            if p == '/api/rules':
                return self.send_data(201, self.server.store.add_rule(body))
            if p == '/api/rules/disable' and type(body.get('id')) is int:
                self.server.store.disable(body['id'])
                return self.send_data(200, {'ok': True})
            return self.send_data(404, {'error': 'Ruta no disponible'})
        except (ValueError, TypeError, AttributeError) as e:
            return self.send_data(400, {'error': str(e)})


def sync_once(store, rutinas):
    for r in rutinas:
        cid = r.get('id')
        if type(cid) is not int:
            continue
        try:
            with store.lock, store.db() as c:
                existing = c.execute('SELECT id,enabled FROM rules WHERE cloud_id=?', (cid,)).fetchone()
            if not r.get('enabled', True):
                if existing and existing['enabled']:
                    store.disable(existing['id'])
            elif not existing:
                store.add_rule(dict(name=r['name'], region=r['region'], hhmm=r['hhmm'], grace=int(r['grace'])), cloud_id=cid)
                print(f"[Rutinas Cloud] Sincronizada #{cid}: {r['name']}", flush=True)
        except Exception as exc:
            print(f"[Rutinas Cloud] Error #{cid}: {exc}", flush=True)


def sync_rutinas_worker(store, usb):
    while not STOP.is_set():
        try:
            rutinas = obtener_rutinas(usb=usb)
            if isinstance(rutinas, list):
                sync_once(store, rutinas)
        except Exception as exc:
            print('[Rutinas Cloud] Error:', type(exc).__name__, flush=True)
        STOP.wait(2)


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True
    bringup_mode = False
    cfg_path = str(DEFAULT_CFG_PATH)
    db_path = str(Path.home() / '.local/share/mikasa/rutinas_publico.sqlite3')

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bind', default='127.0.0.1')
    p.add_argument('--port', type=int, default=8081)
    p.add_argument('--sensor', action='append', default=[], help='Entrada=http://IP/estado; Bano=http://IP/presencia; Habitacion=http://IP/estado')
    p.add_argument('--usb', action='store_true')
    p.add_argument('--sin-cloud', action='store_true')
    p.add_argument('--sin-telegram', action='store_true')
    p.add_argument('--bringup', action='store_true', help='Inicia asistente web de configuración inicial')
    p.add_argument('--factory-reset', action='store_true', help='Borra SQLite y credenciales locales para volver al bring-up')
    p.add_argument('--config', default=str(DEFAULT_CFG_PATH))
    p.add_argument('--interval', type=float, default=.2)
    p.add_argument('--db', default=str(Path.home() / '.local/share/mikasa/rutinas_publico.sqlite3'))
    args = p.parse_args()

    if args.bind != '127.0.0.1':
        p.error('Esta API local debe permanecer en loopback')

    if args.factory_reset:
        perform_factory_reset(args.db, args.config)
        return

    os.umask(0o077)
    saved_cfg = load_config(args.config)
    if saved_cfg.get('node_token') and not os.environ.get('MIKASA_NODE_TOKEN'):
        os.environ['MIKASA_NODE_TOKEN'] = saved_cfg['node_token']
    if saved_cfg.get('supabase_secret') and not os.environ.get('MIKASA_SUPABASE_SECRET'):
        os.environ['MIKASA_SUPABASE_SECRET'] = saved_cfg['supabase_secret']

    sensors = {}
    if args.sensor:
        for item in args.sensor:
            n, sep, u = item.partition('=')
            parsed = urlsplit(u)
            if not sep or n not in REGIONS or n in sensors or parsed.scheme != 'http' or not parsed.hostname or parsed.username or parsed.password:
                p.error('Sensor inválido: Entrada, Bano o Habitacion=http://IP/ruta')
            sensors[n] = u
    elif isinstance(saved_cfg.get('sensors'), dict):
        sensors = {k: v for k, v in saved_cfg['sensors'].items() if k in REGIONS}

    bringup_mode = args.bringup or not sensors
    server = Server((args.bind, args.port), Handler)
    server.hosts = {f'{args.bind}:{args.port}'}
    server.bringup_mode = bringup_mode
    server.cfg_path = args.config
    server.db_path = args.db

    if bringup_mode:
        print(f'MIKASA en modo BRING-UP: abre http://{args.bind}:{args.port}/bringup', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            STOP.set()
            server.server_close()
        return

    if not args.sin_cloud and not os.environ.get('MIKASA_SUPABASE_SECRET', '').startswith('sb_secret_'):
        p.error('Define MIKASA_SUPABASE_SECRET o usa --sin-cloud')
    if not .2 <= args.interval <= 2:
        p.error('--interval entre 0.2 y 2 segundos')

    store = Store(args.db, sensors)
    server.store = store
    server.html = Path(__file__).with_name('index.html').read_bytes()
    if args.sin_cloud:
        store.cloud = 'Desactivado'
    if args.sin_telegram:
        store.telegram = 'Desactivado: avisos pendientes'

    workers = [(sensor_worker, (store, n, u, args.interval)) for n, u in sensors.items()] + [(scheduler, (store,)), (telemetry_worker, (store,))]
    if not args.sin_cloud:
        workers.append((cloud_worker, (store, args.usb)))
        workers.append((sync_rutinas_worker, (store, args.usb)))
    if not args.sin_telegram:
        workers.append((notify_worker, (store, args.usb)))
    for target, params in workers:
        threading.Thread(target=target, args=params, daemon=True).start()

    print(f'MIKASA local: http://{args.bind}:{args.port}/ | Colombia | DB: {args.db}', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        STOP.set()
        server.server_close()


if __name__ == '__main__':
    main()
