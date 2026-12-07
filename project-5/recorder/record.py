#!/usr/bin/env python3
"""Record the radar, the camera and push-to-talk sound, all day, on one clock.

    python3 record.py [--no-radar] [--no-audio] [--no-video]

Or, from this folder: `make start` (runs in the background), `make status`,
`make stop`; `make record` runs it in the terminal.

Standard library only, plus ffmpeg. Ctrl-C (or SIGTERM) stops it cleanly. A source
that is missing (camera off, Pico unplugged) is retried every few seconds while the
others keep recording.

The microphone is off unless the push-to-talk button on the Pico is held. Holding it
starts the laptop's mic; the Pico beeps once the mic is really recording (talk after
the beep), and double-beeps when the button is let go and the mic is off again.

Everything lands in <repo>/recordings/YYYY-MM-DD/, which git ignores:

    radar.csv                 one row per radar frame (about 10 a second)
                              epoch,pico_ms,x1_mm,y1_mm,v1_cms,x2_mm,... (blank = empty slot)
    audio-HHMMSS.flac         the laptop mic, 16 kHz mono, one file per hold of the button
    audio-HHMMSS.times.csv    sample,epoch  once a second: which sample arrived when
    video-HHMMSS.mkv          the camera, H.264, a new file every 10 minutes
    video-HHMMSS.frames.csv   frame,epoch,bytes  one row per frame, in file order
    index.jsonl               when each file was opened and closed, every button press
                              and release, and any trouble
    ffmpeg.log                ffmpeg's complaints, if any

Lining things up: every `epoch` is this laptop's clock (seconds since 1970, UTC) at
the moment the data reached the laptop. Radar rows are a few ms late (USB). Audio
samples and video frames are later than the real moment by their capture and Wi-Fi
delay (roughly 0.1 to 0.3 s for video), which is a steady offset and can be measured
once, for example with a clap in front of the camera. Frame N of a video file is row N
of its frames.csv, so a radar row lines up with the frame whose epoch is nearest.
`pico_ms` is the Pico's own clock (ms since it booted), which gives even spacing
between radar frames when the USB timing jitters.
"""
import argparse
import base64
import glob
import http.client
import json
import os
import re
import select
import shutil
import signal
import subprocess
import threading
import time
import tty

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
REC_DIR = os.path.join(ROOT, "recordings")
SECRETS = os.path.join(HERE, "..", "camera", "timercam_web", "secrets.h")

CHUNK_S = 600  # a new audio and video file on every 10-minute mark
AUDIO_RATE = 16000
AUDIO_BLOCK = AUDIO_RATE // 10 * 2  # bytes in 100 ms
MIN_FREE_GB = 3.0  # stop before the disk fills
RETRY_S = 5

stop = threading.Event()
talk = threading.Event()  # set while the push-to-talk button is held


class Pico:
    """The open serial port, shared so the audio side can ask the Pico to beep."""

    lock = threading.Lock()
    fd: "int | None" = None

    @classmethod
    def send(cls, text):
        with cls.lock:
            if cls.fd is not None:
                try:
                    os.write(cls.fd, text.encode() + b"\n")
                except OSError:
                    pass


def day_dir(t):
    d = os.path.join(REC_DIR, time.strftime("%Y-%m-%d", time.localtime(t)))
    os.makedirs(d, exist_ok=True)
    return d


def clock(t):
    return time.strftime("%H%M%S", time.localtime(t))


class Index:
    """index.jsonl: one line per thing that happened, written straight away."""

    lock = threading.Lock()

    @classmethod
    def add(cls, event, **more):
        t = time.time()
        with cls.lock, open(os.path.join(day_dir(t), "index.jsonl"), "a") as f:
            f.write(json.dumps({"epoch": round(t, 3), "event": event, **more}) + "\n")


class Stats:
    """What the status line shows. Each source updates its own entry."""

    def __init__(self):
        self.state = {"radar": "starting", "audio": "starting", "video": "starting"}
        self.count = {"radar": 0, "audio": 0, "video": 0}  # frames, 100 ms blocks, frames
        self.said = dict(self.state)

    def set(self, kind, text):
        self.state[kind] = text
        if self.said.get(kind) != text:  # log a change of state once, not every retry
            self.said[kind] = text
            Index.add("state", kind=kind, state=text)


stats = Stats()


