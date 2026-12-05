#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
本地 mock 服务器：用来在没有真实服务器时，先验证整条上传链路是否通。

    python test_server.py                 # 终端 A：启动，监听 127.0.0.1:8080
    python upload_bridge.py --url http://127.0.0.1:8080/env/params   # 终端 B

终端 A 每收到一条数据就打印一行，例如：
    [22:58:03] /env/params <- {"temperature": "25", "humidity": "55"}
终端 B 应显示 status=200。两边都出现就说明
「UNO R3 -> USB 串口 -> Python -> HTTP POST」全链路正常，
之后只需把 --url 换成真实服务器地址即可。

Ctrl+C 停止。
"""

from datetime import datetime
from http.server import BaseHTTPRequestHandler, HTTPServer

HOST, PORT = "127.0.0.1", 8080


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length).decode("utf-8", "replace")
        print("[{}] {} <- {}".format(
            datetime.now().strftime("%H:%M:%S"), self.path, body), flush=True)
        payload = b'{"code":0,"msg":"ok"}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, *args):
        pass  # 自己打印过了，屏蔽默认访问日志


if __name__ == "__main__":
    print("mock server: http://{}:{}/env/params".format(HOST, PORT))
    print("run in another terminal: python upload_bridge.py "
          "--url http://127.0.0.1:8080/env/params")
    try:
        HTTPServer((HOST, PORT), Handler).serve_forever()
    except KeyboardInterrupt:
        print("\nBye.")
