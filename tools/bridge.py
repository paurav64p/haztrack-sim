#!/usr/bin/env python3
"""Backend bridge. Stands where HazTrack's cloud would stand.

Spawns the firmware, decodes its binary telemetry, serves state as JSON, and
pushes downlink commands back. It knows nothing about tanks -- it only knows
the 16-byte packet format. Python stdlib only; no pip install, works offline.
"""
import json, os, struct, subprocess, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE  = "ht100_sim.exe" if os.name == "nt" else "ht100_sim"
FW   = os.path.join(ROOT, "build", "sim", EXE)
WEB  = os.path.join(ROOT, "web")

LOCK  = threading.Lock()
SEQ   = [0]
STATE = {
    "world":   {"t": 0, "true_mm": 0, "temp_c10": 0, "net": 1, "uah": 0, "speed": 3600},
    "device":  {"state": "BOOT", "level_mm": 0, "queue": 0, "rssi": -113,
                "used_mah": 0, "theft": False, "backlog": False, "packets": 0},
    "events":  [],
    "packets": [],
    "crc_fail": 0,
}


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def decode(raw):
    """16-byte packet. Returns None if the CRC does not hold."""
    if len(raw) != 16:
        return None
    if crc16(raw[:14]) != struct.unpack_from("<H", raw, 14)[0]:
        return None
    ver, flags, uptime, level, temp, used, rssi, queue = struct.unpack("<BBIHhHBB", raw[:14])
    return {
        "version": ver, "uptime_s": uptime, "level_mm": level,
        "temp_c": temp / 10.0, "used_mah": used, "rssi": -rssi, "queue": queue,
        "theft": bool(flags & 1), "low_batt": bool(flags & 2),
        "backlog": bool(flags & 4),
    }


def push_event(text, kind="info"):
    """Monotonic seq lets the dashboard tell new events from ones it already saw."""
    SEQ[0] += 1
    STATE["events"].append({"ts": time.time(), "seq": SEQ[0],
                            "text": text, "kind": kind})
    del STATE["events"][:-200]


def reader(proc):
    for line in proc.stdout:
        line = line.strip()
        if not line:
            continue
        with LOCK:
            if line.startswith("WORLD "):
                for tok in line[6:].split():
                    k, _, v = tok.partition("=")
                    key = {"t": "t", "true": "true_mm", "temp": "temp_c10",
                           "net": "net", "uah": "uah", "speed": "speed"}.get(k)
                    if key:
                        STATE["world"][key] = int(v)

            elif line.startswith("TLM "):
                pkt = decode(bytes.fromhex(line[4:]))
                if pkt is None:
                    STATE["crc_fail"] += 1
                    push_event("packet failed CRC, discarded", "alarm")
                    continue
                STATE["packets"].append(pkt)
                del STATE["packets"][:-120]
                d = STATE["device"]
                d.update(level_mm=pkt["level_mm"], rssi=pkt["rssi"],
                         used_mah=pkt["used_mah"], queue=pkt["queue"],
                         theft=pkt["theft"], backlog=pkt["backlog"])
                d["packets"] += 1
                if pkt["theft"]:
                    push_event("THEFT flag set on uplink", "alarm")

            elif line.startswith("EVT "):
                parts = line.split(None, 3)
                body = parts[2] if len(parts) > 2 else ""
                if "->" in body:
                    STATE["device"]["state"] = body.split("->")[1]
                reason = parts[3] if len(parts) > 3 else ""
                kind = "alarm" if "THEFT" in line or "NO_COVERAGE" in line else "info"
                push_event(f"{body} {reason}".strip(), kind)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def _send(self, code, body, ctype):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path.startswith("/api/state"):
            with LOCK:
                body = json.dumps(STATE).encode()
            return self._send(200, body, "application/json")
        name = "index.html" if self.path in ("/", "") else self.path.lstrip("/")
        path = os.path.join(WEB, os.path.basename(name))
        if not os.path.isfile(path):
            return self._send(404, b"not found", "text/plain")
        ctype = "text/html" if path.endswith(".html") else "text/plain"
        with open(path, "rb") as f:
            return self._send(200, f.read(), ctype + "; charset=utf-8")

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        cmd = self.rfile.read(n).decode().strip()
        if cmd:
            PROC.stdin.write(cmd + "\n")
            PROC.stdin.flush()
        self._send(200, b"ok", "text/plain")


if __name__ == "__main__":
    if not os.path.isfile(FW):
        sys.exit("firmware not built. run: cmake --preset sim && cmake --build build/sim")
    PROC = subprocess.Popen([FW], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            text=True, bufsize=1)
    threading.Thread(target=reader, args=(PROC,), daemon=True).start()
    port = int(os.environ.get("PORT", 8420))
    print(f"HT-100 bench on http://localhost:{port}")
    try:
        ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
    except KeyboardInterrupt:
        PROC.terminate()