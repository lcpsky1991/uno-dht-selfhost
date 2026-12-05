#!/usr/bin/env bash
# 玩客云 / Armbian 一键部署：DHT11 接收服务 + 可选串口桥接
# 用法（在玩客云上，root）：bash /opt/dht11/install.sh
# 幂等：可重复执行；只写 /opt/dht11 和两个 dht-*.service，不动其他服务。
set -euo pipefail

SRC="$(cd "$(dirname "$0")" && pwd)"
DEST=/opt/dht11
PORT=8080

echo "==> install dir: $DEST"
mkdir -p "$DEST/data"
if [ "$SRC" != "$DEST" ]; then
    cp "$SRC/dht_server.py" "$SRC/dht_bridge.py" "$DEST/"
else
    echo "files already in $DEST, skip copy (idempotent re-run)"
fi
chmod 0644 "$DEST/dht_server.py" "$DEST/dht_bridge.py"

echo "==> python syntax check"
python3 -m py_compile "$DEST/dht_server.py" "$DEST/dht_bridge.py"

echo "==> systemd units"
cp "$SRC/dht-server.service" "$SRC/dht-bridge.service" /etc/systemd/system/
systemctl daemon-reload
systemctl enable --now dht-server.service

echo "==> wait for receiver"
HEALTH="http://127.0.0.1:$PORT/health"
CHECK="import urllib.request;urllib.request.urlopen('$HEALTH',timeout=2)"
for i in $(seq 1 10); do
    if python3 -c "$CHECK" >/dev/null 2>&1; then break; fi
    sleep 1
done
python3 -c "import urllib.request;print(urllib.request.urlopen('$HEALTH',timeout=2).read().decode())" \
    || { echo "receiver did not start"; systemctl status dht-server.service --no-pager; exit 1; }
echo

echo "==> USB serial check"
if ls /dev/ttyUSB* >/dev/null 2>&1; then
    ls -l /dev/ttyUSB*
    echo "UNO detected. Enable the bridge with:"
    echo "    systemctl enable --now dht-bridge.service"
else
    echo "No /dev/ttyUSB* yet -> plug UNO's USB cable into the onecloud USB port."
    echo "Then check:  dmesg | grep -iE 'ch34|usbserial|ttyUSB'"
    echo "If the kernel module is missing:  modprobe ch341"
    echo "After the device appears:  systemctl enable --now dht-bridge.service"
fi

echo
echo "==> done"
echo "Dashboard : http://$(hostname -I | awk '{print $1}'):$PORT/"
echo "API       : POST http://$(hostname -I | awk '{print $1}'):$PORT/env/params"
echo "Logs      : journalctl -u dht-server.service -f"
echo "DB        : $DEST/data/dht11.db"
echo
echo "NOTE: dht-bridge.service is installed but NOT enabled on purpose."
echo "      Enable it only after UNO is plugged into THIS box, otherwise"
echo "      the PC-side bridge would double-post the same readings."
