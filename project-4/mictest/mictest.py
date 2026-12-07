#!/usr/bin/env python3
"""Laptop side of the push-to-talk mic test (standard library only).

Shows the status (waiting / recording / transferring / playing) and the radar's
view, receives each 5 s recording from the Pico, saves it as a WAV and plays it.

    python3 mictest/mictest.py [--port /dev/cu.usbmodemXXXX]

Ctrl-C quits. Recordings land in build/mictest/recordings/.
"""
import argparse
import array
import glob
import math
import os
import select
import subprocess
import sys
import termios
import time
import tty
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
REC_DIR = os.path.join(HERE, "..", "build", "mictest", "recordings")
RECORD_S = 5.0
TRIM_S = 0.15  # the start beep and the filter settling

# Radar view: 6 m wide, 6 m deep, radar at the bottom middle.
GRID_W, GRID_H = 31, 15
X_MM, Y_MM = 3000, 6000

COLOURS = {"WAITING": "44", "RECORDING": "41", "TRANSFERRING": "45", "PLAYING": "42", "NO PICO": "100"}


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    return ports[0] if ports else None


def open_port(path):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    tty.setraw(fd)
    attrs = termios.tcgetattr(fd)
    attrs[2] |= termios.CLOCAL | termios.CREAD
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def clean(samples, rate):
    """Trim the start, remove the DC offset, and scale so quiet speech is audible."""
    s = samples[int(TRIM_S * rate):]
    if not s:
        return s, 1.0
    out, prev_x, prev_y = [], float(s[0]), 0.0
    for v in s:  # one-pole high-pass, ~20 Hz: removes the mic's steady offset
        y = 0.992 * (prev_y + v - prev_x)
        prev_x, prev_y = v, y
        out.append(y)
    peak = max(abs(v) for v in out) or 1.0
    gain = min(0.9 * 32767 / peak, 40.0)
    return array.array("h", (max(-32768, min(32767, int(v * gain))) for v in out)), gain


def save_wav(samples, rate):
    os.makedirs(REC_DIR, exist_ok=True)
    path = os.path.join(REC_DIR, time.strftime("rec-%Y%m%d-%H%M%S.wav"))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples.tobytes())
    return path


DB_LO, DB_HI = -80.0, -10.0  # the meter's range in dB of 16-bit full scale
SPARK = " ▁▂▃▄▅▆▇█"


def db(rms):
    return 20 * math.log10(max(rms, 1) / 32768)


def meter_lines(level, history, now):
    if not level or now - level[3] > 1:
        return ["  Mic: no level data yet"]
    rms, peak, ones, _ = level
    d = db(rms)
    width = 50
    fill = int(round((min(max(d, DB_LO), DB_HI) - DB_LO) / (DB_HI - DB_LO) * width))
    colour = "32" if d < -35 else "33" if d < -20 else "31"
    bar = f"\x1b[{colour}m" + "█" * fill + "\x1b[0m" + "·" * (width - fill)
    if ones < 50 or ones > 950:
        health = f"\x1b[31mDATA STUCK ({ones / 10:.0f}% ones): mic not answering\x1b[0m"
    else:
        health = f"data ok ({ones / 10:.0f}% ones)"
    spark = "".join(SPARK[int((min(max(h, DB_LO), DB_HI) - DB_LO) / (DB_HI - DB_LO) * (len(SPARK) - 1))] for h in history)
    return [
        f"  Mic  {bar}  {d:6.1f} dB",
        f"       last 3 s: {spark}",
        f"       rms {rms:5d}   peak {peak:5d}   {health}",
    ]


def radar_grid(targets):
    grid = [["·"] * GRID_W for _ in range(GRID_H)]
    for i, t in enumerate(targets):
        if not t:
            continue
        x, y, _ = t
        col = round((x + X_MM) / (2 * X_MM) * (GRID_W - 1))
        row = GRID_H - 1 - round(y / Y_MM * (GRID_H - 1))
        if 0 <= col < GRID_W and 0 <= row < GRID_H:
            grid[row][col] = str(i + 1)
    lines = []
    for r, row in enumerate(grid):
        metres = (GRID_H - 1 - r) * Y_MM / (GRID_H - 1) / 1000
        lines.append(f"  {metres:4.1f} m │ " + " ".join(row))
    lines.append("         └" + "─" * (GRID_W * 2))
    lines.append(f"          -{X_MM // 1000} m" + " " * (GRID_W - 4) + "radar" + " " * (GRID_W - 6) + f"+{X_MM // 1000} m")
    return lines


def parse_radar(line):
    targets = []
    for part in line.split()[1:4]:
        if part == "-":
            targets.append(None)
        else:
            try:
                x, y, v = (int(n) for n in part.split(","))
                targets.append((x, y, v))
            except ValueError:
                targets.append(None)
    return targets


