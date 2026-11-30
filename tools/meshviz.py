#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["pyserial>=3.5"]
# ///
"""Live view of the scarf mesh, as heard by one USB-attached scarf.

Reads the scarf's serial log (or replays a saved one, or fakes a mesh with
--demo), turns tagged log lines into events, and streams them to a local web
page over Server-Sent Events. Works offline: the page has no external assets.

    tools/meshviz.py                      # auto-detect the scarf's serial port
    tools/meshviz.py --port /dev/cu.usbmodem2101
    tools/meshviz.py --replay logs/meshviz-20261129-120000.log --speed 4
    tools/meshviz.py --demo

Live sessions are saved to logs/ so they can be replayed later. Close the
PlatformIO serial monitor first: only one process can own the port.
"""

from __future__ import annotations

import argparse
import functools
import glob
import json
import queue
import random
import re
import sys
import threading
import time
import webbrowser
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
REPO_DIR = TOOLS_DIR.parent
PAGE = TOOLS_DIR / "meshviz.html"
BAUD = 115200
BACKLOG_LIMIT = 20000

# ── Log line → event ──────────────────────────────────────────────────────────
# One table of every log line the page understands. Each regex's named groups
# become the event's fields; digit-only values become ints.

TIMESTAMP = re.compile(r"^\[T\+(?P<t>\d+)\] ?(?P<msg>.*)$")

PARSERS: list[tuple[str, re.Pattern[str]]] = [
    (kind, re.compile(rx))
    for kind, rx in [
        ("self", r"^\[MESH\] node ID (?P<node>\d+)\s+MAC (?P<mac>[0-9A-F:]+)"),
        ("rx", r"^\[MESH\]\[RX\] node=(?P<node>\d+) rssi=(?P<rssi>-?\d+) nf=(?P<nf>-?\d+) "
               r"ch=(?P<ch>\d+) net=(?P<net>\d+) ver=(?P<ver>\d+) pattern=(?P<pattern>\S+) "
               r"ci=(?P<ci>\d+) ti=(?P<ti>\d+)(?: beat=(?P<beat>\d+))?"),
        ("tx", r"^\[MESH\]\[TX\] node=(?P<node>\d+) ver=(?P<ver>\d+) pattern=(?P<pattern>\S+) "
               r"ci=(?P<ci>\d+) ti=(?P<ti>\d+) beat=(?P<beat>\d+) tap=(?P<tap>\d) "
               r"peers=(?P<peers>\d+) heap=(?P<heap>\d+)"),
        ("join", r"^\[MESH\] node (?P<node>\d+) joined ver=(?P<ver>\d+) \(peers: (?P<peers>\d+)\)"),
        ("leave", r"^\[MESH\] node (?P<node>\d+) timed out \(peers: (?P<peers>\d+)\)"),
        ("drops", r"^\[MESH\] rx queue full — (?P<count>\d+)"),
        ("accept", r"^\[SCARF\]\[RCV\] accepted pattern=(?P<pattern>\S+) randomizer=(?P<rnd>\d+) "
                   r"ci=(?P<ci>\d+) from node (?P<node>\d+)"),
        ("stuck", r"^\[SCARF\]\[RCV\] STUCK\? rejected differing pattern=(?P<pattern>\S+) from node (?P<node>\d+)"),
        ("unknown", r"^\[SCARF\]\[RCV\] REJECTED unknown pattern=(?P<pattern>\S+) from node (?P<node>\d+) ver=(?P<ver>\d+)"),
        ("press", r"^\[SCARF\] local press → randomizer=(?P<rnd>\d+) ci=(?P<ci>\d+)"),
        ("tempo", r"^\[SCARF\]\[TEMPO\] adopting ti=(?P<ti>\d+) interval=(?P<interval>\d+) from node (?P<node>\d+)"),
        ("takeover", r"^\[SCARF\]\[TEMPO\] node (?P<node>\d+) took over tap-tempo \(ti=(?P<ti>\d+) "
                     r"interval=(?P<interval>\d+)\)"),
        ("realign", r"^\[SCARF\]\[TEMPO\] realigned beat (?P<shift>[+-]?\d+)ms toward node (?P<node>\d+)"),
        ("tap", r"^eDown \(tap-tempo\) interval=(?P<interval>\d+)ms active=(?P<active>\d) ti=(?P<ti>\d+)"),
        ("tapmode", r"^eLongPress → tap-tempo (?P<mode>ON|OFF) ti=(?P<ti>\d+)"),
        ("pattern", r"^Changing pattern: (?P<pattern>\S+) \(randomizer (?P<rnd>-?\d+) "
                    r"localRnd \d+ palette=(?P<palette>[^)]*)\)"),
        ("clock", r"^\[SYNC\] peer clock (?P<ms>-?\d+)ms (?P<dir>ahead|behind)"),
        ("button", r"^Button (?P<press>short|long|extra-long) press!"),
        ("mem", r"^\[MEM\] free: (?P<free>\d+)\s+min-free: (?P<minfree>\d+)"),
        ("boot", r"^Scarf::Scarf\(\)"),
        ("ota", r"^\[OTA\] (?P<text>.*)"),
    ]
]


