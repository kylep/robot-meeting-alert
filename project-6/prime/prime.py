#!/usr/bin/env python3
"""robot-prime: the desk buddy's brain on the laptop.

    make run        (or: .venv/bin/python prime.py)

Shows the radar, the camera, the mic level and a chat in a browser window
(http://127.0.0.1:8765), keeps the radar and camera history (recordings/prime/, capped),
turns the push-to-talk button into text for a Codex session, and speaks Codex's replies
in Kokoro's af_heart voice while the buddy's mouth moves. Ctrl-C quits; the Codex session
ends with it and a fresh one starts next time.
"""
import base64
import json
import os
import signal
import sys
import threading
import time
import tomllib
import webbrowser
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from brain import Brain  # noqa: E402
from devices import Camera, Pico  # noqa: E402
from history import History  # noqa: E402
from faces import Faces  # noqa: E402
from tracker import Tracker, describe  # noqa: E402
from voice import strip_tag  # noqa: E402


def load_config():
    def merge(a, b):
        for k, v in b.items():
            a[k] = merge(a.get(k, {}), v) if isinstance(v, dict) else v
        return a
    with open(os.path.join(HERE, "config.toml"), "rb") as f:
        cfg = tomllib.load(f)
    local = os.path.join(HERE, "config.local.toml")
    if os.path.exists(local):
        with open(local, "rb") as f:
            cfg = merge(cfg, tomllib.load(f))
    return cfg


def parse_when(s):
    """'now', '90' or '90 seconds ago', '14:03', '14:03:22', '2026-12-07 14:03:22' -> epoch."""
    s = str(s).strip().lower()
    now = time.time()
    if s in ("", "now"):
        return now
    for unit, mult in (("hours ago", 3600), ("minutes ago", 60), ("seconds ago", 1),
                       ("hour ago", 3600), ("minute ago", 60), ("s ago", 1), ("m ago", 60), ("h ago", 3600)):
        if s.endswith(unit):
            return now - float(s[: -len(unit)].strip()) * mult
    try:
        return now - float(s)
    except ValueError:
        pass
    for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%dT%H:%M:%S", "%Y-%m-%d %H:%M"):
        try:
            return datetime.strptime(s, fmt).timestamp()
        except ValueError:
            pass
    for fmt in ("%H:%M:%S", "%H:%M"):
        try:
            t = datetime.strptime(s, fmt).time()
        except ValueError:
            continue
        d = datetime.combine(datetime.now().date(), t)
        if d.timestamp() > now + 60:
            d -= timedelta(days=1)
        return d.timestamp()
    raise ValueError(f"can't read the time {s!r}; use HH:MM:SS, 'YYYY-MM-DD HH:MM:SS' or 'N seconds ago'")


def stamp(ts):
    return time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(ts))


