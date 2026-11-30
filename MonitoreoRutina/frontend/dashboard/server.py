from http.server import HTTPServer, BaseHTTPRequestHandler
from datetime import datetime
import json
import time

GATEWAY_TIMEOUT = 10
MAX_HISTORIAL_SENSOR = 40

estado_gateway = {
    "nombre": None,
    "ultimo_visto": 0,
    "hora": "--",
    "nodos": {},
}

historial_sensores = {}
alertas_log = []

HTML_DASHBOARD = """<!DOCTYPE html>
<html lang="es">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Hogar Seguro · Monitor de Bienestar</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; font-family: 'Segoe UI', system-ui, -apple-system, sans-serif; }
    body { background: #F5F2EB; color: #18181B; min-height: 100vh; padding: 1.25rem; }

    /* App Shell */
    .shell { max-width: 1240px; margin: 0 auto; background: #FBF9F4; border-radius: 28px; padding: 1rem; display: grid; grid-template-columns: 210px 1fr 290px; gap: 1.25rem; min-height: calc(100vh - 2.5rem); box-shadow: 0 20px 50px rgba(24, 24, 27, 0.07); border: 1px solid #EAE5D9; }
    @media (max-width: 1020px) { .shell { grid-template-columns: 1fr; } .sidebar { flex-direction: row; flex-wrap: wrap; } }

    /* Dark Sidebar */
    .sidebar { background: #161618; color: #F4F4F5; border-radius: 22px; padding: 1.5rem 1.1rem; display: flex; flex-direction: column; justify-content: space-between; }
    .logo { font-size: 1.35rem; font-weight: 800; letter-spacing: -0.02em; margin-bottom: 2rem; display: flex; align-items: center; gap: 0.5rem; }
    .logo-dot { width: 12px; height: 12px; border-radius: 50%; background: #A3BE73; display: inline-block; }
    .nav-group { display: flex; flex-direction: column; gap: 0.4rem; }
    .nav-label { font-size: 0.72rem; text-transform: uppercase; letter-spacing: 0.08em; color: #71717A; margin: 0.75rem 0 0.35rem 0.65rem; }
    .nav-item { background: transparent; border: none; color: #A1A1AA; text-align: left; padding: 0.7rem 0.85rem; border-radius: 12px; font-size: 0.9rem; font-weight: 500; cursor: pointer; transition: all 0.15s; display: flex; align-items: center; gap: 0.6rem; }
    .nav-item:hover { background: #27272A; color: #FAFAFA; }
    .nav-item.active { background: #27272A; color: #FFFFFF; font-weight: 600; }
    .gw-status-box { background: #222225; border-radius: 14px; padding: 0.85rem; font-size: 0.8rem; color: #A1A1AA; }
    .dot { width: 8px; height: 8px; border-radius: 50%; display: inline-block; margin-right: 0.4rem; }
    .dot.green { background: #86EFAC; }
    .dot.red { background: #FCA5A5; }
    .dot.gray { background: #71717A; }

    /* Center Main */
    .main { padding: 0.5rem 0.25rem; display: flex; flex-direction: column; gap: 1.25rem; }
    .greeting h1 { font-size: 1.75rem; font-weight: 800; letter-spacing: -0.02em; color: #18181B; }
    .greeting p { color: #71717A; font-size: 0.92rem; margin-top: 0.25rem; }

    /* Hero Banner */
    .hero { border-radius: 22px; padding: 1.4rem 1.6rem; display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap; gap: 1rem; transition: all 0.25s; }
    .hero.ok { background: #DCE8C6; color: #1E2E14; }
    .hero.alert { background: #FAD2D2; color: #5C1414; animation: softPulse 2s infinite; }
    .hero.waiting { background: #EFECE3; color: #3F3F46; }
    @keyframes softPulse { 0%, 100% { box-shadow: 0 0 0 0 rgba(239, 68, 68, 0.25); } 50% { box-shadow: 0 0 0 8px rgba(239, 68, 68, 0); } }
    .hero-title { font-size: 1.45rem; font-weight: 800; }
    .hero-desc { font-size: 0.92rem; opacity: 0.85; margin-top: 0.2rem; }

    /* Buttons */
    .btn { border: none; border-radius: 999px; padding: 0.65rem 1.2rem; font-size: 0.85rem; font-weight: 600; cursor: pointer; display: inline-flex; align-items: center; gap: 0.45rem; transition: transform 0.15s, opacity 0.2s; }
    .btn:active { transform: scale(0.97); }
    .btn-dark { background: #18181B; color: #FFFFFF; }
    .btn-dark:hover { opacity: 0.9; }
    .btn-dark.active { background: #2563EB; }
    .btn-soft { background: #EFECE3; color: #18181B; }
    .btn-soft:hover { background: #E5E0D3; }

    /* Pastel Bento Grid for Regions */
    .section-title { font-size: 0.95rem; font-weight: 700; color: #27272A; display: flex; justify-content: space-between; align-items: center; }
    .section-title span { font-size: 0.8rem; font-weight: 500; color: #71717A; }
    .bento-grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(230px, 1fr)); gap: 1rem; }
    .region-card { border-radius: 22px; padding: 1.25rem; cursor: pointer; transition: transform 0.18s, box-shadow 0.18s; position: relative; overflow: hidden; }
    .region-card:hover { transform: translateY(-3px); box-shadow: 0 12px 24px rgba(24, 24, 27, 0.08); }
    .pastel-0 { background: #F7DF7C; } /* Amarillo cálido */
    .pastel-1 { background: #F5C2E0; } /* Rosa pastel */
    .pastel-2 { background: #B8D0F2; } /* Azul cielo */
    .pastel-3 { background: #BDD39B; } /* Verde salvia */
    .region-card.has-alert { background: #FCA5A5 !important; }
    .region-card.offline { background: #EAE6DC !important; opacity: 0.7; }

    .card-top { display: flex; justify-content: space-between; align-items: center; margin-bottom: 0.65rem; }
    .region-name { font-size: 1.15rem; font-weight: 800; color: #18181B; }
    .pill { font-size: 0.72rem; font-weight: 700; padding: 0.25rem 0.65rem; border-radius: 999px; background: rgba(255,255,255,0.65); color: #18181B; }
    .pill.alert { background: #7F1D1D; color: #FFFFFF; }
    .pill.off { background: rgba(24,24,27,0.12); color: #52525B; }
    .region-desc { font-size: 0.84rem; color: #27272A; opacity: 0.85; margin-bottom: 0.9rem; }
    .sensor-pills { display: flex; flex-wrap: wrap; gap: 0.4rem; }
    .sensor-pill { background: rgba(255,255,255,0.6); border-radius: 10px; padding: 0.35rem 0.6rem; font-size: 0.78rem; color: #3F3F46; }
    .sensor-pill b { color: #18181B; }

    /* Detail View */
    .sensor-card { background: #FFFFFF; border: 1px solid #EAE5D9; border-radius: 18px; padding: 1.15rem; cursor: pointer; transition: all 0.18s; }
    .sensor-card:hover { border-color: #18181B; transform: translateY(-2px); }
    .sensor-card.selected { background: #18181B; color: #FFFFFF; border-color: #18181B; }
    .sensor-card.selected .s-label, .sensor-card.selected .s-hint { color: #A1A1AA; }
    .s-label { font-size: 0.78rem; font-weight: 600; text-transform: uppercase; letter-spacing: 0.04em; color: #71717A; }
    .s-val { font-size: 1.9rem; font-weight: 800; margin: 0.25rem 0; }
    .s-hint { font-size: 0.78rem; color: #71717A; }

    /* Chart Card */
    .chart-card { background: #FFFFFF; border: 1px solid #EAE5D9; border-radius: 22px; padding: 1.25rem; }
    .chart-head { display: flex; justify-content: space-between; align-items: center; margin-bottom: 0.85rem; }
    canvas { width: 100%; height: 230px; display: block; }

    /* Right Panel */
    .right-panel { background: #F4F1E8; border-radius: 22px; padding: 1.25rem; display: flex; flex-direction: column; gap: 1.15rem; }
    .audio-card { background: #FFFFFF; border-radius: 18px; padding: 1.1rem; border: 1px solid #EAE5D9; }
    .audio-card h3 { font-size: 0.95rem; font-weight: 700; margin-bottom: 0.35rem; }
    .audio-card p { font-size: 0.8rem; color: #71717A; margin-bottom: 0.85rem; }
    .wave-box { display: none; align-items: center; gap: 0.6rem; background: #EEF2FF; color: #1E40AF; padding: 0.55rem 0.75rem; border-radius: 12px; font-size: 0.8rem; font-weight: 600; margin-bottom: 0.75rem; }
    .wave-box.visible { display: flex; }
    .wave { display: inline-flex; align-items: center; gap: 3px; height: 16px; }
    .wave span { width: 3px; background: #2563EB; border-radius: 2px; animation: waveAnim 1s infinite ease-in-out; }
    .wave span:nth-child(2) { animation-delay: 0.15s; }
    .wave span:nth-child(3) { animation-delay: 0.3s; }
    @keyframes waveAnim { 0%, 100% { height: 4px; } 50% { height: 16px; } }

    .timeline { display: flex; flex-direction: column; gap: 0.65rem; max-height: 360px; overflow-y: auto; }
    .tl-item { background: #FFFFFF; border-radius: 14px; padding: 0.8rem 0.9rem; border: 1px solid #EAE5D9; }
    .tl-top { display: flex; justify-content: space-between; font-size: 0.78rem; color: #71717A; margin-bottom: 0.25rem; }
    .tl-region { font-weight: 700; color: #B91C1C; }
    .tl-msg { font-size: 0.85rem; color: #27272A; }
    .empty { color: #71717A; font-size: 0.85rem; text-align: center; padding: 1.25rem; }
  </style>
</head>
<body>
  <div class="shell">
    <!-- Sidebar -->
    <aside class="sidebar">
      <div>
        <div class="logo"><span class="logo-dot"></span> HogarSeguro</div>
        <div class="nav-label">General</div>
        <div class="nav-group">
          <button class="nav-item active" id="navHome" onclick="volverInicio()">🏠 Resumen</button>
          <button class="nav-item" onclick="toggleAudio('Hogar')">🎙️ Micrófono</button>
        </div>
      </div>
      <div class="gw-status-box" id="gwStatusBox">
        <span class="dot gray"></span>Esperando gateway...
      </div>
    </aside>

    <!-- Main Content -->
    <main class="main">
      <!-- VISTA 1: Resumen -->
      <div id="viewHome">
        <div class="greeting" style="margin-bottom:1.1rem;">
          <h1 id="greetingTitle">Bienvenido al monitor</h1>
          <p>Seguimiento en tiempo real del bienestar en cada región del hogar.</p>
        </div>

        <div class="hero waiting" id="heroBanner" style="margin-bottom:1.25rem;">
          <div>
            <div class="hero-title" id="heroTitle">Conectando...</div>
            <div class="hero-desc" id="heroDesc">Esperando lecturas de las regiones</div>
          </div>
          <button class="btn btn-dark" id="btnMicHero" onclick="toggleAudio('Hogar')">🎙️ Escuchar ambiente</button>
        </div>

        <div class="section-title" style="margin-bottom:0.85rem;">
          Regiones del hogar <span>Haz clic en una región para ver sensores y gráficas</span>
        </div>
        <div class="bento-grid" id="regionsGrid">
          <div class="empty">Esperando datos del gateway...</div>
        </div>
      </div>

      <!-- VISTA 2: Detalle de Región -->
      <div id="viewRegion" style="display:none;">
        <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:1rem;flex-wrap:wrap;gap:0.5rem;">
          <button class="btn btn-soft" onclick="volverInicio()">← Volver al resumen</button>
          <button class="btn btn-dark" onclick="toggleAudio(regionSeleccionada)">🎙️ Escuchar esta región</button>
        </div>

        <div class="greeting" style="margin-bottom:1rem;">
          <h1 id="detailTitle">Región</h1>
          <p>Selecciona un sensor para ver su gráfica de comportamiento.</p>
        </div>

        <div class="bento-grid" id="sensorsGrid" style="margin-bottom:1.25rem;"></div>

        <div class="chart-card" id="chartPanel" style="display:none;">
          <div class="chart-head">
            <strong id="chartTitle">Historial del sensor</strong>
            <span id="chartRange" style="font-size:0.8rem;color:#71717A;"></span>
          </div>
          <canvas id="sensorChart" width="760" height="230"></canvas>
        </div>
      </div>
    </main>

    <!-- Right Panel -->
    <aside class="right-panel">
      <div class="audio-card">
        <h3>Audio en vivo</h3>
        <p>Escucha el micrófono del hogar en cualquier momento para confirmar que todo esté bien.</p>
        <div class="wave-box" id="waveBox">
          <div class="wave"><span></span><span></span><span></span></div>
          <span id="waveText">Escuchando...</span>
        </div>
        <button class="btn btn-dark" style="width:100%;justify-content:center;" id="btnMicSide" onclick="toggleAudio('Hogar')">🎙️ Activar micrófono</button>
      </div>

      <div>
        <div class="section-title" style="margin-bottom:0.75rem;">Alertas de hoy</div>
        <div class="timeline" id="alertsTimeline">
          <div class="empty">Sin alertas registradas. Todo tranquilo.</div>
        </div>
      </div>
    </aside>
  </div>

  <script>
    let ultimoEstado = null;
    let regionSeleccionada = null;
    let sensorSeleccionado = null;
    let audioActivo = false;
    let audioOrigen = 'Hogar';

    function escapeHtml(text) {
      const div = document.createElement('div');
      div.textContent = String(text);
      return div.innerHTML;
    }

    function toggleAudio(origen) {
      if (origen && (!audioActivo || audioOrigen !== origen)) {
        audioActivo = true;
        audioOrigen = origen;
      } else {
        audioActivo = !audioActivo;
      }
      const waveBox = document.getElementById('waveBox');
      const waveText = document.getElementById('waveText');
      const btnHero = document.getElementById('btnMicHero');
      const btnSide = document.getElementById('btnMicSide');

      if (audioActivo) {
        waveBox.classList.add('visible');
        waveText.textContent = `Escuchando: ${audioOrigen}`;
        btnHero.classList.add('active');
        btnHero.textContent = '🔊 Escuchando...';
        btnSide.classList.add('active');
        btnSide.textContent = 'Detener audio';
      } else {
        waveBox.classList.remove('visible');
        btnHero.classList.remove('active');
        btnHero.textContent = '🎙️ Escuchar ambiente';
        btnSide.classList.remove('active');
        btnSide.textContent = '🎙️ Activar micrófono';
      }
    }

    function abrirRegion(nombre) {
      regionSeleccionada = nombre;
      sensorSeleccionado = null;
      document.getElementById('viewHome').style.display = 'none';
      document.getElementById('viewRegion').style.display = 'block';
      document.getElementById('chartPanel').style.display = 'none';
      renderRegionDetalle();
    }

    function volverInicio() {
      regionSeleccionada = null;
      sensorSeleccionado = null;
      document.getElementById('viewRegion').style.display = 'none';
      document.getElementById('viewHome').style.display = 'block';
    }

    function seleccionarSensor(sensor) {
      sensorSeleccionado = sensor;
      renderRegionDetalle();
    }

    function renderHome() {
      if (!ultimoEstado) return;
      const { gateway, nodos, alertas } = ultimoEstado;
      const entries = Object.entries(nodos);

      const gwBox = document.getElementById('gwStatusBox');
      if (gateway.nombre) {
        gwBox.innerHTML = gateway.conectado
          ? `<span class="dot green"></span>Conectado · ${gateway.hora}`
          : `<span class="dot red"></span>Sin señal (${gateway.segundos_inactivo}s)`;
      }

      const hero = document.getElementById('heroBanner');
      const title = document.getElementById('heroTitle');
      const desc = document.getElementById('heroDesc');
      const alertasActivas = entries.filter(([_, info]) => gateway.conectado && info.conectado && info.alerta);

      if (!gateway.nombre) {
        hero.className = 'hero waiting';
        title.textContent = 'Esperando señal...';
        desc.textContent = 'Aún no se reciben datos de las regiones';
      } else if (!gateway.conectado) {
        hero.className = 'hero alert';
        title.textContent = 'Sin conexión con el hogar';
        desc.textContent = `El gateway no responde hace ${gateway.segundos_inactivo} segundos.`;
      } else if (alertasActivas.length > 0) {
        hero.className = 'hero alert';
        const [reg, info] = alertasActivas[0];
        title.textContent = '⚠️ Actividad inusual detectada';
        desc.textContent = `En ${reg}: ${info.alerta}`;
      } else {
        hero.className = 'hero ok';
        title.textContent = '✓ Todo bien';
        desc.textContent = `Comportamiento normal en ${entries.length} regiones monitoreadas.`;
      }

      const grid = document.getElementById('regionsGrid');
      if (entries.length > 0) {
        grid.innerHTML = entries.map(([nombre, info], idx) => {
          const online = gateway.conectado && info.conectado;
          const tieneAlerta = online && info.alerta;
          const pillClass = !online ? 'off' : (tieneAlerta ? 'alert' : '');
          const pillText = !online ? 'Sin conexión' : (tieneAlerta ? 'Alerta' : 'Normal');
          const summary = !online
            ? 'Este nodo no está enviando datos.'
            : (tieneAlerta ? info.alerta : 'Actividad dentro de lo normal.');

          const pills = Object.entries(info.sensores || {}).map(([s, v]) =>
            `<span class="sensor-pill">${escapeHtml(s.replaceAll('_', ' '))}: <b>${escapeHtml(v)}</b></span>`
          ).join('');

          return `
            <div class="region-card pastel-${idx % 4} ${!online ? 'offline' : ''} ${tieneAlerta ? 'has-alert' : ''}" onclick="abrirRegion('${escapeHtml(nombre)}')">
              <div class="card-top">
                <span class="region-name">${escapeHtml(nombre)}</span>
                <span class="pill ${pillClass}">${pillText}</span>
              </div>
              <div class="region-desc">${escapeHtml(summary)}</div>
              <div class="sensor-pills">${pills}</div>
            </div>
          `;
        }).join('');
      }

      const tl = document.getElementById('alertsTimeline');
      if (alertas.length > 0) {
        tl.innerHTML = alertas.map(a => `
          <div class="tl-item">
            <div class="tl-top">
              <span class="tl-region">${escapeHtml(a.region)}</span>
              <span>${a.hora}</span>
            </div>
            <div class="tl-msg">${escapeHtml(a.mensaje)}</div>
          </div>
        `).join('');
      }
    }

    function renderRegionDetalle() {
      if (!ultimoEstado || !regionSeleccionada) return;
      const info = ultimoEstado.nodos[regionSeleccionada];
      if (!info) return;

      document.getElementById('detailTitle').textContent = regionSeleccionada;
      const grid = document.getElementById('sensorsGrid');
      const sensores = Object.entries(info.sensores || {});

      grid.innerHTML = sensores.map(([sNombre, sVal]) => `
        <div class="sensor-card ${sensorSeleccionado === sNombre ? 'selected' : ''}" onclick="seleccionarSensor('${escapeHtml(sNombre)}')">
          <div class="s-label">${escapeHtml(sNombre.replaceAll('_', ' '))}</div>
          <div class="s-val">${escapeHtml(sVal)}</div>
          <div class="s-hint">Clic para ver historial</div>
        </div>
      `).join('');

      if (sensorSeleccionado) {
        const serie = (ultimoEstado.historial_sensores[regionSeleccionada] || {})[sensorSeleccionado] || [];
        document.getElementById('chartPanel').style.display = 'block';
        document.getElementById('chartTitle').textContent = `${sensorSeleccionado.replaceAll('_', ' ')} · ${regionSeleccionada}`;
        dibujarGrafica(serie);
      }
    }

    function dibujarGrafica(serie) {
      const canvas = document.getElementById('sensorChart');
      const ctx = canvas.getContext('2d');
      const w = canvas.width;
      const h = canvas.height;
      ctx.clearRect(0, 0, w, h);

      const puntos = serie.filter(p => typeof p.valor === 'number');
      if (puntos.length < 2) {
        ctx.fillStyle = '#71717A';
        ctx.font = '14px Segoe UI, sans-serif';
        ctx.fillText('Esperando más lecturas para dibujar la curva...', 20, h / 2);
        return;
      }

      const vals = puntos.map(p => p.valor);
      let min = Math.min(...vals);
      let max = Math.max(...vals);
      if (min === max) { min -= 1; max += 1; }
      document.getElementById('chartRange').textContent = `Mín: ${min.toFixed(1)} · Máx: ${max.toFixed(1)}`;

      const padL = 46, padR = 20, padT = 20, padB = 30;
      const gw = w - padL - padR;
      const gh = h - padT - padB;

      // Grid horizontal sutil
      ctx.strokeStyle = '#EAE5D9';
      ctx.lineWidth = 1;
      for (let i = 0; i <= 4; i++) {
        const y = padT + (gh * i) / 4;
        ctx.beginPath();
        ctx.moveTo(padL, y);
        ctx.lineTo(w - padR, y);
        ctx.stroke();

        const labelVal = (max - ((max - min) * i) / 4).toFixed(1);
        ctx.fillStyle = '#71717A';
        ctx.font = '11px Segoe UI, sans-serif';
        ctx.fillText(labelVal, 6, y + 4);
      }

      const coords = puntos.map((p, idx) => ({
        x: padL + (gw * idx) / (puntos.length - 1),
        y: padT + gh - ((p.valor - min) / (max - min)) * gh,
      }));

      // Área rellena con degradado cálido
      const grad = ctx.createLinearGradient(0, padT, 0, padT + gh);
      grad.addColorStop(0, 'rgba(234, 154, 72, 0.35)');
      grad.addColorStop(1, 'rgba(234, 154, 72, 0.02)');

      ctx.beginPath();
      ctx.moveTo(coords[0].x, padT + gh);
      ctx.lineTo(coords[0].x, coords[0].y);
      for (let i = 0; i < coords.length - 1; i++) {
        const xc = (coords[i].x + coords[i + 1].x) / 2;
        const yc = (coords[i].y + coords[i + 1].y) / 2;
        ctx.quadraticCurveTo(coords[i].x, coords[i].y, xc, yc);
      }
      ctx.lineTo(coords[coords.length - 1].x, coords[coords.length - 1].y);
      ctx.lineTo(coords[coords.length - 1].x, padT + gh);
      ctx.closePath();
      ctx.fillStyle = grad;
      ctx.fill();

      // Curva suave
      ctx.beginPath();
      ctx.moveTo(coords[0].x, coords[0].y);
      for (let i = 0; i < coords.length - 1; i++) {
        const xc = (coords[i].x + coords[i + 1].x) / 2;
        const yc = (coords[i].y + coords[i + 1].y) / 2;
        ctx.quadraticCurveTo(coords[i].x, coords[i].y, xc, yc);
      }
      ctx.lineTo(coords[coords.length - 1].x, coords[coords.length - 1].y);
      ctx.strokeStyle = '#D97706';
      ctx.lineWidth = 2.5;
      ctx.stroke();

      // Punto final destacado
      const last = coords[coords.length - 1];
      ctx.beginPath();
      ctx.arc(last.x, last.y, 4.5, 0, Math.PI * 2);
      ctx.fillStyle = '#18181B';
      ctx.fill();

      // Horas
      ctx.fillStyle = '#71717A';
      ctx.font = '11px Segoe UI, sans-serif';
      ctx.fillText(puntos[0].hora, padL, h - 8);
      ctx.fillText(puntos[puntos.length - 1].hora, w - padR - 50, h - 8);
    }

    async function actualizar() {
      try {
        const res = await fetch('/api/datos');
        ultimoEstado = await res.json();
        renderHome();
        if (regionSeleccionada) renderRegionDetalle();
      } catch (e) {
        console.error('Error consultando datos:', e);
      }
    }

    actualizar();
    setInterval(actualizar, 1000);
  </script>
</body>
</html>
"""


