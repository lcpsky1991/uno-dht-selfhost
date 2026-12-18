# home-panel · 玩客云家庭面板

Home Assistant 的轻量替代（玩客云只有 1GB 内存且是 armv7，HA 官方 2025.12 起不再支持 32 位 ARM）。

纯 Python 标准库，常驻内存 ~14 MB。

## 功能

- 温湿度实时卡片（数据源 `dht-server` 的 `/api/latest`）
- 24 小时温度/湿度双轴曲线（代理 `/api/history`）
- 阈值告警横幅（默认 温度 ≥32℃ / ≤10℃、湿度 ≤10% / ≥85%，在 `config.json` 调）
- 双路继电器 D1/D2 控制（对接 ESP8266 继电器固件 `DS18B20/18B20-display/esp8266jidianqi`）
- 9 个 systemd 服务健康状态

## 部署（已部署在 /opt/home-panel）

```bash
scp panel.py config.json root@<host>:/opt/home-panel/
scp home-panel.service root@<host>:/etc/systemd/system/
ssh root@<host> "systemctl daemon-reload && systemctl enable --now home-panel"
```

nginx 反代（80 端口 server 块内）：

```nginx
location = /home { return 301 /home/; }
location /home/ {
    proxy_pass http://127.0.0.1:8090/;
    proxy_set_header Host $host;
    proxy_set_header X-Real-IP $remote_addr;
}
```

访问：`http://<host>/home/`，或经 Tailscale `https://<tailnet-name>/home/`（`tailscale serve --bg --set-path /home http://127.0.0.1:8090`）。

## 接口

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/api/status` | 温湿度最新值、告警、继电器状态、服务状态 |
| GET | `/api/history?range=24h` | 代理 dht-server 历史（1h/6h/24h/7d/all） |
| POST | `/api/relay` | `{"ch":"D1","action":"on"}` |

## 启用继电器

在 `config.json` 里填 `relay_ip`（ESP8266 的局域网 IP），`systemctl restart home-panel`。
面板会抓取继电器页面解析 `D1/D2` 的真实开关状态；未配置时卡片显示提示、不影响其他模块。