class App:
    def __init__(self, cfg):
        self.cfg = cfg
        self.stop = threading.Event()
        self.logs = []      # (id, time, text)
        self.chat = []      # (id, role, text)
        self.draft = ""     # the reply as it streams in
        self._seq = 0
        self.lock = threading.Lock()
        self.last_radar = (0.0, [None] * 3)
        self.people = [None] * 3
        self.tracker = Tracker(cfg["pico"]["radar_max_mm"])
        self.last_frame = (0.0, None)
        self.frame_no = 0
        self.disk = 0
        self.stt_info = ""
        hist_dir = os.path.normpath(os.path.join(HERE, cfg["history"]["folder"]))
        self.history = History(hist_dir, int(cfg["history"]["cap_gb"] * 1e9))
        self.faces = Faces(os.path.join(HERE, "models"), os.path.join(hist_dir, "faces"), self.log)
        self.pico = Pico(cfg["pico"]["port"] or None, self.on_radar, self.on_button, self.log)
        cam = cfg["camera"]
        self.camera = Camera(cam["host"], os.path.normpath(os.path.join(HERE, cam["secrets"])),
                             cam["size"], cam["fps"], self.on_frame, self.log)
        from voice import Ears, Mouth
        v = cfg["voice"]
        self.ears = Ears(v["stt_model"], v.get("mic", ":default"), self.log)
        self.mouth = Mouth(v["tts_model"], v["voice"], v["speed"],
                           lambda n: self.pico.send(f"!mouth {n}"), self.log,
                           pico_write=self.pico.write if v.get("output") == "pico" else None,
                           boost=v.get("speaker_boost", 1.0))
        b = dict(cfg["brain"], workdir=os.path.join(HERE, "workspace"))
        os.makedirs(b["workdir"], exist_ok=True)
        self.state_path = os.path.join(b["workdir"], "state.json")
        self.camera.enabled = self.load_state().get("camera_on", True)
        self.mixer = {"voice": 100, "boost": float(v.get("speaker_boost", 1.0)), "sounds": 100,
                      "speaker": "buddy" if v.get("output") == "pico" else "laptop"}
        self.mixer.update({k: x for k, x in self.load_state().get("mixer", {}).items() if k in self.mixer})
        self.apply_mixer()
        self.head_on = False  # are the servos being driven? The Pico starts limp.

        def pico_connected():
            self.head_on = False  # a fresh Pico starts limp; after a robot-prime restart,
            self.pico.send("!limp")  # make it limp too, so the panel's state is the truth
            self.pico.send(f"!tvol {int(self.mixer['sounds'])}")
        self.pico.on_connect = pico_connected
        self.brain = Brain(b, self.tools(), self.on_delta, self.on_reply, self.on_event, self.log)

    # ------------------------------------------------------------------ switches
    def load_state(self):
        try:
            with open(self.state_path) as f:
                return json.load(f)
        except (OSError, ValueError):
            return {}

    def save_state(self, key, value):
        state = self.load_state()
        state[key] = value
        with open(self.state_path, "w") as f:
            json.dump(state, f)

    def apply_mixer(self):
        m = self.mixer
        self.mouth.volume = m["voice"] / 100
        self.mouth.boost = m["boost"]
        self.mouth.use_pico = m["speaker"] == "buddy" and self.mouth.pico_write is not None
        self.pico.send(f"!tvol {int(m['sounds'])}")

    def set_mixer(self, changes):
        """The window's sound panel: voice 0-100 %, boost 1-8, sounds 0-100 %, speaker buddy|laptop."""
        limits = {"voice": (0, 100), "boost": (1, 8), "sounds": (0, 100)}
        for k, x in changes.items():
            if k in limits:
                try:
                    lo, hi = limits[k]
                    self.mixer[k] = min(hi, max(lo, float(x)))
                except (TypeError, ValueError):
                    pass
            elif k == "speaker" and x in ("buddy", "laptop"):
                self.mixer[k] = x
        self.apply_mixer()
        self.save_state("mixer", self.mixer)

    def set_camera(self, on):
        """The window's camera switch. Off: the stream isn't read, nothing is recorded or
        checked for faces, and Codex is told the camera is off. Remembered across restarts."""
        self.camera.enabled = on
        if not on:
            self.last_frame = (0.0, None)
            self.faces.current = (0.0, [])
        self.save_state("camera_on", on)
        self.log("camera switched " + ("on" if on else "off"))

    # ------------------------------------------------------------------ events
    def _next(self):
        self._seq += 1
        return self._seq

    def log(self, text):
        with self.lock:
            self.logs.append((self._next(), time.strftime("%H:%M:%S"), text))
            del self.logs[:-300]
        print(time.strftime("%H:%M:%S"), text, flush=True)

    def say_chat(self, role, text):
        with self.lock:
            self.chat.append((self._next(), role, text))
            del self.chat[:-200]

    def on_radar(self, ts, raw):
        self.history.add_radar(ts, raw)
        self.people = self.tracker.update(raw)
        self.last_radar = (ts, raw)

    def on_frame(self, ts, jpeg):
        self.history.add_frame(ts, jpeg)
        self.last_frame = (ts, jpeg)
        self.frame_no += 1

    def on_button(self, down):
        # Off the caller's thread: the Pico reader and the web server must never wait on audio.
        self.log("button down: listening" if down else "button up")
        threading.Thread(target=self.talk_start if down else self.talk_end, daemon=True).start()

    def talk_start(self):
        self.mouth.hush()  # pressing the button interrupts the buddy
        try:
            self.ears.start()
        except Exception as e:
            self.log(f"mic failed: {e}")
            return
        self.pico.send("!beep")  # "talk now"

    def talk_end(self):
        text, secs, took = self.ears.stop()
        if secs:
            self.stt_info = f"{secs:.1f} s heard, {took:.2f} s to transcribe"
        if text:
            self.say_chat("you", text)
            self.brain.ask(text, "voice")
        elif secs >= 0.3:
            self.log("didn't catch any words")

    def on_delta(self, d):
        self.draft += d
        self.mouth.feed(d)

    def on_reply(self, text):
        self.mouth.flush()
        self.draft = ""
        self.say_chat("buddy", strip_tag(text))

    def on_event(self, kind, text):
        self.say_chat(kind, text)

    # ------------------------------------------------------------------ Codex's tools
    def radar_people_at(self, ts):
        rows = self.history.radar_window(ts - 3, ts)
        if not rows:
            return None, []
        tr = Tracker(self.cfg["pico"]["radar_max_mm"])
        out = [None] * 3
        for _, raw in rows:
            out = tr.update(raw)
        return rows[-1][0], [describe(p) for p in out if p]

    def tools(self):
        when = {"type": "object", "properties": {"time": {"type": "string", "description":
                "Local time: 'HH:MM:SS' (today), 'YYYY-MM-DD HH:MM:SS', or 'N seconds ago' / 'N minutes ago'."}},
                "required": ["time"]}
        span = {"type": "object", "properties": {
            "start": {"type": "string", "description": "Start, same formats as radar_at's time."},
            "end": {"type": "string", "description": "End, same formats; 'now' for now."}},
            "required": ["start", "end"]}
        none = {"type": "object", "properties": {}}

        def text(obj):
            return [{"type": "inputText", "text": json.dumps(obj)}]

        def radar_now(_):
            ts, raw = self.last_radar
            if time.time() - ts > 3:
                return text({"error": "no radar readings in the last 3 seconds (Pico unplugged?)"})
            return text({"time": stamp(ts), "people": [describe(p) for p in self.people if p]})

        def radar_at(a):
            ts = parse_when(a["time"])
            got, people = self.radar_people_at(ts)
            if got is None:
                return text({"error": f"no radar history around {stamp(ts)}"})
            return text({"time": stamp(got), "people": people})

        def radar_between(a):
            t0, t1 = parse_when(a["start"]), parse_when(a["end"])
            if t1 - t0 > 7 * 86400:
                return text({"error": "at most 7 days at a time"})
            rows = self.history.radar_window(t0, t1)
            tr = Tracker(self.cfg["pico"]["radar_max_mm"])
            changes, last_n = [], None
            for ts, raw in rows:
                n = sum(1 for p in tr.update(raw) if p)
                if n != last_n:
                    changes.append((ts, n))
                    last_n = n
            # merge flickers shorter than 5 s, then keep it short
            merged = []
            for i, (ts, n) in enumerate(changes):
                nxt = changes[i + 1][0] if i + 1 < len(changes) else t1
                if nxt - ts >= 5 or i == 0:
                    if not merged or merged[-1][1] != n:
                        merged.append((ts, n))
            merged = merged[-80:]
            return text({"from": stamp(t0), "to": stamp(t1), "readings": len(rows),
                         "people_count_changes": [{"time": stamp(ts), "people": n} for ts, n in merged]})

        def image(ts, jpeg):
            return [{"type": "inputText", "text": f"Camera frame taken at {stamp(ts)}."},
                    {"type": "inputImage", "imageUrl": "data:image/jpeg;base64," + base64.b64encode(jpeg).decode()}]

        off = {"error": "the camera is switched off in robot-prime's window; only saved history is available"}

        def camera_now(_):
            if not self.camera.enabled:
                return text(off)
            ts, jpeg = self.last_frame
            if not jpeg or time.time() - ts > 5:
                return text({"error": "no camera picture in the last 5 seconds (camera off?)"})
            return image(ts, jpeg)

        def camera_at(a):
            ts = parse_when(a["time"])
            got = self.history.frame_at(ts)
            if not got:
                return text({"error": f"no saved camera picture near {stamp(ts)}"})
            return image(*got)

        def visible():
            ts, faces = self.faces.current
            if not self.faces.ready:
                raise RuntimeError("face recognition is still loading")
            fresh = time.time() - ts < 2
            return ts, (faces if fresh else [])

        def who_is_here(_):
            if not self.camera.enabled:
                return text(off)
            ts, faces = visible()
            out = []
            for f in faces:
                x, y, w, h = f["box"]
                cx = x + w / 2
                out.append({"who": f["name"], "id": f["id"], "similarity": f["similarity"],
                            "where_in_picture": "left" if cx < 0.38 else ("right" if cx > 0.62 else "middle")})
            return text({"time": stamp(ts) if ts else None, "faces": out,
                         "note": "Picture left/right is the robot's left/right. 'Person N' = a face seen before but not named; 'someone' = too unclear to tell."})

        def name_person(a):
            who = str(a.get("person") or "").strip()
            if who:
                pid = who if who in self.faces.people else "p" + who.lower().replace("person", "").strip()
            else:
                _, faces = visible()
                known = [f for f in faces if f["id"] != "?"]
                if len(known) != 1:
                    return text({"error": f"I need exactly one clear face in view to name it; I see {len(known)}. Or pass person='Person N'."})
                pid = known[0]["id"]
            old = self.faces.label(pid)
            name = self.faces.name_id(pid, a["name"])
            self.log(f"{old} is now named {name}")
            return text({"ok": True, "named": f"{old} -> {name}", "note": "Their past sightings are now under this name too."})

        def forget_name(a):
            n = self.faces.forget_name(a["name"])
            return text({"ok": n > 0, "ids_unnamed": n})

        def face_sightings(a):
            t0, t1 = parse_when(a["start"]), parse_when(a["end"])
            out = {}
            for who, visits in self.faces.sightings(t0, t1).items():
                if who == "someone":
                    continue
                out[who] = [{"from": stamp(v[0]), "to": stamp(v[1])} for v in visits][-30:]
            return text({"from": stamp(t0), "to": stamp(t1), "seen": out,
                         "note": "Faces only count when the camera saw them clearly; use camera_at to look at a moment."})

        named = {"type": "object", "properties": {
            "name": {"type": "string", "description": "The person's name."},
            "person": {"type": "string", "description": "Optional: which face, e.g. 'Person 2'. Default: the one clear face in view now."}},
            "required": ["name"]}
        just_name = {"type": "object", "properties": {"name": {"type": "string"}}, "required": ["name"]}

        return {
            "who_is_here": ("Faces the camera sees right now, recognised on this laptop: names, or 'Person N' for a face seen before but not yet named.", none, who_is_here),
            "name_person": ("Give a face a name, e.g. when someone says who they are. Also names all their past sightings. Only do this when the person says their name or clearly asks.", named, name_person),
            "forget_name": ("Remove a name from the faces it was given to (they go back to 'Person N').", just_name, forget_name),
            "face_sightings": ("Who the camera recognised over a time span, as visits (from/to times).", span, face_sightings),
            "radar_now": ("Where people are right now, from the radar (up to 3 people, distance and direction).", none, radar_now),
            "radar_at": ("Where people were at a past moment, from the saved radar history.", when, radar_at),
            "radar_between": ("How many people were in front of the robot over a time span: the times the count changed.", span, radar_between),
            "camera_now": ("The camera's latest picture of the room in front of the robot.", none, camera_now),
            "camera_at": ("The saved camera picture nearest a past moment. Older history keeps fewer pictures (1 a second after an hour, 1 per 10 s after a day, 1 a minute after a week).", when, camera_at),
        }

    # ------------------------------------------------------------------ upkeep
    def face_loop(self):
        """Look for faces in the newest frame, about 3 times a second."""
        last = 0.0
        while not self.stop.wait(0.33):
            ts, jpeg = self.last_frame
            if not self.faces.ready or not jpeg or ts == last:
                continue
            last = ts
            try:
                self.faces.process(ts, jpeg)
            except Exception as e:
                self.log(f"face check failed: {e}")

    def housekeeping(self):
        last_compact = 0.0
        while not self.stop.wait(1):
            self.history.flush()
            if time.time() - last_compact > 600:
                last_compact = time.time()
                try:
                    self.history.compact()
                    self.disk = self.history.usage()
                except OSError as e:
                    self.log(f"history upkeep failed: {e}")

    def faces_now(self):
        ts, faces = self.faces.current
        if time.time() - ts > 2:
            return []
        return [{"name": f["name"], "id": f["id"], "box": f["box"], "similarity": f["similarity"]} for f in faces]

    def annotated_frame(self):
        """The newest frame with boxes and names drawn on the faces (for the window)."""
        _, jpeg = self.last_frame
        faces = self.faces_now()
        if not jpeg or not faces:
            return jpeg
        import cv2
        import numpy as np
        img = cv2.imdecode(np.frombuffer(jpeg, np.uint8), cv2.IMREAD_COLOR)
        if img is None:
            return jpeg
        h, w = img.shape[:2]
        for f in faces:
            x, y, bw, bh = f["box"]
            p1, p2 = (int(x * w), int(y * h)), (int((x + bw) * w), int((y + bh) * h))
            colour = (71, 179, 255) if f["id"] != "?" else (160, 160, 160)
            cv2.rectangle(img, p1, p2, colour, 2)
            cv2.putText(img, f["name"], (p1[0], max(16, p1[1] - 6)), cv2.FONT_HERSHEY_SIMPLEX, 0.6, colour, 2)
        ok, out = cv2.imencode(".jpg", img, [cv2.IMWRITE_JPEG_QUALITY, 80])
        return out.tobytes() if ok else jpeg

    def snapshot(self, since_log, since_chat):
        ts, raw = self.last_radar
        fresh = time.time() - ts < 2
        with self.lock:
            logs = [l for l in self.logs if l[0] > since_log]
            chat = [c for c in self.chat if c[0] > since_chat]
        return {
            "radar": {"raw": raw if fresh else [None] * 3, "people": self.people if fresh else [None] * 3,
                      "status": self.pico.status, "frames": self.pico.frames},
            "camera": {"status": self.camera.status, "frames": self.frame_no, "every": self.cfg["camera"]["ui_every"],
                       "on": self.camera.enabled},
            "faces": self.faces_now(),
            "mic": {"on": self.ears.recording, "level": round(self.ears.level, 3), "info": self.stt_info},
            "voice": {"speaking": self.mouth.speaking,
                      "latency": round(self.mouth.last_latency, 2) if self.mouth.last_latency else None},
            "brain": {"status": self.brain.status, "busy": self.brain.busy, "draft": strip_tag(self.draft)},
            "head": {"on": self.head_on},
            "disk": self.disk, "cap": self.history.cap,
            "logs": logs, "chat": chat, "mixer": self.mixer,
        }

    def start(self):
        for target in (self.pico.run, self.camera.run, self.mouth.run, self.brain.run):
            threading.Thread(target=target, args=(self.stop,), daemon=True).start()
        threading.Thread(target=self.housekeeping, daemon=True).start()
        threading.Thread(target=self.face_loop, daemon=True).start()
        def load_models():
            try:
                self.mouth.load()
                self.ears.load()
                self.faces.load()
            except Exception as e:
                self.log(f"model load failed: {e}")
        threading.Thread(target=load_models, daemon=True).start()

    def shutdown(self):
        self.stop.set()
        self.brain.stop()
        self.pico.send("!mouth 0")
        self.history.close()


