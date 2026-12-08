import os
import sys
import tempfile
import time
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from history import History, _thin  # noqa: E402
from tracker import Tracker  # noqa: E402


def jpeg(n):
    return b"\xff\xd8" + bytes([n % 256]) * 100 + b"\xff\xd9"


class HistoryTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def test_thin(self):
        self.assertEqual(_thin([0.0, 0.1, 0.9, 1.0, 1.5, 2.2], 1), [0, 3, 5])
        self.assertEqual(_thin([0.0, 0.1], 0), [0, 1])

    def test_radar_round_trip(self):
        h = History(self.dir, 10**9)
        t = time.time()
        h.add_radar(t, [(1, 2, 3), None, (-4, 5, 0)])
        got = h.radar_window(t - 1, t + 1)
        self.assertEqual(got[0][1], [(1, 2, 3), None, (-4, 5, 0)])

    def test_frame_at_nearest(self):
        h = History(self.dir, 10**9)
        t = time.time() - 30
        for i in range(10):
            h.add_frame(t + i, jpeg(i))
        ts, data = h.frame_at(t + 4.2)
        self.assertAlmostEqual(ts, t + 4, places=2)
        self.assertEqual(data, jpeg(4))

    def test_compact_thins_by_age(self):
        h = History(self.dir, 10**9)
        old = float(int(time.time()) - 2 * 3600)  # 2 hours ago, on a whole second: 1 frame a second
        for i in range(50):
            h.add_frame(old + i * 0.1, jpeg(i))
        h.close()
        h.compact()
        ts, data = h.frame_at(old + 0.25)
        self.assertEqual(data, jpeg(0))  # 0.1..0.9 thinned away; 0.0 kept
        base = os.path.join(self.dir, "camera", time.strftime("%Y-%m-%d/%H%M", time.localtime(old)))
        n = sum(1 for l in open(base + ".idx") if not l.startswith("#"))
        self.assertLessEqual(n, 6)
        # running again changes nothing
        size = os.path.getsize(base + ".jpgs")
        h.compact()
        self.assertEqual(os.path.getsize(base + ".jpgs"), size)

    def test_cap_drops_oldest(self):
        h = History(self.dir, 3000)
        now = time.time()
        for m in range(5):  # 5 minutes, 4 frames each (~400 B per minute file)
            for i in range(4):
                h.add_frame(now - (10 - m) * 60 + i, b"\xff\xd8" + b"x" * 200 + b"\xff\xd9")
        h.close()
        h.compact(now)
        self.assertLessEqual(h.usage(), 3000)
        self.assertIsNotNone(h.frame_at(now - 6 * 60, search_min=1))  # newest kept
        self.assertIsNone(h.frame_at(now - 10 * 60, search_min=0))   # oldest gone


class TrackerTest(unittest.TestCase):
    def test_frozen_ghost_dropped(self):
        tr = Tracker()
        for i in range(15):
            out = tr.update([(100 + i % 2, 1000, 0), None, None])
        self.assertIsNotNone(out[0])
        for _ in range(20):
            out = tr.update([(100, 1000, 0), None, None])
        self.assertIsNone(out[0])

    def test_confirm(self):
        tr = Tracker()
        outs = [tr.update([(i % 2, 1000, 0), None, None])[0] for i in range(10)]
        self.assertIsNone(outs[8])
        self.assertIsNotNone(outs[9])


if __name__ == "__main__":
    unittest.main()
