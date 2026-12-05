#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
玩客云 / Armbian 上的温湿度接收服务（Python 标准库，零第三方依赖）

接口：
    POST /env/params      body {"temperature":"23","humidity":"30","source":"..."}
                          返回 {"code":0,"msg":"ok","ts":"..."}
    GET  /               网页：当前值 + 温度/湿度曲线 + 最近 20 条记录，30 秒自动刷新
                          查询参数 ?range=1h|6h|24h|7d|all&series=temp|hum
    GET  /api/latest     JSON 最新一条
    GET  /api/history?n=50  JSON 历史（新增可选 range 参数）
    GET  /health         健康检查

存储：SQLite，默认 /opt/dht11/data/dht11.db
配置：环境变量 DHT_DB / DHT_PORT（默认 8080）/ DHT_TOKEN（可选，设置后 POST 需带 ?token= 或 X-Token 头）

曲线由服务端直接生成内联 SVG，不依赖 CDN / JS / 图表库；鼠标悬停数据点可看明细。
仅用于内网。不要把这个端口直接映射到公网。
"""

import html
import json
import os
import sqlite3
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

DB = os.environ.get("DHT_DB", "/opt/dht11/data/dht11.db")
PORT = int(os.environ.get("DHT_PORT", "8080"))
TOKEN = os.environ.get("DHT_TOKEN", "")

RANGES = [("1h", "1 小时"), ("6h", "6 小时"), ("24h", "24 小时"),
          ("7d", "7 天"), ("all", "全部")]
RANGE_MINUTES = {"1h": 60, "6h": 360, "24h": 1440, "7d": 10080}
SERIES = {
    "temp": {"label": "温度", "unit": "℃", "key": "temp", "color": "#e8543f"},
    "hum":  {"label": "湿度", "unit": "%",  "key": "hum",  "color": "#2f7fc1"},
}
MAX_POINTS = 240          # 曲线最多画的点数，超出则分桶取平均

CSS = """
body{font-family:system-ui,-apple-system,"Microsoft YaHei",sans-serif;margin:32px;background:#f6f7f9;color:#222}
h1{font-size:20px;font-weight:500;margin:0 0 20px}
h2{font-size:15px;font-weight:500;margin:0 0 12px;color:#444}
.card{display:inline-block;background:#fff;border:1px solid #e3e6ea;border-radius:12px;padding:18px 28px;margin:0 12px 20px 0;min-width:160px}
.lbl{font-size:13px;color:#777}
.v{font-size:34px;font-weight:500;margin:6px 0}
.chart{background:#fff;border:1px solid #e3e6ea;border-radius:12px;padding:18px 20px 12px;margin:0 0 22px;max-width:960px}
.chart svg{width:100%;height:auto;display:block}
.tabs{display:flex;flex-wrap:wrap;gap:8px;margin:0 0 14px;align-items:center}
.tabs a{font-size:13px;text-decoration:none;color:#555;border:1px solid #e0e4e9;background:#fafbfc;border-radius:999px;padding:5px 12px}
.tabs a:hover{border-color:#b9c2cc}
.tabs a.on{background:#2f3540;border-color:#2f3540;color:#fff}
.tabs .sep{width:1px;height:18px;background:#dfe3e8;margin:0 6px}
.tabs .tag{font-size:13px;color:#999;margin-right:2px}
.stats{font-size:13px;color:#666;margin:10px 2px 0}
.stats b{font-weight:600;color:#333}
.empty{padding:60px 0;text-align:center;color:#999;font-size:14px}
table{border-collapse:collapse;background:#fff;border:1px solid #e3e6ea;border-radius:12px;overflow:hidden}
th,td{padding:8px 16px;text-align:left;border-bottom:1px solid #eee;font-size:14px}
th{background:#f0f2f5;font-weight:500}
.muted{color:#777;font-size:13px}
"""


def connect():
    c = sqlite3.connect(DB, timeout=5)
    c.row_factory = sqlite3.Row
    return c


def init_db():
    os.makedirs(os.path.dirname(DB) or ".", exist_ok=True)
    c = connect()
    try:
        c.execute("""CREATE TABLE IF NOT EXISTS samples (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            ts TEXT NOT NULL,
            temp REAL NOT NULL,
            hum REAL NOT NULL,
            source TEXT DEFAULT '')""")
        c.execute("CREATE INDEX IF NOT EXISTS idx_id ON samples(id DESC)")
        c.execute("CREATE INDEX IF NOT EXISTS idx_ts ON samples(ts)")
        c.commit()
    finally:
        c.close()


def insert(temp, hum, source):
    ts = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    c = connect()
    try:
        c.execute("INSERT INTO samples(ts,temp,hum,source) VALUES(?,?,?,?)",
                  (ts, temp, hum, source))
        c.commit()
    finally:
        c.close()
    return ts


def latest():
    c = connect()
    try:
        r = c.execute("SELECT * FROM samples ORDER BY id DESC LIMIT 1").fetchone()
        return dict(r) if r else None
    finally:
        c.close()


def history(n):
    n = max(1, min(int(n), 500))
    c = connect()
    try:
        rows = c.execute("SELECT * FROM samples ORDER BY id DESC LIMIT ?", (n,)).fetchall()
        return [dict(r) for r in rows]
    finally:
        c.close()


def query_range(rng, limit=20000):
    """按时间范围取样本（最新在前）。rng 必须是 RANGES 里的白名单值。
    limit 放宽到 20000：桥接按 50 秒节流后 7 天约 1.2 万条，避免 7d/all 曲线被截断。"""
    mins = RANGE_MINUTES.get(rng)
    c = connect()
    try:
        if mins:
            cutoff = (datetime.now() - timedelta(minutes=mins)).strftime("%Y-%m-%d %H:%M:%S")
            rows = c.execute("SELECT * FROM samples WHERE ts >= ? ORDER BY id DESC LIMIT ?",
                             (cutoff, limit)).fetchall()
        else:
            rows = c.execute("SELECT * FROM samples ORDER BY id DESC LIMIT ?",
                              (limit,)).fetchall()
        return [dict(r) for r in rows]
    finally:
        c.close()


def count():
    c = connect()
    try:
        return c.execute("SELECT COUNT(*) FROM samples").fetchone()[0]
    finally:
        c.close()


def downsample(points, cap=MAX_POINTS):
    """时间升序的点列，超过 cap 时分桶取平均，保持曲线形状又控制 SVG 体积。"""
    if len(points) <= cap:
        return points
    out, size = [], float(len(points)) / cap
    for i in range(cap):
        a, b = int(i * size), int((i + 1) * size)
        chunk = points[a:b] or [points[-1]]
        out.append({"ts": chunk[-1]["ts"],
                    "temp": sum(x["temp"] for x in chunk) / len(chunk),
                    "hum": sum(x["hum"] for x in chunk) / len(chunk),
                    "n": len(chunk)})
    return out


def chart_svg(rows, series, rng):
    """服务端生成内联 SVG 折线/面积图；rows 为最新在前的原始记录。"""
    conf = SERIES[series]
    key, unit, color = conf["key"], conf["unit"], conf["color"]
    pts = downsample(list(reversed(rows)))
    n = len(pts)
    if n == 0:
        return '<div class="empty">该时间范围内暂无数据</div>'

    W, H = 920, 280
    L, R, T, B = 56, 18, 20, 38
    pw, ph = W - L - R, H - T - B
    vals = [p[key] for p in pts]
    lo, hi = min(vals), max(vals)
    if hi - lo < 1e-9:
        lo, hi = lo - 1.0, hi + 1.0
    pad = (hi - lo) * 0.12
    lo, hi = lo - pad, hi + pad
    y0 = T + ph

    def X(i):
        return L + (pw * i / (n - 1) if n > 1 else pw / 2.0)

    def Y(v):
        return T + ph * (hi - v) / (hi - lo)

    o = ['<svg viewBox="0 0 {} {}" role="img" aria-label="{}曲线">'.format(
        W, H, conf["label"])]
    o.append('<defs><linearGradient id="grad" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="{}" stop-opacity="0.24"/>'
            '<stop offset="100%" stop-color="{}" stop-opacity="0.02"/>'
            '</linearGradient></defs>'.format(color, color))

    # 横向网格 + Y 轴刻度
    for k in range(5):
        v = lo + (hi - lo) * k / 4.0
        y = Y(v)
        o.append('<line x1="{:.1f}" y1="{:.1f}" x2="{:.1f}" y2="{:.1f}" '
                 'stroke="#eceff3" stroke-width="1"/>'.format(L, y, W - R, y))
        o.append('<text x="{:.1f}" y="{:.1f}" text-anchor="end" font-size="11" '
                 'fill="#8a9199">{:.1f}</text>'.format(L - 8, y + 4, v))

    # X 轴时间刻度
    short = rng in ("1h", "6h")
    for j in range(5):
        i = int(round(j * (n - 1) / 4.0)) if n > 1 else 0
        label = str(pts[i]["ts"])[11:16] if short else str(pts[i]["ts"])[5:16]
        anchor = "start" if j == 0 else ("end" if j == 4 else "middle")
        o.append('<text x="{:.1f}" y="{:.1f}" text-anchor="{}" font-size="11" '
                 'fill="#8a9199">{}</text>'.format(X(i), H - 14, anchor,
                                                   html.escape(label)))

    xy = [(X(i), Y(p[key])) for i, p in enumerate(pts)]
    line = " ".join("{:.1f},{:.1f}".format(x, y) for x, y in xy)
    area = "M{:.1f},{:.1f} L{} L{:.1f},{:.1f} Z".format(
        xy[0][0], y0, " L".join("{:.1f},{:.1f}".format(x, y) for x, y in xy[1:]) or
        "{:.1f},{:.1f}".format(*xy[0]), xy[-1][0], y0)
    o.append('<path d="{}" fill="url(#grad)"/>'.format(area))
    o.append('<polyline points="{}" fill="none" stroke="{}" stroke-width="2" '
             'stroke-linejoin="round" stroke-linecap="round"/>'.format(line, color))

    # 数据点 + 原生 SVG tooltip（鼠标悬停显示时间/温度/湿度，无需 JS）。
    # 点多时按步长抽稀，最多约 60 个标记，且保证最后一个点始终可悬停。
    step = 1 if n <= 120 else (n + 59) // 60
    idxs = list(range(0, n, step))
    if idxs[-1] != n - 1:
        idxs.append(n - 1)
    for i in idxs:
        p = pts[i]
        tip = "{}  {}{:.1f}{}  湿度 {:.1f}%".format(
            p["ts"], conf["label"], p[key], unit, p["hum"])
        if p.get("n"):
            tip += "（{} 条均值）".format(p["n"])
        o.append('<circle cx="{:.1f}" cy="{:.1f}" r="3.2" fill="#fff" '
                 'stroke="{}" stroke-width="1.6"><title>{}</title></circle>'.format(
                     xy[i][0], xy[i][1], color, html.escape(tip)))
    o.append("</svg>")
    return "".join(o)


def tabs(rng, series):
    def link(label, on, r, s):
        return '<a class="{}" href="?range={}&amp;series={}">{}</a>'.format(
            "on" if on else "", r, s, label)
    o = ['<div class="tabs"><span class="tag">区间</span>']
    o += [link(label, rng == r, r, series) for r, label in RANGES]
    o.append('<span class="sep"></span><span class="tag">曲线</span>')
    o += [link(SERIES[s]["label"], series == s, rng, s) for s in ("temp", "hum")]
    o.append("</div>")
    return "".join(o)


def page(rng="24h", series="temp"):
    if rng not in dict(RANGES) and rng != "all":
        rng = "24h"
    if series not in SERIES:
        series = "temp"
    cur = latest()
    rows = history(20)
    scoped = query_range(rng)
    t = "{:.1f}".format(cur["temp"]) if cur else "--"
    h = "{:.1f}".format(cur["hum"]) if cur else "--"
    ts = html.escape(cur["ts"]) if cur else "暂无数据"
    tr = "".join(
        "<tr><td>{}</td><td>{:.1f}</td><td>{:.1f}</td><td>{}</td></tr>".format(
            html.escape(str(r["ts"])), r["temp"], r["hum"],
            html.escape(str(r["source"])))
        for r in rows)

    key = SERIES[series]["key"]
    vals = [r[key] for r in scoped]
    if vals:
        extras = ""
        if len(vals) > MAX_POINTS:
            extras += " · 曲线已分桶降采样"
        if len(vals) >= 20000:
            extras += " · 仅取最近 20000 条"
        stat = ("区间 <b>{}</b> 条 · 最低 <b>{:.1f}{}</b> · 最高 <b>{:.1f}{}</b> · "
                "平均 <b>{:.1f}{}</b>{}".format(
                    len(vals), min(vals), SERIES[series]["unit"],
                    max(vals), SERIES[series]["unit"],
                    sum(vals) / len(vals), SERIES[series]["unit"], extras))
    else:
        stat = "区间内暂无数据，等待 UNO 上报"
    refresh = "30;url=/?range={}&amp;series={}".format(rng, series)

    return f"""<!doctype html><html lang="zh-CN"><head><meta charset="utf-8">
<meta http-equiv="refresh" content="{refresh}"><title>温湿度 · 玩客云</title>
<style>{CSS}</style></head><body>
<h1>UNO R3 + DHT11 温湿度</h1>
<div class="card"><div class="lbl">当前温度</div><div class="v">{t} ℃</div><div class="muted">{ts}</div></div>
<div class="card"><div class="lbl">当前湿度</div><div class="v">{h} %</div><div class="muted">{ts}</div></div>
<div class="chart">
<h2>{SERIES[series]["label"]}曲线</h2>
{tabs(rng, series)}
{chart_svg(scoped, series, rng)}
<p class="stats">{stat}</p>
</div>
<p class="muted">每 30 秒自动刷新 · 共 {count()} 条记录 · 接口 POST /env/params</p>
<table><tr><th>时间</th><th>温度 ℃</th><th>湿度 %</th><th>来源</th></tr>{tr}</table>
</body></html>"""


class Handler(BaseHTTPRequestHandler):
    server_version = "DHT11Receiver/1.1"

    def send(self, code, body, ctype="application/json; charset=utf-8"):
        data = body.encode("utf-8") if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        u = urlparse(self.path)
        if u.path != "/env/params":
            return self.send(404, '{"code":404,"msg":"not found"}')
        if TOKEN:
            q = parse_qs(u.query)
            supplied = (q.get("token", [""])[0]
                        or self.headers.get("X-Token", ""))
            if supplied != TOKEN:
                return self.send(401, '{"code":401,"msg":"unauthorized"}')
        try:
            length = int(self.headers.get("Content-Length", 0))
            obj = json.loads(self.rfile.read(length).decode("utf-8"))
            t, h = float(obj["temperature"]), float(obj["humidity"])
            if not (-40 <= t <= 100 and 0 <= h <= 100):
                raise ValueError("value out of range")
            src = str(obj.get("source", ""))[:32]
            ts = insert(t, h, src)
            print("[{}] T={} H={} src={} from {}".format(
                ts, t, h, src, self.client_address[0]), flush=True)
            self.send(200, json.dumps({"code": 0, "msg": "ok", "ts": ts}))
        except Exception as e:
            print("[WARN] bad POST: {}".format(e), flush=True)
            self.send(400, json.dumps({"code": 400, "msg": str(e)[:100]}))

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        rng = q.get("range", ["24h"])[0]
        series = q.get("series", ["temp"])[0]
        if u.path in ("/", "/index.html"):
            return self.send(200, page(rng, series), "text/html; charset=utf-8")
        if u.path == "/health":
            return self.send(200, json.dumps({"status": "ok", "records": count()}))
        if u.path == "/api/latest":
            return self.send(200, json.dumps(latest() or {}, ensure_ascii=False))
        if u.path == "/api/history":
            n = q.get("n", ["50"])[0]
            data = query_range(rng) if ("range" in q and rng in
                                        dict(RANGES + [("all", "全部")])) else history(n)
            return self.send(200, json.dumps(data, ensure_ascii=False))
        self.send(404, '{"code":404,"msg":"not found"}')

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    init_db()
    print("DHT11 receiver on 0.0.0.0:{} db={}".format(PORT, DB), flush=True)
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()
