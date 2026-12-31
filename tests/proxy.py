# SPDX-License-Identifier: GPL-2.0-only
"""An HTTP proxy, for test.sh.

  PORT [NAME:PASSWORD]
      Passes GET requests on, and writes each request and its login down. CONNECT gets
      the answer of an open tunnel with nothing behind it, or 403 for refused.invalid.
"""
import base64
import http.server
import sys
import urllib.error
import urllib.request


class Redirect(urllib.request.HTTPRedirectHandler):
    """The app follows redirects itself."""
    def redirect_request(self, *_):
        return None


# Without the proxy that this computer may have.
OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}), Redirect)


class Handler(http.server.BaseHTTPRequestHandler):
    login = None

    def allowed(self):
        kind, _, value = self.headers.get("Proxy-Authorization", "").partition(" ")
        login = base64.b64decode(value, validate=True).decode() if kind == "Basic" else None
        print(f"{self.command} {self.path} login={login}", flush=True)
        if self.login in (None, login):
            return True
        self.answer(407)
        return False

    def answer(self, status, headers=(), body=b""):
        self.send_response(status)
        for name, value in headers:
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_CONNECT(self):
        if not self.allowed():
            return
        if self.path.startswith("refused.invalid:"):
            self.answer(403)
            return
        self.send_response(200, "Connection established")
        self.end_headers()

    def do_GET(self):
        if not self.allowed():
            return
        if not self.path.startswith("http://"):
            self.answer(400)
            return
        request = urllib.request.Request(self.path, headers={"Host": self.headers["Host"]})
        try:
            with OPENER.open(request, timeout=10) as reply:
                self.answer(reply.status, [], reply.read())
        except urllib.error.HTTPError as reply:
            location = reply.headers.get("Location")
            self.answer(reply.code, [("Location", location)] if location else [])
        except OSError:
            self.answer(502)


if len(sys.argv) not in (2, 3):
    sys.exit(__doc__)
if len(sys.argv) == 3:
    Handler.login = sys.argv[2]
http.server.ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