class DashboardHandler(BaseHTTPRequestHandler):
    def _send_response(self, status, content_type, body):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(body.encode("utf-8"))

    def do_GET(self):
        if self.path == "/":
            self._send_response(200, "text/html; charset=utf-8", HTML_DASHBOARD)
        elif self.path == "/api/datos":
            ahora = time.time()
            inactivo = int(ahora - estado_gateway["ultimo_visto"]) if estado_gateway["ultimo_visto"] else 999
            payload = {
                "gateway": {
                    "nombre": estado_gateway["nombre"],
                    "hora": estado_gateway["hora"],
                    "segundos_inactivo": inactivo,
                    "conectado": estado_gateway["nombre"] is not None and inactivo <= GATEWAY_TIMEOUT,
                },
                "nodos": estado_gateway["nodos"],
                "historial_sensores": historial_sensores,
                "alertas": alertas_log,
            }
            self._send_response(200, "application/json", json.dumps(payload))
        else:
            self._send_response(404, "text/plain", "No encontrado")

    def do_POST(self):
        if self.path == "/gateway":
            length = int(self.headers.get("Content-Length", 0))
            raw_body = self.rfile.read(length).decode("utf-8")

            try:
                data = json.loads(raw_body)
                gw_nombre = str(data.get("gateway", "milkv_duo"))
                nodos_recibidos = data.get("nodos", {})
            except json.JSONDecodeError:
                self._send_response(400, "application/json", '{"error":"JSON invalido"}')
                return

            hora = datetime.now().strftime("%H:%M:%S")
            estado_gateway["nombre"] = gw_nombre
            estado_gateway["ultimo_visto"] = time.time()
            estado_gateway["hora"] = hora
            estado_gateway["nodos"] = nodos_recibidos

            for region, info in nodos_recibidos.items():
                if not info.get("conectado", True):
                    continue
                sensores = info.get("sensores", {})
                if region not in historial_sensores:
                    historial_sensores[region] = {}
                for s_nombre, s_val in sensores.items():
                    if isinstance(s_val, (int, float)):
                        serie = historial_sensores[region].setdefault(s_nombre, [])
                        serie.append({"hora": hora, "valor": s_val})
                        if len(serie) > MAX_HISTORIAL_SENSOR:
                            del serie[0]

                alerta = info.get("alerta")
                if alerta:
                    if not alertas_log or alertas_log[0]["region"] != region or alertas_log[0]["mensaje"] != alerta:
                        alertas_log.insert(0, {"region": region, "mensaje": alerta, "hora": hora})
                        del alertas_log[20:]

            print(f"[{hora}] Gateway '{gw_nombre}' -> {len(nodos_recibidos)} regiones")
            self._send_response(200, "application/json", '{"status":"ok"}')
        else:
            self._send_response(404, "text/plain", "No encontrado")

    def log_message(self, format, *args):
        if "/api/datos" not in args[0]:
            super().log_message(format, *args)


if __name__ == "__main__":
    host = "0.0.0.0"
    port = 8000
    print(f"HogarSeguro Dashboard listo en: http://localhost:{port}")
    print(f"Endpoint para Milk-V Duo (o simulador ESP32): http://192.168.1.11:{port}/gateway")
    HTTPServer((host, port), DashboardHandler).serve_forever()
