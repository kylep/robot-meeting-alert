"""The two things robot-prime listens to: the Pico over USB (radar frames, the push-to-talk
button) and the Timer Camera over Wi-Fi (an MJPEG stream)."""
import base64
import glob
import http.client
import os
import re
import select
import threading
import time
import tty

RETRY_S = 3


class Pico:
    """USB serial link. Asks the Pico for every radar frame ("!rlog 1") and reports:
    on_radar(ts, raw) and on_button(down)."""

    def __init__(self, port, on_radar, on_button, log):
        self.port, self.on_radar, self.on_button, self.log = port, on_radar, on_button, log
        self.fd = None
        self.lock = threading.Lock()
        self.frames = 0
        self.status = "starting"
        self.on_connect = None  # called (no args) each time the Pico is opened

    def send(self, line):
        with self.lock:
            if self.fd is not None:
                try:
                    os.write(self.fd, (line + "\n").encode())
                except OSError:
                    pass

    def write(self, data, timeout=1.0):
        """Send raw bytes in one piece (other writers wait). False if the Pico isn't there."""
        with self.lock:
            if self.fd is None:
                return False
            view, end = memoryview(data), time.time() + timeout
            while view:
                try:
                    n = os.write(self.fd, view)
                except BlockingIOError:
                    n = 0
                except OSError:
                    return False
                view = view[n:]
                if view:
                    if time.time() > end:
                        return False
                    select.select([], [self.fd], [], 0.05)
            return True

    def run(self, stop):
        while not stop.is_set():
            ports = [self.port] if self.port else sorted(glob.glob("/dev/cu.usbmodem*"))
            if not ports:
                self.status = "no Pico on USB"
                stop.wait(RETRY_S)
                continue
            try:
                fd = os.open(ports[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
                tty.setraw(fd)
            except OSError as e:
                self.status = f"can't open {ports[0]}: {e.strerror}"
                stop.wait(RETRY_S)
                continue
            with self.lock:
                self.fd = fd
            self.log(f"Pico connected on {ports[0]}")
            if self.on_connect:
                self.on_connect()
            buf, last_row, last_ask = b"", 0.0, 0.0
            try:
                while not stop.is_set():
                    now = time.time()
                    if now - last_row > 2 and now - last_ask > 2:  # (re)start the radar log
                        self.send("!rlog 1")
                        last_ask = now
                        self.status = "connected, no radar frames" if last_row else "connected"
                    r, _, _ = select.select([fd], [], [], 0.5)
                    if not r:
                        continue
                    data = os.read(fd, 65536)
                    if not data:
                        raise OSError("port closed")
                    t = time.time()
                    buf += data
                    *lines, buf = buf.split(b"\n")
                    for raw_line in lines:
                        line = raw_line.decode("ascii", "replace").strip()
                        if line.startswith("R "):
                            raw = parse_radar(line)
                            if raw is not None:
                                self.frames += 1
                                last_row = t
                                self.status = "ok"
                                self.on_radar(t, raw)
                        elif line.startswith("B "):
                            self.on_button(line.split()[1] == "1")
            except OSError:
                self.log("Pico unplugged")
                self.status = "Pico unplugged"
            finally:
                with self.lock:
                    self.fd = None
                try:
                    os.write(fd, b"!rlog 0\n")
                except OSError:
                    pass
                os.close(fd)
            stop.wait(RETRY_S)


def parse_radar(line):
    """'R <ms> x,y,v - x,y,v' -> [(x, y, v) | None] * 3"""
    parts = line.split()
    if len(parts) != 5:
        return None
    out = []
    for p in parts[2:]:
        if p == "-":
            out.append(None)
        else:
            try:
                x, y, v = map(int, p.split(","))
            except ValueError:
                return None
            out.append((x, y, v))
    return out


def stream_login(secrets_path):
    """'Basic ...' from the camera firmware's secrets.h, or None."""
    try:
        text = open(secrets_path).read()
    except OSError:
        return None
    vals = {}
    for k in ("STREAM_USER", "STREAM_PASS"):
        m = re.search(r'#define\s+' + k + r'\s+"([^"]*)"', text)
        if not m:
            return None
        vals[k] = m.group(1)
    return "Basic " + base64.b64encode(f"{vals['STREAM_USER']}:{vals['STREAM_PASS']}".encode()).decode()


class Camera:
    """Reads the camera's MJPEG stream and calls on_frame(ts, jpeg) for every frame."""

    def __init__(self, host, secrets_path, size, fps, on_frame, log):
        self.host, self.secrets, self.size, self.fps = host, secrets_path, size, fps
        self.on_frame, self.log = on_frame, log
        self.frames = 0
        self.status = "starting"
        self.enabled = True  # robot-prime's camera switch: off = don't read the stream at all

    def _get(self, path, auth, timeout=5):
        c = http.client.HTTPConnection(self.host, 80, timeout=timeout)
        c.request("GET", path, headers={"Authorization": auth})
        return c, c.getresponse()

    def run(self, stop):
        while not stop.is_set():
            if not self.enabled:
                self.status = "off"
                stop.wait(0.5)
                continue
            auth = stream_login(self.secrets)
            if not auth:
                self.status = f"no stream login in {self.secrets}"
                stop.wait(10)
                continue
            try:
                c, r = self._get(f"/config?size={self.size}&fps={self.fps}", auth)
                r.read()
                c.close()
                if r.status == 401:
                    self.status = "camera refused the login (check secrets.h)"
                    stop.wait(10)
                    continue
                c, r = self._get("/stream", auth, timeout=10)
                if r.status != 200:
                    raise OSError(f"HTTP {r.status}")
                self.log(f"camera streaming from {self.host}")
                self.status = "ok"
                buf = b""
                while not stop.is_set() and self.enabled:
                    chunk = r.read1(65536) if hasattr(r, "read1") else r.read(4096)
                    if not chunk:
                        raise OSError("stream ended")
                    buf += chunk
                    while True:
                        s = buf.find(b"\xff\xd8")
                        e = buf.find(b"\xff\xd9", s + 2) if s >= 0 else -1
                        if e < 0:
                            if s > 0:
                                buf = buf[s:]
                            break
                        self.frames += 1
                        self.on_frame(time.time(), buf[s:e + 2])
                        buf = buf[e + 2:]
                c.close()
            except (OSError, http.client.HTTPException) as e:
                self.status = f"no camera at {self.host}: {e}"
                stop.wait(RETRY_S)
