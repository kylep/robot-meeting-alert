import os
import sys
import tempfile
import time
import unittest

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from faces import Faces, clean_name  # noqa: E402


def unit(v):
    v = np.asarray(v, dtype=np.float32)
    return v / np.linalg.norm(v)


class FacesTest(unittest.TestCase):
    def setUp(self):
        self.f = Faces("models", tempfile.mkdtemp(), lambda *a: None)

    def face(self, e, det=0.9, px=120):
        return {"id": self.f.identify(e)[0], "similarity": self.f.identify(e)[1], "detect": det,
                "size_px": px, "embedding": e, "box": [0.1, 0.1, 0.2, 0.2]}

    def test_new_faces_get_lasting_ids(self):
        a, b = unit(np.eye(512)[0]), unit(np.eye(512)[1])
        fa = self.face(a)
        self.f.remember(fa)
        self.assertEqual(fa["id"], "p1")
        self.assertEqual(self.face(a)["id"], "p1")  # seen again: same id
        fb = self.face(b)
        self.f.remember(fb)
        self.assertEqual(fb["id"], "p2")
        self.assertEqual(self.f.label("p2"), "Person 2")

    def test_unclear_face_gets_no_id(self):
        f = self.face(unit(np.eye(512)[3]), det=0.5)
        self.f.remember(f)
        self.assertEqual(f["id"], "?")
        self.assertEqual(self.f.people, {})

    def test_naming_renames_past_sightings(self):
        a = unit(np.eye(512)[0])
        f = self.face(a)
        self.f.remember(f)
        t = time.time()
        f["name"] = self.f.label(f["id"])
        self.f._write(t, f)
        self.assertIn("Person 1", self.f.sightings(t - 1, t + 1))
        self.f.name_id("p1", "kyle")
        self.assertEqual(list(self.f.sightings(t - 1, t + 1)), ["Kyle"])
        self.assertEqual(self.f.forget_name("Kyle"), 1)
        self.assertEqual(self.f.label("p1"), "Person 1")

    def test_clean_name(self):
        self.assertEqual(clean_name(" kyle! "), "Kyle")
        with self.assertRaises(ValueError):
            clean_name("!!")


if __name__ == "__main__":
    unittest.main()