class App:
    def __init__(self, port_arg):
        self.port_arg = port_arg
        self.fd = None
        self.port = None
        self.buf = bytearray()
        self.need = 0  # bytes of sample data still expected
        self.rate = 0
        self.status = "NO PICO"
        self.rec_at = 0.0
        self.player = None
        self.targets = [None, None, None]
        self.radar_at = 0.0
        self.log = []
        self.last_draw = 0.0
        self.wiring = ""
        self.level = None  # (rms, peak, ones_permille, time)
        self.history = []  # recent dB values for the scrolling graph

    def note(self, msg):
        self.log = (self.log + [time.strftime("%H:%M:%S ") + msg])[-4:]

    def connect(self):
        path = self.port_arg or find_port()
        if not path:
            return
        try:
            self.fd = open_port(path)
            self.port = path
            self.buf.clear()
            self.need = 0
            self.status = "WAITING"
            self.note(f"connected to {path}")
        except OSError as e:
            self.note(f"can't open {path}: {e}")
            self.fd = None

    def drop(self, why):
        if self.fd is not None:
            os.close(self.fd)
        self.fd = None
        self.status = "NO PICO"
        self.note(why)

    def handle_line(self, line):
        if line.startswith("READY"):
            self.wiring = line[5:].strip()
            if self.status in ("NO PICO", "WAITING"):
                self.status = "WAITING"
        elif line == "REC":
            self.status = "RECORDING"
            self.rec_at = time.time()
            self.note("button pressed: recording")
        elif line == "DONE":
            self.status = "TRANSFERRING"
        elif line.startswith("DATA "):
            _, rate, n = line.split()
            self.rate, self.need = int(rate), int(n) * 2
            self.status = "TRANSFERRING"
        elif line.startswith("LEVEL "):
            try:
                rms, peak, ones = (int(v) for v in line.split()[1:4])
            except ValueError:
                return
            self.level = (rms, peak, ones, time.time())
            self.history = (self.history + [db(rms)])[-60:]
        elif line.startswith("RADAR"):
            self.targets = parse_radar(line)
            self.radar_at = time.time()
        elif line.startswith("ERR"):
            self.note("pico: " + line[4:])

    def got_recording(self, raw):
        samples = array.array("h")
        samples.frombytes(bytes(raw))
        if sys.byteorder != "little":
            samples.byteswap()
        cleaned, gain = clean(samples, self.rate)
        path = save_wav(cleaned, self.rate)
        self.note(f"got {len(samples) / self.rate:.1f} s, boosted x{gain:.1f}, saved {os.path.basename(path)}")
        self.status = "PLAYING"
        self.player = subprocess.Popen(["afplay", path])

    def pump(self):
        fd = self.fd
        if fd is None:
            return
        try:
            r, _, _ = select.select([fd], [], [], 0.05)
            if r:
                chunk = os.read(fd, 65536)
                if not chunk:
                    return self.drop("Pico unplugged")
                self.buf += chunk
        except OSError:
            return self.drop("Pico unplugged")
        while True:
            if self.need:
                if len(self.buf) < self.need:
                    return
                raw, self.buf = self.buf[: self.need], self.buf[self.need :]
                self.need = 0
                self.got_recording(raw)
                continue
            nl = self.buf.find(b"\n")
            if nl < 0:
                if len(self.buf) > 4096:  # junk with no line end: start fresh
                    self.buf.clear()
                return
            line = self.buf[:nl].decode("ascii", "replace").strip()
            del self.buf[: nl + 1]
            if line:
                self.handle_line(line)

    def draw(self):
        now = time.time()
        if now - self.last_draw < 0.1:
            return
        self.last_draw = now
        label = self.status
        if self.status == "RECORDING":
            label += f"  {max(0.0, RECORD_S - (now - self.rec_at)):.1f} s"
        if self.status == "WAITING":
            label += "  (press the button)"
        out = ["\x1b[H\x1b[2J", f"\x1b[1;97;{COLOURS[self.status]}m   {label:<40}\x1b[0m", ""]
        out.append(f"  port: {self.port or '-'}    pico sees: {self.wiring or '-'}")
        out.append("")
        out += meter_lines(self.level, self.history, now)
        out.append("")
        fresh = now - self.radar_at < 2
        out.append("  Radar" + ("" if fresh else "  (no data yet: check its wires on GP0/GP1)"))
        out += radar_grid(self.targets if fresh else [None] * 3)
        for i, t in enumerate(self.targets if fresh else [None] * 3):
            out.append(f"  {i + 1}: " + (f"x {t[0]:+5d} mm  y {t[1]:5d} mm  speed {t[2]:+4d} cm/s" if t else "-"))
        out.append("")
        out += ["  " + line for line in self.log]
        sys.stdout.write("\n".join(out) + "\n")
        sys.stdout.flush()

    def run(self):
        sys.stdout.write("\x1b[?25l")  # hide the cursor
        try:
            while True:
                if self.fd is None:
                    self.connect()
                    if self.fd is None:
                        time.sleep(0.3)
                else:
                    self.pump()
                if self.player and self.player.poll() is not None:
                    self.player = None
                    self.status = "WAITING" if self.fd is not None else "NO PICO"
                self.draw()
        except KeyboardInterrupt:
            pass
        finally:
            sys.stdout.write("\x1b[?25h\n")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: the first /dev/cu.usbmodem*)")
    App(ap.parse_args().port).run()
