"""Raw LD2450 frames -> people. A port of project-4/shared/rma4/tracker.cpp, so the laptop
counts people the same way the buddy's screen does. Keep the two in step."""
import math

CONFIRM = 10      # frames in a row before a target counts (~0.8 s)
MISS = 3          # frames a counted target may drop out
MERGE_MM = 500    # two targets closer than this are one person
ECHO_GAP_MM = 600  # a target this much farther than another...
ECHO_ANGLE = 0.21  # ...within ~12 degrees of it is its echo
FROZEN = 10       # identical x,y this many frames in a row = a ghost


class Tracker:
    def __init__(self, max_mm=2000):
        self.max_mm = max_mm
        self.run = [0] * 3
        self.missed = [0] * 3
        self.age = [0] * 3
        self.same = [0] * 3
        self.last = [None] * 3
        self.sx = [0.0] * 3
        self.sy = [0.0] * 3
        self.held: list = [None] * 3

    def update(self, raw):
        """raw: 3 slots, each None or (x_mm, y_mm, speed_cms). Returns the same shape."""
        out: list = [None] * 3
        for i in range(3):
            t = raw[i]
            if t is not None and self.last[i] == t[:2]:
                self.same[i] = min(self.same[i] + 1, FROZEN)
            else:
                self.same[i] = 0
            self.last[i] = t[:2] if t is not None else None
            if t is not None and math.hypot(t[0], t[1]) <= self.max_mm and self.same[i] < FROZEN:
                self.run[i] = min(self.run[i] + 1, CONFIRM)
                self.missed[i] = 0
                self.held[i] = t
            elif self.missed[i] <= MISS:
                self.missed[i] += 1
                if self.missed[i] > MISS:
                    self.run[i] = 0
            if self.run[i] >= CONFIRM and self.missed[i] <= MISS:
                h = self.held[i]
                if self.age[i] == 0:
                    self.sx[i], self.sy[i] = float(h[0]), float(h[1])
                self.sx[i] += (h[0] - self.sx[i]) * 0.4
                self.sy[i] += (h[1] - self.sy[i]) * 0.4
                self.age[i] += 1
                out[i] = (round(self.sx[i]), round(self.sy[i]), h[2])
            else:
                self.age[i] = 0
        for i in range(3):
            for j in range(i + 1, 3):
                if out[i] and out[j] and math.hypot(out[i][0] - out[j][0], out[i][1] - out[j][1]) < MERGE_MM:
                    out[i if self.age[j] > self.age[i] else j] = None
        for i in range(3):
            for j in range(3):
                if i == j or not out[i] or not out[j]:
                    continue
                ri, rj = math.hypot(*out[i][:2]), math.hypot(*out[j][:2])
                da = abs(math.atan2(out[j][0], out[j][1]) - math.atan2(out[i][0], out[i][1]))
                if rj > ri + ECHO_GAP_MM and da < ECHO_ANGLE:
                    out[j] = None
        return out


def describe(person):
    """One person as the robot sees them: x > 0 is the robot's right."""
    x, y, v = person
    d = math.hypot(x, y) / 1000
    ang = math.degrees(math.atan2(x, y))
    side = "straight ahead" if abs(ang) < 10 else f"{abs(ang):.0f} degrees to my {'right' if ang > 0 else 'left'}"
    move = "still" if abs(v) < 10 else "moving"
    return {"distance_m": round(d, 2), "angle_deg": round(ang), "where": side, "moving": move,
            "x_mm": x, "y_mm": y, "speed_cms": v}
