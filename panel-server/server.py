"""Pictures for the X4's Panels.   GET /page?id=home | POST /page?id=lights&sel=2&act=light:light.x | GET /sleep[?calm=day|night]
| POST /press?act=tv:HOME | GET /health
Every request but /health needs the key (X-Panel-Key)."""
import hmac, os, struct, sys, threading, time, traceback, zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit
import ha, pages, settings, sleep

KEY = os.environ.get("PANEL_KEY", "")
if len(KEY) < 16: sys.exit("PANEL_KEY is missing or too short")
busy = threading.Lock()


def act(what):
    """Does what an item stands for; returns the page to show next, or None for the same one."""
    kind, _, arg = what.partition(":")
    if kind == "go" and arg in pages.PAGES: return arg
    elif kind == "light": ha.toggle(arg)
    elif kind in ("on", "off"): ha.switch(arg, kind == "on")
    elif kind == "dim": ha.dim(arg)
    elif kind == "room" and arg.isdigit(): pages.chosen ^= {int(arg)}
    elif kind == "clean" and arg in ("vacuum", "mop"):
        rooms = sorted(pages.chosen & {r["id"] for r in ha.CFG["rooms"]}); pages.chosen.clear(); pages.started = time.time()
        threading.Thread(target=ha.clean, args=(rooms, arg == "mop"), daemon=True).start()
    elif kind == "vacuum" and arg in ("pause", "start", "return_to_base"): ha.vacuum_do(arg); pages.started = 0
    elif kind == "list" and arg.isdigit(): pages.current.update(n=int(arg) % len(ha.CFG["lists"]), page=0)
    elif kind == "more": pages.current["page"] += 1
    elif kind == "tick": eid, _, uid = arg.partition("|"); ha.tick(eid, uid)
    elif kind == "calm": settings.save(calm=not settings.load()["calm"])
    elif kind == "style" and arg in sleep.STYLES: settings.save(style=arg)
    elif kind == "layout" and arg in sleep.LAYOUTS: settings.save(layout=arg)
    else: print("unknown action", what[:60], flush=True)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"; timeout = 30
    def log_message(self, *a): pass

    def send(self, code, body, kind="application/octet-stream"):
        self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)

    def picture(self, body):
        """Squeezed for an X4 that can unpack it: a page shrinks to a tenth, which counts with a weak signal."""
        if self.headers.get("X-Panel-Packed") == "1":
            c = zlib.compressobj(6, zlib.DEFLATED, -15); body = b"PNLZ" + struct.pack("<I", len(body)) + c.compress(body) + c.flush()
        self.send(200, body); return len(body)

    def run(self, post):
        t0, u = time.time(), urlsplit(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}
        if post: self.rfile.read(min(int(self.headers.get("Content-Length") or 0), 65536))
        if u.path == "/health": return self.send(200, b"ok", "text/plain")
        if not hmac.compare_digest(self.headers.get("X-Panel-Key", "").encode(), KEY.encode()): return self.send(401, b"wrong key", "text/plain")
        name, sel = q.get("id", "home"), int(q["sel"]) if q.get("sel", "").isdigit() else 0
        if u.path not in ("/page", "/sleep", "/press") or name not in pages.PAGES: return self.send(404, b"no such page", "text/plain")
        if u.path == "/press":      # a button of the TV remote: nothing is drawn
            if not post: return self.send(405, b"POST only", "text/plain")
            try: return self.send(200, ha.tv_press(q.get("act", "").removeprefix("tv:")).encode(), "text/plain")
            except Exception as e: print("tv:", e, flush=True); return self.send(200, b"TV: no answer", "text/plain")
        with busy:
            try:
                if u.path == "/sleep":
                    s = settings.load(); calm = q["calm"] if q.get("calm") in ("day", "night") else None
                    if not calm and not ha.reachable(): calm = "now"        # nothing to tell: the quiet one, with the last known weather
                    if not calm and s["calm"]: ha.weather(); calm = "now"
                    body = sleep.pack(s["style"], s["layout"], calm=calm).bytes()
                else:
                    if post and q.get("act"):
                        to = act(q["act"])
                        if to: name, sel = to, 0
                    f = pages.PAGES[name]
                    body = (f(sel, self.headers.get("X-Panel-Sleep") != "0") if name == "sleep" else f(sel)).bytes()
            except Exception: traceback.print_exc(); return self.send(500, b"failed", "text/plain")
        size = self.picture(body)
        print(time.strftime("%F %T"), "POST" if post else "GET", u.path, name if u.path == "/page" else "", q.get("act", "") if post else "", f"{size} bytes {time.time() - t0:.1f}s", flush=True)

    def do_GET(self): self.run(False)
    def do_POST(self): self.run(True)


def every_minute():
    while True:
        time.sleep(60)
        try: ha.mode_back()
        except Exception as e: print("vacuum mode:", e, flush=True)


if __name__ == "__main__":
    threading.Thread(target=every_minute, daemon=True).start()
    print("sample data: no HA_TOKEN" if ha.SAMPLE else "Home Assistant: " + ha.URL, flush=True)
    ThreadingHTTPServer(("0.0.0.0", 8093), Handler).serve_forever()
