# Stand-in for the ESP32's web API so the control page can be tested on a computer.
import json, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import gzip, os
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = {"running": False, "tBase": -5.0, "msBase": 0.0, "cfg": "", "testUntil": 0}
def now(): return S["tBase"] + (time.time() - S["msBase"]) if S["running"] else S["tBase"]
def track():
    try: c = json.loads(S["cfg"] or "{}")
    except Exception: c = {}
    return -float((c.get("track") or {}).get("countdown", 3)) if c.get("sport") == "track" else None
def state(): return {"t": round(now(), 3), "running": S["running"], "testing": time.time() < S["testUntil"], "track": track() is not None, "device": True}
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def js(self, o, code=200):
        b = (o if isinstance(o, str) else json.dumps(o)).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.path == "/":
            b = gzip.compress(open(os.path.join(ROOT, "web/control.html"), "rb").read())
            self.send_response(200); self.send_header("Content-Type", "text/html"); self.send_header("Content-Encoding", "gzip"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
        elif self.path == "/api/state": self.js(state())
        elif self.path == "/api/config": self.js(S["cfg"] or "{}")
        else: self.send_response(302); self.send_header("Location", "/"); self.end_headers()
    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0); body = self.rfile.read(n).decode()
        if self.path == "/api/config":
            json.loads(body); S["cfg"] = body; self.js({"ok": True})
        elif self.path in ("/api/start", "/api/pause", "/api/reset") and track() is not None:
            S["tBase"] = track(); S["running"] = self.path == "/api/start"; S["msBase"] = time.time(); self.js(state())
        elif self.path == "/api/start":
            if not S["running"]: S["msBase"] = time.time(); S["running"] = True
            self.js(state())
        elif self.path == "/api/pause":
            if S["running"]: S["tBase"] = now(); S["running"] = False
            self.js(state())
        elif self.path == "/api/reset": S["running"] = False; S["tBase"] = -5.0; self.js(state())
        elif self.path == "/api/test": S["testUntil"] = time.time() + 15; self.js(state())
ThreadingHTTPServer(("127.0.0.1", 8765), H).serve_forever()
