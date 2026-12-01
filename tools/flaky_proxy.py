#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Test helper: an HTTP reverse proxy to a Silo server that answers 404 to the
# first N requests for each HLS segment named in --fail, imitating a transcode
# that has not produced the segment yet (Silo answers 404 after a 3-6 s wait).
#   flaky_proxy.py --listen 8091 --upstream http://127.0.0.1:8090 --fail seg_00000.ts --times 3
import argparse
import http.client
import http.server
import threading
import urllib.parse

ap = argparse.ArgumentParser()
ap.add_argument("--listen", type=int, default=8091)
ap.add_argument("--upstream", default="http://127.0.0.1:8090")
ap.add_argument("--fail", action="append", default=[])
ap.add_argument("--times", type=int, default=3)
args = ap.parse_args()
up = urllib.parse.urlparse(args.upstream)
counts = {}
lock = threading.Lock()


class Proxy(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *a):
        pass

    def forward(self):
        path = self.path.split("?")[0]
        name = path.rsplit("/", 1)[-1]
        if name in args.fail:
            with lock:
                counts[name] = counts.get(name, 0) + 1
                n = counts[name]
            if n <= args.times:
                print(f"404 {name} (request {n})", flush=True)
                body = b'{"status":404,"detail":"Segment not found"}'
                self.send_response(404)
                self.send_header("Content-Type", "application/problem+json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            print(f"pass {name} (request {n})", flush=True)
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length else None
        conn = http.client.HTTPConnection(up.hostname, up.port, timeout=60)
        headers = {k: v for k, v in self.headers.items() if k.lower() not in ("host", "connection")}
        conn.request(self.command, self.path, body=body, headers=headers)
        r = conn.getresponse()
        data = r.read()
        self.send_response(r.status)
        for k, v in r.getheaders():
            if k.lower() not in ("transfer-encoding", "connection", "content-length"):
                self.send_header(k, v)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)
        conn.close()

    do_GET = do_POST = do_DELETE = do_HEAD = forward


http.server.ThreadingHTTPServer(("127.0.0.1", args.listen), Proxy).serve_forever()