def parse_line(line: str) -> dict:
    """Every line becomes at least a 'log' event so the page can show raw output."""
    event: dict = {"kind": "log", "line": line, "host": time.time()}
    stamped = TIMESTAMP.match(line)
    msg = line
    if stamped:
        event["t"] = int(stamped["t"])
        msg = stamped["msg"]
    for kind, rx in PARSERS:
        m = rx.match(msg)
        if m:
            event["kind"] = kind
            for key, value in m.groupdict().items():
                if value is not None:
                    event[key] = int(value) if re.fullmatch(r"[+-]?\d+", value) else value
            break
    return event


# ── Event hub: fan out to every connected page, keep a backlog for reloads ────

class Hub:
    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._clients: list[queue.Queue[dict]] = []
        self._backlog: list[dict] = []

    def publish(self, event: dict) -> None:
        with self._lock:
            self._backlog.append(event)
            if len(self._backlog) > BACKLOG_LIMIT:
                del self._backlog[: len(self._backlog) - BACKLOG_LIMIT]
            for q in self._clients:
                q.put(event)

    def subscribe(self) -> tuple[queue.Queue[dict], list[dict]]:
        q: queue.Queue[dict] = queue.Queue()
        with self._lock:
            self._clients.append(q)
            return q, list(self._backlog)

    def unsubscribe(self, q: queue.Queue[dict]) -> None:
        with self._lock:
            self._clients.remove(q)


def status(hub: Hub, text: str, source: str | None = None) -> None:
    print(text, flush=True)
    hub.publish({"kind": "status", "text": text, "source": source, "host": time.time()})


# ── Sources ───────────────────────────────────────────────────────────────────

def find_port() -> str | None:
    ports = sorted(glob.glob("/dev/cu.usbserial-*") + glob.glob("/dev/cu.usbmodem*"))
    return ports[0] if ports else None


def run_serial(hub: Hub, port_arg: str | None, save: Path | None) -> None:
    import serial  # deferred so --replay/--demo work without opening anything

    out = save.open("a", buffering=1) if save else None
    while True:
        port = port_arg or find_port()
        if not port:
            status(hub, "No scarf found on USB — waiting", "serial")
            time.sleep(2)
            continue
        try:
            ser = serial.Serial()
            ser.port, ser.baudrate, ser.timeout = port, BAUD, 1
            # Holding DTR and RTS together leaves EN and IO0 alone, so opening
            # the port doesn't reset the scarf.
            ser.dtr = True
            ser.rts = True
            ser.open()
        except serial.SerialException as e:
            status(hub, f"Can't open {port}: {e} (is the serial monitor still open?)", "serial")
            time.sleep(2)
            continue
        status(hub, f"Connected to {port}", "serial")
        try:
            buf = b""
            while True:
                buf += ser.read(ser.in_waiting or 1)
                *lines, buf = buf.split(b"\n")
                for raw in lines:
                    line = raw.decode("utf-8", "replace").rstrip("\r")
                    if not line:
                        continue
                    if out:
                        out.write(line + "\n")
                    hub.publish(parse_line(line))
        except (serial.SerialException, OSError) as e:
            status(hub, f"Lost {port}: {e} — reconnecting", "serial")
            ser.close()
            time.sleep(1)


