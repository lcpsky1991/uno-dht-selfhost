#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
玩客云 · 家庭面板
  温湿度看板（数据源 dht-server）+ 24h 曲线 + 双路继电器控制 + 服务状态 + 阈值告警
  纯标准库实现，常驻内存 < 20MB

配置：同目录 config.json（字段见 DEFAULTS）
启动：python3 panel.py
"""
import json
import os
import re
import subprocess
import time
import urllib.request
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

BASE = os.path.dirname(os.path.abspath(__file__))
CONF_PATH = os.path.join(BASE, "config.json")

DEFAULTS = {
    "listen": "127.0.0.1",
    "port": 8090,
    "dht_api": "http://127.0.0.1:8080",
    "relay_ip": "",
    "relay_timeout": 1.5,
    "thresholds": {"temp_high": 32, "temp_low": 10, "hum_low": 10, "hum_high": 85},
    "services": ["nginx", "php8.2-fpm", "lcp-client", "vaultwarden",
                 "syncthing", "tailscaled", "dht-server", "dht-bridge", "home-panel"],
}

_RANGES = ("1h", "6h", "24h", "7d", "all")
_CACHE = {"ip": "", "t": 0.0, "v": None}


# ---------------------------------------------------------------- config

def load_conf():
    cfg = json.loads(json.dumps(DEFAULTS))
    try:
        with open(CONF_PATH, encoding="utf-8") as f:
            user = json.load(f)
        for k, v in user.items():
            if isinstance(v, dict) and isinstance(cfg.get(k), dict):
                cfg[k].update(v)
            else:
                cfg[k] = v
    except FileNotFoundError:
        pass
    except Exception as e:
        print("[WARN] config.json:", e, flush=True)
    return cfg


# ---------------------------------------------------------------- helpers

def http_text(url, timeout=3.0):
    req = urllib.request.Request(url, headers={"User-Agent": "home-panel/1.0"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read().decode("utf-8", "replace")


def http_json(url, timeout=3.0):
    return json.loads(http_text(url, timeout))


def service_active(name):
    try:
        r = subprocess.run(["systemctl", "is-active", name],
                           capture_output=True, text=True, timeout=2)
        return r.stdout.strip() == "active"
    except Exception:
        return False


def relay_cached(cfg):
    """GET 继电器首页解析 D1/D2 状态（带 2 秒缓存，别把 ESP8266 打爆）"""
    ip = (cfg.get("relay_ip") or "").strip()
    if not ip:
        return {"configured": False, "online": False, "ip": "",
                "d1": "unknown", "d2": "unknown"}
    now = time.time()
    c = _CACHE
    if c["ip"] == ip and (now - c["t"]) < 2.0 and c["v"] is not None:
        return c["v"]
    v = {"configured": True, "online": False, "ip": ip,
         "d1": "unknown", "d2": "unknown"}
    try:
        html = http_text("http://%s/" % ip, timeout=float(cfg.get("relay_timeout", 1.5)))
        v["online"] = True
        m1 = re.search(r"D1\s*-\s*信息\s*([开关])", html)
        m2 = re.search(r"D2\s*-\s*信息\s*([开关])", html)
        if m1:
            v["d1"] = "on" if m1.group(1) == "开" else "off"
        if m2:
            v["d2"] = "on" if m2.group(1) == "开" else "off"
    except Exception:
        pass
    _CACHE.update(ip=ip, t=now, v=v)
    return v


def relay_set(cfg, ch, action):
    ip = (cfg.get("relay_ip") or "").strip()
    if not ip:
        raise ValueError("relay not configured (relay_ip is empty)")
    url = "http://%s/%s/%s" % (ip, ch, action)
    http_text(url, timeout=float(cfg.get("relay_timeout", 1.5)))
    _CACHE["t"] = 0.0  # 立即失效，下次读回真实状态


# ---------------------------------------------------------------- status

def fmt_num(v):
    return ("%g" % round(float(v), 1))


def build_status(cfg):
    th = cfg["thresholds"]
    out = {"now": datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
           "dht": None, "alerts": [], "thresholds": th,
           "relay": relay_cached(cfg), "services": []}
    try:
        d = http_json(cfg["dht_api"].rstrip("/") + "/api/latest", timeout=2.5)
        if d and "temp" in d and "hum" in d:
            out["dht"] = d
            t, h = float(d["temp"]), float(d["hum"])
            if th.get("temp_high") is not None and t >= float(th["temp_high"]):
                out["alerts"].append({"level": "err",
                                      "text": "温度偏高 %s℃（阈值 %s℃）" % (fmt_num(t), fmt_num(th["temp_high"]))})
            if th.get("temp_low") is not None and t <= float(th["temp_low"]):
                out["alerts"].append({"level": "err",
                                      "text": "温度偏低 %s℃（阈值 %s℃）" % (fmt_num(t), fmt_num(th["temp_low"]))})
            if th.get("hum_low") is not None and h <= float(th["hum_low"]):
                out["alerts"].append({"level": "warn",
                                      "text": "湿度偏低 %s%%（阈值 %s%%）" % (fmt_num(h), fmt_num(th["hum_low"]))})
            if th.get("hum_high") is not None and h >= float(th["hum_high"]):
                out["alerts"].append({"level": "warn",
                                      "text": "湿度偏高 %s%%（阈值 %s%%）" % (fmt_num(h), fmt_num(th["hum_high"]))})
    except Exception:
        out["alerts"].append({"level": "warn", "text": "采集服务无响应（dht-server）"})
    for s in cfg["services"]:
        out["services"].append({"name": s, "active": service_active(s)})
    return out


# ---------------------------------------------------------------- page

PAGE = r'''<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>家庭面板 · 玩客云</title>
<style>
:root{
  --bg:#0b0f16; --panel:#141b26; --panel2:#182131; --line:#243043;
  --text:#e7edf6; --muted:#7d8ba1; --accent:#4cc2ff;
  --ok:#3ddc97; --warn:#ffb454; --err:#ff6b6b;
}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;color:var(--text);
  font-family:-apple-system,"Segoe UI","PingFang SC","Microsoft YaHei",sans-serif;
  background:radial-gradient(1100px 520px at 50% -12%,#162335 0%,var(--bg) 62%)}
.wrap{max-width:980px;margin:0 auto;padding:26px 18px 44px}
header{display:flex;align-items:flex-end;justify-content:space-between;margin-bottom:18px}
h1{font-size:21px;font-weight:600;margin:0;letter-spacing:.5px}
.sub{color:var(--muted);font-size:12px;margin-top:4px}
.grid{display:grid;gap:14px;grid-template-columns:1fr 1fr;margin-bottom:14px}
.grid2{display:grid;gap:14px;grid-template-columns:1fr 1fr;margin-bottom:14px}
@media(max-width:680px){.grid2{grid-template-columns:1fr}}
.card{background:linear-gradient(180deg,var(--panel2),var(--panel));
  border:1px solid var(--line);border-radius:14px;padding:16px 18px;
  box-shadow:0 6px 22px rgba(0,0,0,.25)}
.lbl{color:var(--muted);font-size:12px;letter-spacing:.6px;text-transform:uppercase}
.big{font-size:42px;font-weight:600;line-height:1.15;margin-top:6px;
  font-variant-numeric:tabular-nums;letter-spacing:-.5px}
.unit{font-size:16px;color:var(--muted);font-weight:400;margin-left:5px}
.muted{color:var(--muted);font-size:12px;margin-top:6px;word-break:break-all}
.chart-head{display:flex;justify-content:space-between;align-items:center;margin-bottom:8px}
.legend{font-size:12px;color:var(--muted);display:flex;align-items:center;gap:6px}
.legend .dot{display:inline-block;width:8px;height:8px;border-radius:50%;margin-left:8px}
canvas{width:100%;display:block;border-radius:8px}
.alertbar{border-radius:10px;padding:10px 14px;font-size:13px;margin-bottom:10px;border:1px solid}
.alertbar.err{background:rgba(255,107,107,.12);border-color:rgba(255,107,107,.4);color:#ffb3b3}
.alertbar.warn{background:rgba(255,180,84,.10);border-color:rgba(255,180,84,.35);color:#ffd39a}
.relay-row{display:flex;align-items:center;justify-content:space-between;
  padding:10px 0;border-bottom:1px solid rgba(255,255,255,.05)}
.relay-row:last-child{border-bottom:none}
.ch{font-weight:600;letter-spacing:.5px;margin-right:8px}
.pill{display:inline-block;font-size:11px;padding:2px 9px;border-radius:999px;font-weight:600}
.pill.on{background:rgba(61,220,151,.15);color:var(--ok);border:1px solid rgba(61,220,151,.4)}
.pill.off{background:rgba(125,139,161,.12);color:var(--muted);border:1px solid rgba(125,139,161,.3)}
.btn-group{display:flex;gap:6px}
.btn{background:#1d2838;color:var(--text);border:1px solid var(--line);border-radius:8px;
  padding:6px 16px;font-size:13px;cursor:pointer;transition:.15s}
.btn:hover{border-color:var(--accent);color:var(--accent)}
.btn.active{background:rgba(76,194,255,.15);border-color:var(--accent);color:var(--accent);font-weight:600}
.svc{display:grid;grid-template-columns:repeat(auto-fill,minmax(128px,1fr));gap:8px;margin-top:10px}
.svc-item{display:flex;align-items:center;gap:7px;font-size:12.5px;
  background:rgba(255,255,255,.03);border:1px solid rgba(255,255,255,.05);
  border-radius:8px;padding:7px 10px;color:#c8d2e2}
.svc-item .dot{width:7px;height:7px;border-radius:50%;flex:none}
.svc-item .dot.ok{background:var(--ok);box-shadow:0 0 6px rgba(61,220,151,.6)}
.svc-item .dot.bad{background:var(--err);box-shadow:0 0 6px rgba(255,107,107,.6)}
code{background:rgba(255,255,255,.07);padding:1px 5px;border-radius:4px;font-size:12px}
footer{margin-top:18px}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div>
      <h1>家庭面板</h1>
      <div class="sub">温湿度 · 继电器 · 服务状态</div>
    </div>
    <div class="sub" id="clock">--:--:--</div>
  </header>

  <div id="alerts"></div>

  <section class="grid">
    <div class="card">
      <div class="lbl">温度</div>
      <div class="big"><span id="temp">--</span><span class="unit">℃</span></div>
      <div class="muted" id="temp-meta">等待数据…</div>
    </div>
    <div class="card">
      <div class="lbl">湿度</div>
      <div class="big"><span id="hum">--</span><span class="unit">%</span></div>
      <div class="muted" id="hum-meta">等待数据…</div>
    </div>
  </section>

  <section class="card" style="margin-bottom:14px">
    <div class="chart-head">
      <div class="lbl">24 小时变化</div>
      <div class="legend"><span class="dot" style="background:#4cc2ff"></span>温度<span class="dot" style="background:#3ddc97"></span>湿度</div>
    </div>
    <canvas id="chart" height="200"></canvas>
    <div class="muted" id="chart-meta"></div>
  </section>

  <section class="grid2">
    <div class="card">
      <div class="lbl">双路继电器</div>
      <div id="relay-body" style="margin-top:6px"><div class="muted">加载中…</div></div>
    </div>
    <div class="card">
      <div class="lbl">服务状态</div>
      <div class="svc" id="services"></div>
    </div>
  </section>

  <footer class="muted">每 10 秒自动刷新 · <span id="health">--</span></footer>
</div>
<script>
const $ = s => document.querySelector(s);
const esc = s => String(s).replace(/[&<>"]/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
let histCache = null;

async function jget(url){
  const r = await fetch(url, {cache: 'no-store'});
  if (!r.ok) throw new Error('HTTP ' + r.status);
  return r.json();
}
function fmt(v, d){
  if (v === null || v === undefined || isNaN(v)) return '--';
  return Number(v).toFixed(d === undefined ? 1 : d);
}

function renderAlerts(list){
  const box = $('#alerts');
  if (!list || !list.length){ box.innerHTML = ''; return; }
  box.innerHTML = list.map(a => `<div class="alertbar ${a.level === 'err' ? 'err' : 'warn'}">${esc(a.text)}</div>`).join('');
}

function renderRelay(r){
  const body = $('#relay-body');
  if (!r.configured){
    body.innerHTML = '<div class="muted">未配置继电器。在 <code>/opt/home-panel/config.json</code> 填 <code>relay_ip</code> 后重启服务。</div>';
    return;
  }
  if (!r.online){
    body.innerHTML = `<div class="muted">继电器离线（${esc(r.ip)}）</div>`;
    return;
  }
  const row = (ch, st) => {
    const on = st === 'on';
    return `<div class="relay-row">
      <div><span class="ch">${ch}</span><span class="pill ${on ? 'on' : 'off'}">${on ? '开' : '关'}</span></div>
      <div class="btn-group">
        <button class="btn ${on ? 'active' : ''}" onclick="relay('${ch}','on')">开</button>
        <button class="btn ${!on ? 'active' : ''}" onclick="relay('${ch}','off')">关</button>
      </div>
    </div>`;
  };
  body.innerHTML = row('D1', r.d1) + row('D2', r.d2);
}

async function relay(ch, action){
  try {
    const r = await fetch('api/relay', {method: 'POST', headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({ch, action})});
    const j = await r.json();
    if (!j.ok) throw new Error(j.error || 'failed');
    setTimeout(refresh, 600);
  } catch (e){ alert('继电器操作失败: ' + e.message); }
}

function renderServices(list){
  $('#services').innerHTML = (list || []).map(s =>
    `<div class="svc-item"><span class="dot ${s.active ? 'ok' : 'bad'}"></span>${esc(s.name)}</div>`).join('');
}

async function refresh(){
  try {
    const d = await jget('api/status');
    renderAlerts(d.alerts);
    const now = new Date();
    $('#clock').textContent = now.toTimeString().slice(0, 8);
    if (d.dht){
      $('#temp').textContent = fmt(d.dht.temp);
      $('#hum').textContent = fmt(d.dht.hum);
      const meta = d.dht.ts + ' · ' + (d.dht.source || '');
      $('#temp-meta').textContent = meta;
      $('#hum-meta').textContent = meta;
    } else {
      $('#temp').textContent = '--'; $('#hum').textContent = '--';
      $('#temp-meta').textContent = 'dht-server 无响应';
      $('#hum-meta').textContent = 'dht-server 无响应';
    }
    renderRelay(d.relay);
    renderServices(d.services);
    $('#health').textContent = '数据 ' + d.now;
  } catch (e){
    $('#health').textContent = '连接失败: ' + e.message;
  }
}

async function loadHistory(){
  try {
    const rows = await jget('api/history?range=24h');
    histCache = (rows || []).slice().reverse();
    drawChart();
  } catch (e){
    $('#chart-meta').textContent = '加载曲线失败: ' + e.message;
  }
}

function drawChart(){
  const cv = document.getElementById('chart');
  if (!cv) return;
  const dpr = window.devicePixelRatio || 1;
  const W = cv.clientWidth || 800, H = 200;
  cv.width = W * dpr; cv.height = H * dpr;
  const ctx = cv.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, W, H);
  const rows = histCache || [];
  if (rows.length < 2){
    ctx.fillStyle = '#7d8ba1'; ctx.font = '13px sans-serif';
    ctx.fillText('暂无足够历史数据', 16, 34);
    return;
  }
  const padL = 44, padR = 46, padT = 14, padB = 22;
  const iw = W - padL - padR, ih = H - padT - padB;
  let pts = rows;
  if (rows.length > 150){
    const step = Math.ceil(rows.length / 150);
    pts = [];
    for (let i = 0; i < rows.length; i += step) pts.push(rows[i]);
  }
  const ts = pts.map(r => Number(r.temp)), hs = pts.map(r => Number(r.hum));
  let tmin = Math.min.apply(null, ts), tmax = Math.max.apply(null, ts);
  let hmin = Math.min.apply(null, hs), hmax = Math.max.apply(null, hs);
  const tSpan = Math.max(tmax - tmin, 1), hSpan = Math.max(hmax - hmin, 4);
  const tLo = tmin - (tSpan - (tmax - tmin)) / 2, tHi = tmax + (tSpan - (tmax - tmin)) / 2;
  const hLo = hmin - (hSpan - (hmax - hmin)) / 2, hHi = hmax + (hSpan - (hmax - hmin)) / 2;

  ctx.strokeStyle = 'rgba(255,255,255,.07)'; ctx.lineWidth = 1;
  ctx.font = '11px sans-serif';
  for (let i = 0; i <= 3; i++){
    const y = padT + ih * i / 3;
    ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(W - padR, y); ctx.stroke();
    const tv = tHi - (tHi - tLo) * i / 3;
    const hv = hHi - (hHi - hLo) * i / 3;
    ctx.fillStyle = '#58a6d6'; ctx.textAlign = 'right';
    ctx.fillText(tv.toFixed(1), padL - 6, y + 4);
    ctx.fillStyle = '#37c08a'; ctx.textAlign = 'left';
    ctx.fillText(Math.round(hv) + '%', W - padR + 6, y + 4);
  }
  const px = i => padL + iw * i / (pts.length - 1);
  const pyT = v => padT + ih * (1 - (v - tLo) / (tHi - tLo));
  const pyH = v => padT + ih * (1 - (v - hLo) / (hHi - hLo));
  const line = (getter, py, color) => {
    ctx.strokeStyle = color; ctx.lineWidth = 2; ctx.lineJoin = 'round';
    ctx.beginPath();
    pts.forEach((r, i) => {
      const x = px(i), y = py(getter(r));
      if (i) ctx.lineTo(x, y); else ctx.moveTo(x, y);
    });
    ctx.stroke();
  };
  line(r => Number(r.temp), pyT, '#4cc2ff');
  line(r => Number(r.hum), pyH, '#3ddc97');

  ctx.fillStyle = '#7d8ba1'; ctx.textAlign = 'center';
  [0, Math.floor(pts.length / 2), pts.length - 1].forEach(i => {
    const x = px(i), t = String(pts[i].ts || '').slice(11, 16);
    ctx.textAlign = i === 0 ? 'left' : (i === pts.length - 1 ? 'right' : 'center');
    ctx.fillText(t, x, H - 6);
  });
  $('#chart-meta').textContent = `${rows.length} 条记录 · 温度 ${tmin.toFixed(1)}~${tmax.toFixed(1)}℃ · 湿度 ${Math.round(hmin)}~${Math.round(hmax)}%`;
}

window.addEventListener('resize', drawChart);
refresh(); loadHistory();
setInterval(refresh, 10000);
setInterval(loadHistory, 60000);
</script>
</body>
</html>'''


# ---------------------------------------------------------------- http

class Handler(BaseHTTPRequestHandler):
    server_version = "HomePanel/1.0"

    def _send(self, code, body, ctype="application/json; charset=utf-8"):
        data = body.encode("utf-8") if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        cfg = load_conf()
        if u.path in ("/", "/index.html"):
            return self._send(200, PAGE, "text/html; charset=utf-8")
        if u.path == "/api/status":
            return self._send(200, json.dumps(build_status(cfg), ensure_ascii=False))
        if u.path == "/api/history":
            rng = q.get("range", ["24h"])[0]
            if rng not in _RANGES:
                rng = "24h"
            try:
                data = http_text(cfg["dht_api"].rstrip("/") + "/api/history?range=" + rng, timeout=6)
                return self._send(200, data)
            except Exception as e:
                return self._send(502, json.dumps({"error": str(e)[:80]}))
        return self._send(404, '{"error":"not found"}')

    def do_POST(self):
        u = urlparse(self.path)
        if u.path != "/api/relay":
            return self._send(404, '{"error":"not found"}')
        try:
            n = int(self.headers.get("Content-Length", 0))
            body = json.loads(self.rfile.read(n).decode("utf-8") or "{}")
            ch = str(body.get("ch", "")).upper()
            action = str(body.get("action", "")).lower()
            if ch not in ("D1", "D2") or action not in ("on", "off"):
                raise ValueError("ch must be D1/D2, action must be on/off")
            cfg = load_conf()
            relay_set(cfg, ch, action)
            return self._send(200, json.dumps({"ok": True, "ch": ch, "action": action}))
        except Exception as e:
            return self._send(400, json.dumps({"ok": False, "error": str(e)[:120]}, ensure_ascii=False))

    def log_message(self, *args):
        pass


def main():
    cfg = load_conf()
    host, port = cfg.get("listen", "127.0.0.1"), int(cfg.get("port", 8090))
    print("home-panel on %s:%d" % (host, port), flush=True)
    ThreadingHTTPServer((host, port), Handler).serve_forever()


if __name__ == "__main__":
    main()
