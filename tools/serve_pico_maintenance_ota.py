#!/usr/bin/env python3
"""Serve a local PICO OTA bundle and create its digest-pinned TF opt-in marker."""
import argparse
from hashlib import sha256
from http.server import BaseHTTPRequestHandler, HTTPServer
from ipaddress import IPv4Address, IPv4Network
import json
from pathlib import Path
import socket

LOCAL_NETWORKS = tuple(IPv4Network(value) for value in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))


def local_address():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as route:
        route.connect(("192.0.2.1", 9))
        return route.getsockname()[0]


def serve(folder, host, port):
    if not any(IPv4Address(host) in network for network in LOCAL_NETWORKS):
        raise ValueError("请选择这台电脑的局域网 IPv4 地址")
    if not 1 <= port <= 65535:
        raise ValueError("端口必须在 1 至 65535 之间")
    manifest = (folder / "update.json").read_bytes()
    metadata = json.loads(manifest)
    filename = metadata["url"].rsplit("/", 1)[-1]
    if not filename.startswith("Pico-update-") or not filename.endswith(".bin"):
        raise ValueError("OTA 清单中的固件文件名无效")
    image = (folder / filename).read_bytes()
    digest = sha256(image).hexdigest()
    if metadata["size"] != len(image) or metadata["sha256"] != digest:
        raise ValueError("本地文件与清单的校验值不一致")

    routes = {"/update.json": ("application/json", manifest),
              "/" + filename: ("application/octet-stream", image)}

    class LocalOtaRequest(BaseHTTPRequestHandler):
        def do_GET(self):
            resource = routes.get(self.path)
            if not resource:
                self.send_error(404)
                return
            mime, data = resource
            self.send_response(200)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    with HTTPServer((host, port), LocalOtaRequest) as server:
        origin = f"http://{host}:{port}"
        marker = folder / "Pico-ota-test.txt"
        marker.write_text(f"{origin}\n{digest}\n", encoding="ascii")
        print(f"本地 OTA 服务已启动  {origin}", flush=True)
        print(f"把 {marker.name} 复制到 PICO 的 TF 卡根目录，然后在维护模式选择「联网 OTA」。", flush=True)
        print("测试期间保持此窗口打开。", flush=True)
        server.serve_forever()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", help="此电脑的局域网 IPv4 地址，默认自动选择")
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    try:
        serve(Path(__file__).resolve().parent, args.bind or local_address(), args.port)
    except KeyboardInterrupt:
        pass