def run_replay(hub: Hub, path: Path, speed: float) -> None:
    status(hub, f"Replaying {path.name}" + (f" at {speed}×" if speed else " (instant)"), "replay")
    last_t = None
    for raw in path.read_text(errors="replace").splitlines():
        if not raw.strip():
            continue
        event = parse_line(raw)
        t = event.get("t")
        if speed and t is not None and last_t is not None and t > last_t:
            time.sleep(min((t - last_t) / 1000 / speed, 5))
        if t is not None:
            last_t = t
        event["host"] = time.time()
        hub.publish(event)
    status(hub, f"Replay of {path.name} finished", "replay")


def run_demo(hub: Hub) -> None:
    """A fake 6-scarf mesh, produced as log lines so it exercises the parser."""
    status(hub, "Demo mode — synthetic mesh", "demo")
    patterns = ["pride", "confetti", "firework", "colorwaves", "fractal", "cylon",
                "breathe", "sparkle", "dance", "generative", "beat", "digital"]
    self_id = 3412871234
    peers = {random.randrange(1 << 31, 1 << 32): {"rssi": random.uniform(-80, -40),
                                                  "next": random.uniform(0, 5)}
             for _ in range(5)}
    start = time.time()
    state = {"pattern": "pride", "ci": 1, "ti": 1, "beat": 0}

    def emit(msg: str) -> None:
        hub.publish(parse_line(f"[T+{int((time.time() - start) * 1000) + 1200}] {msg}"))

    emit("Scarf::Scarf()")
    emit(f"[MESH] node ID {self_id}  MAC 24:0A:C4:{(self_id >> 16) & 0xFF:02X}:"
         f"{(self_id >> 8) & 0xFF:02X}:{self_id & 0xFF:02X}")
    emit(f"Changing pattern: pride (randomizer 1234 localRnd 99 palette=rainbow)")
    joined: set[int] = set()
    next_change = time.time() + 12
    next_mem = time.time() + 3
    next_tempo = time.time() + 8
    next_tx = time.time() + 1
    gone: int | None = None
    while True:
        now = time.time() - start
        for node, p in peers.items():
            if node == gone or now < p["next"]:
                continue
            p["next"] = now + 5 + random.uniform(-0.2, 0.2)
            p["rssi"] = max(-95, min(-30, p["rssi"] + random.gauss(0, 3)))
            emit(f"[MESH][RX] node={node} rssi={round(p['rssi'] + random.gauss(0, 2))} "
                 f"nf={-96 + random.randint(-1, 1)} ch=6 net=0 ver=200 pattern={state['pattern']} "
                 f"ci={state['ci']} ti={state['ti']} beat={state['beat']}")
            if node not in joined:
                joined.add(node)
                emit(f"[MESH] node {node} joined ver=200 (peers: {len(joined)})")
        if time.time() > next_change:
            next_change = time.time() + random.uniform(10, 20)
            state["ci"] += 1
            state["pattern"] = random.choice(patterns)
            rnd = random.randrange(65536)
            if random.random() < 0.3:
                emit("Button short press!")
                emit(f"[SCARF] local press → randomizer={rnd} ci={state['ci']}")
            else:
                emit(f"[SCARF][RCV] accepted pattern={state['pattern']} randomizer={rnd} "
                     f"ci={state['ci']} from node {random.choice(list(joined or peers))}")
            emit(f"Changing pattern: {state['pattern']} (randomizer {rnd} localRnd 99 palette=lava)")
            if gone is None and random.random() < 0.3:
                gone = random.choice(list(peers))
            elif gone is not None and gone in joined:
                joined.discard(gone)
                emit(f"[MESH] node {gone} timed out (peers: {len(joined)})")
                gone = None
        if time.time() > next_tempo:
            next_tempo = time.time() + random.uniform(25, 40)
            if state["beat"]:
                state["ti"] += 1
                state["beat"] = 0
                emit(f"eLongPress → tap-tempo OFF ti={state['ti']}")
            else:
                state["ti"] += 1
                emit(f"eLongPress → tap-tempo ON ti={state['ti']}")
                interval = random.choice([469, 500, 545, 600])
                for n in range(4):
                    active = int(n >= 1)
                    if active:
                        state["ti"] += 1
                        state["beat"] = interval + random.randint(-8, 8)
                    emit(f"eDown (tap-tempo) interval={state['beat'] if active else 0}ms active={active} ti={state['ti']}")
        if time.time() > next_tx:
            next_tx = time.time() + 5
            emit(f"[MESH][TX] node={self_id} ver=201 pattern={state['pattern']} ci={state['ci']} "
                 f"ti={state['ti']} beat={state['beat']} tap={int(bool(state['beat']))} "
                 f"peers={len(joined)} heap={random.randint(180000, 190000)}")
        if time.time() > next_mem:
            next_mem = time.time() + 60
            emit(f"[MEM] free: {random.randint(180000, 190000)}  min-free: 170000")
        time.sleep(0.05)


