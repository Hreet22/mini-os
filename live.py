#!/usr/bin/env python3
"""Live dashboard for Mini OS: runs QEMU, streams its output to a web page.
Usage:  python3 live.py [--port 8000] [--policy 1]     (policy 1=Priority, 0=RoundRobin)"""
import argparse, os, queue, subprocess, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

ROOT = os.path.dirname(os.path.abspath(__file__)); os.chdir(ROOT)
QEMU = ["qemu-system-arm", "-M", "lm3s6965evb", "-cpu", "cortex-m3", "-nographic", "-kernel", "build/mini_os.elf"]
lock = threading.Lock(); history = []; clients = []; proc = None; gen = 0

def broadcast(line):
    with lock:
        if not line.startswith("@@"): history.append(line); del history[:-1500]
        for q in clients: q.put(line)

def start_qemu(policy):
    global proc, gen
    with lock:
        gen += 1; my = gen
        if proc and proc.poll() is None: proc.kill()
        history.clear()
    broadcast("@@reset:" + ("Round Robin" if policy == "0" else "Priority"))
    broadcast("[HOST] building (POLICY=%s)..." % policy)
    subprocess.run(["make", "-s", "clean"], capture_output=True)
    b = subprocess.run(["make", "-s", "POLICY=" + policy], capture_output=True, text=True)
    if b.returncode:
        for l in (b.stderr or b.stdout).splitlines()[-15:]: broadcast("[HOST] " + l)
        return
    proc = subprocess.Popen(QEMU, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
    def reader(p):
        for l in p.stdout:
            if my != gen: break
            l = l.rstrip("\r\n")
            if l: broadcast(l)
    threading.Thread(target=reader, args=(proc,), daemon=True).start()

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        u = urlparse(self.path)
        if u.path == "/":
            d = open(os.path.join(ROOT, "dashboard.html"), "rb").read()
            self.send_response(200); self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(d))); self.end_headers(); self.wfile.write(d)
        elif u.path == "/restart":
            p = parse_qs(u.query).get("policy", ["1"])[0]
            threading.Thread(target=start_qemu, args=(p,), daemon=True).start()
            self.send_response(200); self.end_headers(); self.wfile.write(b"ok")
        elif u.path == "/events":
            self.send_response(200); self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-cache"); self.end_headers()
            q = queue.Queue()
            with lock: old = list(history); clients.append(q)
            try:
                for l in old: self.wfile.write(("data: %s\n\n" % l).encode()); 
                self.wfile.flush()
                while True:
                    try: l = q.get(timeout=15); self.wfile.write(("data: %s\n\n" % l).encode())
                    except queue.Empty: self.wfile.write(b": ping\n\n")
                    self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError): pass
            finally:
                with lock: clients.remove(q)
        else: self.send_response(404); self.end_headers()

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("--port", type=int, default=8000); ap.add_argument("--policy", default="1")
    a = ap.parse_args()
    threading.Thread(target=start_qemu, args=(a.policy,), daemon=True).start()
    print("Mini OS live dashboard -> http://localhost:%d   (Ctrl+C to stop)" % a.port)
    try: ThreadingHTTPServer(("0.0.0.0", a.port), H).serve_forever()
    except KeyboardInterrupt:
        if proc and proc.poll() is None: proc.kill()