def make_handler(app, port):
    web = os.path.join(HERE, "web")
    hosts = {f"127.0.0.1:{port}", f"localhost:{port}"}
    origins = {f"http://{h}" for h in hosts}

    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _host_ok(self):
            # A web page elsewhere must not drive the buddy: refuse other Host names (DNS
            # rebinding) and, for POSTs, other origins and non-JSON bodies (cross-site forms).
            if self.headers.get("Host") not in hosts:
                self._send(403, b"forbidden", "text/plain")
                return False
            return True

        def do_GET(self):
            if not self._host_ok():
                return
            if self.path in ("/", "/index.html"):
                with open(os.path.join(web, "index.html"), "rb") as f:
                    self._send(200, f.read(), "text/html; charset=utf-8")
            elif self.path.startswith("/frame.jpg"):
                jpeg = app.annotated_frame()
                if jpeg:
                    self._send(200, jpeg, "image/jpeg")
                else:
                    self._send(404, b"", "text/plain")
            elif self.path == "/events":
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                since_log = since_chat = 0
                try:
                    while not app.stop.is_set():
                        s = app.snapshot(since_log, since_chat)
                        if s["logs"]:
                            since_log = s["logs"][-1][0]
                        if s["chat"]:
                            since_chat = s["chat"][-1][0]
                        self.wfile.write(b"data: " + json.dumps(s, default=float).encode() + b"\n\n")
                        self.wfile.flush()
                        time.sleep(0.15)
                except (BrokenPipeError, ConnectionResetError):
                    pass
            else:
                self._send(404, b"not found", "text/plain")

        def do_POST(self):
            if not self._host_ok():
                return
            if (self.headers.get("Origin") not in origins
                    or not self.headers.get("Content-Type", "").startswith("application/json")):
                self._send(403, b"forbidden", "text/plain")
                return
            n = int(self.headers.get("Content-Length", 0))
            try:
                body = json.loads(self.rfile.read(n) or b"{}")
            except ValueError:
                body = {}
            if self.path == "/chat":
                t = str(body.get("text", "")).strip()
                if t:
                    app.mouth.hush()
                    app.say_chat("you", t)
                    app.brain.ask(t, "typed")
                self._send(204, b"", "text/plain")
            elif self.path == "/talk":
                app.on_button(bool(body.get("down")))
                self._send(204, b"", "text/plain")
            elif self.path == "/camera":
                app.set_camera(bool(body.get("on")))
                self._send(204, b"", "text/plain")
            elif self.path == "/mixer":
                app.set_mixer(body)
                self._send(204, b"", "text/plain")
            elif self.path == "/test":
                if body.get("what") == "voice":
                    app.mouth.hush()
                    app.mouth.say("Hi! This is how loud I talk.")
                elif body.get("what") == "alert":
                    app.pico.send("PLAY")  # the meeting alert sound
                self._send(204, b"", "text/plain")
            elif self.path == "/head":  # pan-tilt servos: pulse widths in microseconds
                if body.get("limp"):
                    app.pico.send("!limp")
                    app.head_on = False
                else:
                    try:
                        pan, tilt = int(body.get("pan", 1500)), int(body.get("tilt", 1500))
                    except (TypeError, ValueError):
                        pan = tilt = 1500
                    clamp = lambda v: max(600, min(2400, v))
                    try:  # degrees a second; the servo moves about 1 degree per 11 us
                        speed = max(5, min(600, int(body.get("speed", 90)))) * 11
                    except (TypeError, ValueError):
                        speed = 990
                    app.pico.send(f"!look {clamp(pan)} {clamp(tilt)} {speed}")
                    app.head_on = True
                self._send(204, b"", "text/plain")
            elif self.path == "/hush":
                app.mouth.hush()
                self._send(204, b"", "text/plain")
            else:
                self._send(404, b"not found", "text/plain")

    return H


def main():
    cfg = load_config()
    app = App(cfg)
    app.start()
    port = cfg["web"]["port"]
    server = ThreadingHTTPServer(("127.0.0.1", port), make_handler(app, port))
    server.daemon_threads = True
    url = f"http://127.0.0.1:{port}/"
    app.log(f"robot-prime window: {url}")
    if cfg["web"]["open_browser"]:
        threading.Timer(0.5, webbrowser.open, args=(url,)).start()

    def quit_(*_):
        app.log("quitting")
        app.shutdown()
        threading.Thread(target=server.shutdown, daemon=True).start()
    signal.signal(signal.SIGINT, quit_)
    signal.signal(signal.SIGTERM, quit_)
    server.serve_forever()


if __name__ == "__main__":
    main()