# ── Web server ────────────────────────────────────────────────────────────────

def make_handler(hub: Hub):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_args) -> None:
            pass

        def do_GET(self) -> None:
            if self.path in ("/", "/index.html"):
                body = PAGE.read_bytes()  # re-read so edits show on reload
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/events":
                self.stream_events()
            else:
                self.send_error(404)

        def stream_events(self) -> None:
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            q, backlog = hub.subscribe()
            try:
                self.send_event("backlog", backlog)
                while True:
                    try:
                        self.send_event("event", q.get(timeout=15))
                    except queue.Empty:
                        self.wfile.write(b": keepalive\n\n")
                        self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                hub.unsubscribe(q)

        def send_event(self, name: str, data) -> None:
            self.wfile.write(f"event: {name}\ndata: {json.dumps(data)}\n\n".encode())
            self.wfile.flush()

    return Handler


def bind_server(first_port: int, handler) -> ThreadingHTTPServer:
    for port in range(first_port, first_port + 20):
        try:
            server = ThreadingHTTPServer(("127.0.0.1", port), handler)
        except OSError:
            continue
        server.daemon_threads = True
        return server
    sys.exit(f"No free port in {first_port}–{first_port + 19}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--port", help="serial port (default: first /dev/cu.usbserial-* or usbmodem*)")
    src.add_argument("--replay", type=Path, metavar="LOG", help="replay a saved log instead of reading serial")
    src.add_argument("--demo", action="store_true", help="synthetic mesh, no scarf needed")
    ap.add_argument("--speed", type=float, default=1.0, help="replay speed multiplier; 0 = instant")
    ap.add_argument("--no-save", action="store_true", help="don't save the live session to logs/")
    ap.add_argument("--http", type=int, default=8790, metavar="PORT",
                    help="web server port; the next free one is used if it's taken")
    ap.add_argument("--no-browser", action="store_true")
    args = ap.parse_args()

    hub = Hub()
    server = bind_server(args.http, make_handler(hub))
    if args.replay:
        target = functools.partial(run_replay, hub, args.replay, args.speed)
    elif args.demo:
        target = functools.partial(run_demo, hub)
    else:
        save = None
        if not args.no_save:
            (REPO_DIR / "logs").mkdir(exist_ok=True)
            save = REPO_DIR / "logs" / f"meshviz-{datetime.now():%Y%m%d-%H%M%S}.log"
            print(f"Saving session to {save.relative_to(REPO_DIR)}", flush=True)
        target = functools.partial(run_serial, hub, args.port, save)
    threading.Thread(target=target, daemon=True).start()

    url = f"http://127.0.0.1:{server.server_port}/"
    print(f"meshviz on {url}  (Ctrl-C to quit)", flush=True)
    if not args.no_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
