"""Saved history of the radar and the camera, with a size cap.

Layout under the root folder (git ignores recordings/):

    radar/YYYY-MM-DD.csv            epoch,x1,y1,v1,x2,y2,v2,x3,y3,v3   (blank = empty slot)
    camera/YYYY-MM-DD/HHMM.jpgs     the JPEG frames of that minute, back to back
    camera/YYYY-MM-DD/HHMM.idx      one line per frame: epoch offset length

Older history keeps less detail. compact() thins it out by age:

    camera  under 1 hour: every frame | under 1 day: 1 a second | under 7 days: 1 per 10 s
            older: 1 a minute
    radar   under 1 day: every reading | older: 1 a second

and then, if the total is still over the cap, deletes the oldest files until it fits.
Times are this laptop's clock; folder and file names use local time.
"""
import os
import shutil
import threading
import time
from typing import Any

CAMERA_TIERS = [(3600, 0), (86400, 1), (7 * 86400, 10), (float("inf"), 60)]  # (age under, step s)
RADAR_FULL_S = 86400
RADAR_STEP = 1


def _thin(times, step):
    """Indexes to keep so that at most one entry falls in each step-second slot."""
    if step <= 0:
        return list(range(len(times)))
    keep, last = [], None
    for i, t in enumerate(times):
        slot = int(t // step)
        if slot != last:
            keep.append(i)
            last = slot
    return keep


def _step_of(path):
    """The step a file was last thinned to (its first line says '# step N'), else 0."""
    try:
        with open(path) as f:
            first = f.readline()
    except OSError:
        return 0
    return int(first.split()[2]) if first.startswith("# step ") else 0


class History:
    def __init__(self, root, cap_bytes):
        self.root = root
        self.cap = cap_bytes
        self.lock = threading.Lock()
        os.makedirs(os.path.join(root, "radar"), exist_ok=True)
        os.makedirs(os.path.join(root, "camera"), exist_ok=True)
        self._radar_f: Any = None
        self._radar_day = ""
        self._cam_key = ""
        self._cam_jpgs: Any = None
        self._cam_idx: Any = None

    # ------------------------------------------------------------------ writing
    def add_radar(self, ts, raw):
        day = time.strftime("%Y-%m-%d", time.localtime(ts))
        row = f"{ts:.3f}," + ",".join(",".join(map(str, t)) if t else ",," for t in raw)
        with self.lock:
            if day != self._radar_day:
                if self._radar_f:
                    self._radar_f.close()
                self._radar_f = open(os.path.join(self.root, "radar", day + ".csv"), "a")
                self._radar_day = day
            self._radar_f.write(row + "\n")

    def add_frame(self, ts, jpeg):
        lt = time.localtime(ts)
        key = time.strftime("%Y-%m-%d/%H%M", lt)
        with self.lock:
            if key != self._cam_key:
                self._close_cam()
                d = os.path.join(self.root, "camera", key.split("/")[0])
                os.makedirs(d, exist_ok=True)
                base = os.path.join(self.root, "camera", key)
                self._cam_jpgs, self._cam_idx = open(base + ".jpgs", "ab"), open(base + ".idx", "a")
                self._cam_key = key
            off = self._cam_jpgs.tell()
            self._cam_jpgs.write(jpeg)
            self._cam_idx.write(f"{ts:.3f} {off} {len(jpeg)}\n")

    def flush(self):
        with self.lock:
            for f in (self._radar_f, self._cam_jpgs, self._cam_idx):
                if f:
                    f.flush()

    def _close_cam(self):
        for f in (self._cam_jpgs, self._cam_idx):
            if f:
                f.close()
        self._cam_key, self._cam_jpgs, self._cam_idx = "", None, None

    def close(self):
        with self.lock:
            self._close_cam()
            if self._radar_f:
                self._radar_f.close()
                self._radar_f, self._radar_day = None, ""

    # ------------------------------------------------------------------ reading
    def radar_window(self, t0, t1):
        """[(ts, raw)] with t0 <= ts <= t1, oldest first."""
        self.flush()
        out = []
        day = time.strftime("%Y-%m-%d", time.localtime(t0))
        last = time.strftime("%Y-%m-%d", time.localtime(t1))
        days = {day, last}
        for d in sorted(days):
            p = os.path.join(self.root, "radar", d + ".csv")
            if not os.path.exists(p):
                continue
            with open(p) as f:
                for line in f:
                    if line.startswith("#"):
                        continue
                    parts = line.rstrip("\n").split(",")
                    ts = float(parts[0])
                    if t0 <= ts <= t1:
                        raw = []
                        for k in range(3):
                            v = parts[1 + 3 * k:4 + 3 * k]
                            raw.append(tuple(map(int, v)) if len(v) == 3 and v[0] != "" else None)
                        out.append((ts, raw))
        return out

    def _read_idx(self, base):
        try:
            with open(base + ".idx") as f:
                rows = [l.split() for l in f if not l.startswith("#")]
        except OSError:
            return []
        return [(float(a), int(b), int(c)) for a, b, c in rows]

    def frame_at(self, ts, search_min=15):
        """(frame_ts, jpeg) for the saved frame nearest ts, looking up to search_min
        minutes either side, or None."""
        self.flush()
        best = None
        for dm in sorted(range(-search_min, search_min + 1), key=abs):
            t = ts + dm * 60
            base = os.path.join(self.root, "camera", time.strftime("%Y-%m-%d/%H%M", time.localtime(t)))
            for fts, off, n in self._read_idx(base):
                if best is None or abs(fts - ts) < abs(best[0] - ts):
                    best = (fts, base, off, n)
            if best and abs(best[0] - ts) < abs(dm) * 60 - 60:
                break  # nothing in farther minutes can be closer
        if not best:
            return None
        with open(best[1] + ".jpgs", "rb") as f:
            f.seek(best[2])
            return best[0], f.read(best[3])

    # ------------------------------------------------------------------ upkeep
    def usage(self):
        total = 0
        for dp, _, fs in os.walk(self.root):
            for f in fs:
                try:
                    total += os.path.getsize(os.path.join(dp, f))
                except OSError:
                    pass
        return total

    def compact(self, now=None):
        """Thin old history, then delete the oldest files while over the cap."""
        now = time.time() if now is None else now
        self.flush()
        cam = os.path.join(self.root, "camera")
        for day in sorted(os.listdir(cam)):
            dd = os.path.join(cam, day)
            if not os.path.isdir(dd):
                continue
            for name in sorted(os.listdir(dd)):
                if not name.endswith(".idx"):
                    continue
                base = os.path.join(dd, name[:-4])
                rows = self._read_idx(base)
                if not rows:
                    continue
                age = now - rows[-1][0]
                step = next(s for limit, s in CAMERA_TIERS if age < limit)
                if step <= _step_of(base + ".idx"):
                    continue
                with self.lock:
                    if base.endswith(self._cam_key) and self._cam_key:
                        continue  # still being written
                    self._rewrite_frames(base, rows, _thin([r[0] for r in rows], step), step)
        rad = os.path.join(self.root, "radar")
        for name in sorted(os.listdir(rad)):
            p = os.path.join(rad, name)
            if not name.endswith(".csv") or _step_of(p) >= RADAR_STEP:
                continue
            day_end = time.mktime(time.strptime(name[:-4], "%Y-%m-%d")) + 86400
            if now - day_end < RADAR_FULL_S:
                continue
            with open(p) as f:
                lines = [l for l in f if not l.startswith("#")]
            keep = _thin([float(l.split(",", 1)[0]) for l in lines], RADAR_STEP)
            tmp = p + ".tmp"
            with open(tmp, "w") as f:
                f.write(f"# step {RADAR_STEP}\n")
                f.writelines(lines[i] for i in keep)
            os.replace(tmp, p)
        self._enforce_cap()

    def _rewrite_frames(self, base, rows, keep, step):
        tmp_j, tmp_i = base + ".jpgs.tmp", base + ".idx.tmp"
        with open(base + ".jpgs", "rb") as src, open(tmp_j, "wb") as dj, open(tmp_i, "w") as di:
            di.write(f"# step {step}\n")
            for i in keep:
                ts, off, n = rows[i]
                src.seek(off)
                di.write(f"{ts:.3f} {dj.tell()} {n}\n")
                dj.write(src.read(n))
        os.replace(tmp_j, base + ".jpgs")
        os.replace(tmp_i, base + ".idx")

    def _enforce_cap(self):
        if self.usage() <= self.cap:
            return
        # Oldest first: camera minutes and radar days, by the time their names stand for.
        items = []
        cam = os.path.join(self.root, "camera")
        for day in os.listdir(cam):
            dd = os.path.join(cam, day)
            if os.path.isdir(dd):
                for name in os.listdir(dd):
                    if name.endswith(".jpgs"):
                        items.append((f"{day} {name[:4]}", "cam", os.path.join(dd, name[:-5])))
        for name in os.listdir(os.path.join(self.root, "radar")):
            if name.endswith(".csv"):
                items.append((f"{name[:-4]} 2400", "radar", os.path.join(self.root, "radar", name)))
        items.sort()
        size = self.usage()
        for _, kind, path in items:
            if size <= self.cap:
                break
            with self.lock:
                if kind == "cam":
                    if self._cam_key and path.endswith(self._cam_key):
                        continue
                    for ext in (".jpgs", ".idx"):
                        try:
                            size -= os.path.getsize(path + ext)
                            os.remove(path + ext)
                        except OSError:
                            pass
                    d = os.path.dirname(path)
                    if not os.listdir(d):
                        shutil.rmtree(d, ignore_errors=True)
                else:
                    if self._radar_f and path.endswith(self._radar_day + ".csv"):
                        continue
                    size -= os.path.getsize(path)
                    os.remove(path)