class Encoder:
    """An ffmpeg that reads raw data on stdin and writes one compressed file."""

    def __init__(self, in_args, out_args, path):
        self.path = path
        self.log = open(os.path.join(os.path.dirname(path), "ffmpeg.log"), "ab")
        cmd = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *in_args, "-i", "-", *out_args, path]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=self.log)

    def write(self, data):
        assert self.proc.stdin is not None
        self.proc.stdin.write(data)

    def close(self):
        try:
            if self.proc.stdin:
                self.proc.stdin.close()
            self.proc.wait(timeout=30)
        except (OSError, subprocess.TimeoutExpired):
            self.proc.kill()
        self.log.close()


class Chunked:
    """Writes a stream as one encoded file plus one timing file per 10-minute chunk."""

    def __init__(self, kind, ext, in_args, out_args, times_name, times_header):
        self.kind, self.ext, self.in_args, self.out_args = kind, ext, in_args, out_args
        self.times_name, self.times_header = times_name, times_header
        self.enc = None
        self.times = None
        self.chunk = None
        self.n = 0  # frames or samples written to the open file
        self.base = ""

    def roll(self, t):
        """Make sure the file for time t is open. True when a new one was just started."""
        if self.enc is not None and self.chunk == int(t // CHUNK_S):
            return False
        self.close()
        self.chunk = int(t // CHUNK_S)
        self.base = os.path.join(day_dir(t), f"{self.kind}-{clock(t)}")
        while os.path.exists(self.base + self.ext):  # two files in one second
            self.base += "b"
        self.enc = Encoder(self.in_args, self.out_args, self.base + self.ext)
        self.times = open(f"{self.base}.{self.times_name}.csv", "w")
        self.times.write(self.times_header + "\n")
        self.n = 0
        Index.add("open", kind=self.kind, file=os.path.basename(self.base + self.ext), start=round(t, 3))
        return True

    def close(self):
        if self.enc is None:
            return
        self.enc.close()
        if self.times:
            self.times.close()
        Index.add("close", kind=self.kind, file=os.path.basename(self.base + self.ext), count=self.n)
        self.enc = None


# ---------------------------------------------------------------- radar

RADAR_HEADER = "epoch,pico_ms,x1_mm,y1_mm,v1_cms,x2_mm,y2_mm,v2_cms,x3_mm,y3_mm,v3_cms"


def radar_row(t, line):
    """'R 5597 -150,650,3 - -' -> a CSV row, or None if the line is damaged."""
    parts = line.split()
    if len(parts) != 5 or not parts[1].isdigit():
        return None
    cells = [f"{t:.3f}", parts[1]]
    for p in parts[2:]:
        if p == "-":
            cells += ["", "", ""]
        elif re.fullmatch(r"-?\d+,-?\d+,-?\d+", p):
            cells += p.split(",")
        else:
            return None
    return ",".join(cells)


def button_line(line):
    """'B 1 5597' / 'B 0 5597': the push-to-talk button went down / up."""
    parts = line.split()
    if len(parts) != 3 or parts[1] not in ("0", "1"):
        return
    down = parts[1] == "1"
    Index.add("button", down=down, pico_ms=int(parts[2]) if parts[2].isdigit() else None)
    if down:
        talk.set()
    else:
        talk.clear()


def record_pico(port_arg, want_radar):
    """Everything from the Pico's USB port: radar frames and the button."""
    if not want_radar:
        stats.set("radar", "off")
    while not stop.is_set():
        ports = [port_arg] if port_arg else sorted(glob.glob("/dev/cu.usbmodem*"))
        if not ports:
            stats.set("radar", "no Pico on USB")
            stop.wait(RETRY_S)
            continue
        try:
            fd = os.open(ports[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            tty.setraw(fd)
        except OSError as e:
            stats.set("radar", f"can't open {ports[0]}: {e.strerror}")
            stop.wait(RETRY_S)
            continue
        out, out_day, buf, last_row, last_ask = None, "", b"", 0.0, 0.0
        with Pico.lock:
            Pico.fd = fd
        try:
            while not stop.is_set():
                now = time.time()
                if want_radar and now - last_row > 2 and now - last_ask > 2:  # (re)start the Pico's radar log
                    os.write(fd, b"!rlog 1\n")
                    last_ask = now
                    if last_row:
                        stats.set("radar", "Pico connected, no radar frames")
                r, _, _ = select.select([fd], [], [], 0.5)
                if not r:
                    continue
                data = os.read(fd, 65536)
                if not data:
                    raise OSError("port closed")
                t = time.time()
                buf += data
                *lines, buf = buf.split(b"\n")
                for raw in lines:
                    line = raw.decode("ascii", "replace").strip()
                    if line.startswith("B "):
                        button_line(line)
                    row = radar_row(t, line) if want_radar and line.startswith("R ") else None
                    if row is None:
                        continue
                    d = day_dir(t)
                    if d != out_day:
                        if out:
                            out.close()
                        path = os.path.join(d, "radar.csv")
                        new = not os.path.exists(path)
                        out, out_day = open(path, "a"), d
                        if new:
                            out.write(RADAR_HEADER + "\n")
                    assert out is not None
                    out.write(row + "\n")
                    stats.count["radar"] += 1
                    last_row = t
                    stats.set("radar", "ok")
                if out:
                    out.flush()
        except OSError:
            if want_radar:
                stats.set("radar", "Pico unplugged")
        finally:
            talk.clear()  # no button, no microphone
            Pico.send("!rlog 0")
            with Pico.lock:
                Pico.fd = None
            os.close(fd)
            if out:
                out.close()
        stop.wait(RETRY_S)


# ---------------------------------------------------------------- audio


def record_audio(device):
    sink = Chunked("audio", ".flac", ["-f", "s16le", "-ar", str(AUDIO_RATE), "-ac", "1"], ["-c:a", "flac"],
                   "times", "sample,epoch")
    cmd = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "avfoundation", "-i", device,
           "-ac", "1", "-ar", str(AUDIO_RATE), "-f", "s16le", "-"]
    while not stop.is_set():
        stats.set("audio", "mic off (hold the button to talk)")
        if not talk.wait(0.2):
            continue
        try:
            mic = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        except OSError as e:
            stats.set("audio", f"can't run ffmpeg: {e.strerror}")
            stop.wait(RETRY_S)
            continue
        assert mic.stdout is not None and mic.stderr is not None
        last_mark = 0.0
        live = failed = False
        try:
            while talk.is_set() and not stop.is_set():
                block = mic.stdout.read(AUDIO_BLOCK)
                if not block:
                    err = mic.stderr.read().decode("utf-8", "replace").strip().splitlines()
                    stats.set("audio", "mic stopped: " + (err[-1][:80] if err else "ffmpeg exited"))
                    failed = True
                    break
                if not talk.is_set():  # let go while this block was arriving: drop it
                    break
                t = time.time()
                if not live:  # the mic is really recording: tell the Pico to beep "go"
                    live = True
                    Pico.send("!beep")
                if sink.roll(t):
                    last_mark = 0.0
                assert sink.times is not None and sink.enc is not None
                if t - last_mark >= 1:  # the block just read ended at t; its first sample is sink.n
                    sink.times.write(f"{sink.n},{t - len(block) / 2 / AUDIO_RATE:.3f}\n")
                    sink.times.flush()
                    last_mark = t
                sink.enc.write(block)
                sink.n += len(block) // 2
                stats.count["audio"] += 1
                stats.set("audio", "recording")
        except OSError as e:
            stats.set("audio", f"encoder failed: {e.strerror}")
            failed = True
        finally:
            mic.terminate()
            mic.wait()
            sink.close()
        if failed:
            talk.clear()  # wait for the next press before trying again
            stop.wait(RETRY_S)


# ---------------------------------------------------------------- video


def camera_login():
    """The stream's user and password from the camera firmware's secrets.h."""
    try:
        text = open(SECRETS).read()
    except OSError:
        return None
    found = {k: re.search(rf'#define\s+{k}\s+"(.*)"', text) for k in ("STREAM_USER", "STREAM_PASS")}
    if not all(found.values()):
        return None
    pair = ":".join(m.group(1) for m in found.values() if m)
    return "Basic " + base64.b64encode(pair.encode()).decode()


def record_video(host, size, fps, auth):
    sink = Chunked("video", ".mkv", ["-f", "mjpeg", "-use_wallclock_as_timestamps", "1"],
                   ["-c:v", "libx264", "-preset", "veryfast", "-crf", "26", "-pix_fmt", "yuv420p",
                    "-fps_mode", "passthrough"], "frames", "frame,epoch,bytes")
    headers = {"Authorization": auth} if auth else {}
    while not stop.is_set():
        conn = None
        try:
            conn = http.client.HTTPConnection(host, timeout=10)
            conn.request("GET", f"/config?size={size}&fps={fps}", headers=headers)
            reply = conn.getresponse()
            reply.read()
            conn.close()
            if reply.status == 401:
                stats.set("video", "camera refused the login (check secrets.h)")
                stop.wait(RETRY_S)
                continue
            conn = http.client.HTTPConnection(host, timeout=10)
            conn.request("GET", "/stream", headers=headers)
            stream = conn.getresponse()
            if stream.status != 200:
                raise OSError(f"camera answered {stream.status}")
            size_now = None
            while not stop.is_set():
                line = stream.readline()
                if not line:
                    raise OSError("stream ended")
                line = line.strip().lower()
                if line.startswith(b"content-length:"):
                    size_now = int(line.split(b":")[1])
                elif not line and size_now is not None:  # blank line: the picture follows
                    t = time.time()
                    jpeg = stream.read(size_now)
                    if len(jpeg) != size_now:
                        raise OSError("stream ended")
                    sink.roll(t)
                    assert sink.times is not None and sink.enc is not None
                    sink.enc.write(jpeg)
                    sink.times.write(f"{sink.n},{t:.3f},{size_now}\n")
                    sink.n += 1
                    if sink.n % 10 == 0:
                        sink.times.flush()
                    stats.count["video"] += 1
                    stats.set("video", "ok")
                    size_now = None
        except (OSError, ValueError, http.client.HTTPException) as e:
            why = getattr(e, "strerror", None) or str(e) or type(e).__name__
            hint = " (in tmux? macOS blocks the local network there)" if "route to host" in why.lower() else ""
            stats.set("video", f"no camera at {host}: {why}{hint}")
        finally:
            if conn:
                conn.close()
            sink.close()
        stop.wait(RETRY_S)


# ---------------------------------------------------------------- main


def dir_gb(path):
    total = 0
    for name in os.listdir(path):
        try:
            total += os.path.getsize(os.path.join(path, name))
        except OSError:
            pass
    return total / 1e9


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--no-radar", action="store_true")
    ap.add_argument("--no-audio", action="store_true")
    ap.add_argument("--no-video", action="store_true")
    ap.add_argument("--port", help="the Pico's serial port (default: the first /dev/cu.usbmodem*)")
    ap.add_argument("--mic", default=":default", help="ffmpeg avfoundation input (default: the Mac's default mic)")
    ap.add_argument("--camera", default="timercam.local", help="the camera's host name or address")
    ap.add_argument("--size", default="vga", help="camera picture size (default vga, 640x480)")
    ap.add_argument("--fps", type=int, default=10, help="camera frame-rate cap (default 10)")
    ap.add_argument("--status-every", type=float, default=5, help="seconds between status lines")
    args = ap.parse_args()

    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, lambda *_: stop.set())
    jobs = []
    if not (args.no_radar and args.no_audio):  # the Pico carries the radar and the button
        jobs.append(threading.Thread(target=record_pico, args=(args.port, not args.no_radar), name="radar"))
    if not args.no_audio:
        jobs.append(threading.Thread(target=record_audio, args=(args.mic,), name="audio"))
    if not args.no_video:
        jobs.append(threading.Thread(target=record_video, args=(args.camera, args.size, args.fps, camera_login()),
                                     name="video"))
    kinds = [j.name for j in jobs]
    try:  # keep the Mac from idle-sleeping while this runs (closing the lid still sleeps it)
        subprocess.Popen(["caffeinate", "-i", "-w", str(os.getpid())])
    except OSError:
        pass
    Index.add("start", sources=kinds)
    print(f"recording {', '.join(kinds)} to {REC_DIR}/  (Ctrl-C stops)", flush=True)
    for j in jobs:
        j.start()

    last = dict(stats.count)
    last_t = time.time()
    while not stop.wait(args.status_every):
        now = time.time()
        free = shutil.disk_usage(REC_DIR).free / 1e9
        dt = now - last_t
        bits = []
        for k in kinds:
            rate = (stats.count[k] - last[k]) / dt
            unit = {"radar": "frames/s", "video": "fps"}.get(k)
            bits.append(f"{k} {rate:.1f} {unit}" if unit and stats.state[k] == "ok" and rate > 0
                        else f"{k}: {stats.state[k]}")
        last, last_t = dict(stats.count), now
        print(f"{time.strftime('%H:%M:%S')}  " + " | ".join(bits) +
              f" | today {dir_gb(day_dir(now)):.2f} GB, {free:.0f} GB free", flush=True)
        if free < MIN_FREE_GB:
            print(f"stopping: less than {MIN_FREE_GB:.0f} GB of disk left", flush=True)
            Index.add("disk-full", free_gb=round(free, 2))
            stop.set()
    for j in jobs:
        j.join(timeout=40)
    Index.add("stop")
    print("stopped", flush=True)


if __name__ == "__main__":
    main()
