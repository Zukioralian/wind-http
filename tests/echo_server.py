#!/usr/bin/env python3
"""Tiny test server: echoes request bodies and sets a cookie."""
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def _send(self, code, body=b"", headers=()):
        self.send_response(code)
        for key, value in headers:
            self.send_header(key, value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def do_GET(self):
        if self.path == "/set-cookie":
            self._send(200, b"ok", [("Set-Cookie", "session=abc123; Path=/")])
        elif self.path == "/cookie":
            self._send(200, self.headers.get("Cookie", "").encode())
        elif self.path == "/range":
            data = b"0123456789" * 100
            rng = self.headers.get("Range", "")
            if rng.startswith("bytes="):
                start = int(rng[6:].split("-")[0] or 0)
                self._send(206, data[start:],
                           [("Content-Range", f"bytes {start}-{len(data)-1}/{len(data)}")])
            else:
                self._send(200, data)
        elif self.path == "/big":
            self._send(200, b"x" * 100000)
        elif self.path == "/redirect-file":
            self._send(302, b"", [("Location", "file:///etc/passwd")])
        else:
            self._send(404, b"nope")

    def do_POST(self):
        length = int(self.headers.get("Content-Length") or 0)
        self._send(200, self.rfile.read(length))

    do_PUT = do_POST
    do_PATCH = do_POST


if __name__ == "__main__":
    HTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
