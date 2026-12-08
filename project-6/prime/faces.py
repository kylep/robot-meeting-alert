"""Who's in front of the camera, on the laptop only.

SCRFD (det_10g) finds faces and their 5 landmarks, each face is aligned to 112x112, and
ArcFace (w600k_r50) turns it into a 512-number fingerprint. A face is a known person when
its fingerprint is close enough (cosine similarity) to one saved for that person. The same
picture always gives the same answer. Models: InsightFace buffalo_l, non-commercial use.

Saved under <history>/faces/ (git ignores recordings/):

    people/<id>.npy             fingerprints of one face, one row each (id p1, p2, ...)
    names.json                  {"p1": "Kyle", ...}: ids that have been given a name
    sightings/YYYY-MM-DD.csv    epoch,id,similarity,x,y,w,h  (box as fractions of the frame;
                                id '?' = a face too small or blurry to tell). At most one row
                                per id per second.

Every clear face gets a lasting id: a known one, or a new one ("Person 3") the first time
it's seen. Naming an id later (names.json) names all its past sightings too, because the
log keeps ids and names are looked up when read.
"""
import csv
import json
import os
import re
import threading
import time

import cv2
import numpy as np
import onnxruntime as ort

MATCH = 0.40     # similarity at or above this: the same face
CLEAR_DET, CLEAR_PX = 0.7, 60  # a face this sure and this wide (px) may start a new id
KEEP_PER_ID = 60
DET_SIZE = 640
DET_THRESH = 0.5
ARCFACE_DST = np.array([[38.2946, 51.6963], [73.5318, 51.5014], [56.0252, 71.7366],
                        [41.5493, 92.3655], [70.7299, 92.2041]], dtype=np.float32)


def _session(path):
    return ort.InferenceSession(path, providers=["CoreMLExecutionProvider", "CPUExecutionProvider"])


def _nms(dets, thresh=0.4):
    x1, y1, x2, y2, s = dets.T
    areas = (x2 - x1 + 1) * (y2 - y1 + 1)
    order = s.argsort()[::-1]
    keep = []
    while order.size:
        i = order[0]
        keep.append(i)
        xx1 = np.maximum(x1[i], x1[order[1:]])
        yy1 = np.maximum(y1[i], y1[order[1:]])
        xx2 = np.minimum(x2[i], x2[order[1:]])
        yy2 = np.minimum(y2[i], y2[order[1:]])
        inter = np.maximum(0, xx2 - xx1 + 1) * np.maximum(0, yy2 - yy1 + 1)
        order = order[np.where(inter / (areas[i] + areas[order[1:]] - inter) <= thresh)[0] + 1]
    return keep


class Faces:
    def __init__(self, model_dir, store_dir, log):
        self.model_dir, self.dir, self.log = model_dir, store_dir, log
        self.people = {}  # id -> (N, 512) unit vectors
        self.names = {}   # id -> name
        self.current = (0.0, [])  # (frame ts, [face dicts])
        self.ready = False
        self.lock = threading.Lock()
        self._last_row = {}
        self._sight_f, self._sight_day = None, ""
        os.makedirs(os.path.join(store_dir, "people"), exist_ok=True)
        os.makedirs(os.path.join(store_dir, "sightings"), exist_ok=True)

    def load(self):
        t = time.time()
        self.det = _session(os.path.join(self.model_dir, "det_10g.onnx"))
        self.rec = _session(os.path.join(self.model_dir, "w600k_r50.onnx"))
        self.det_in = self.det.get_inputs()[0].name
        self.rec_in = self.rec.get_inputs()[0].name
        pdir = os.path.join(self.dir, "people")
        for f in sorted(os.listdir(pdir)):
            if f.endswith(".npy"):
                self.people[f[:-4]] = np.load(os.path.join(pdir, f))
        try:
            with open(os.path.join(self.dir, "names.json")) as f:
                self.names = json.load(f)
        except (OSError, ValueError):
            self.names = {}
        self.ready = True
        named = sorted(set(self.names.values()))
        self.log(f"face recognition ready ({len(self.people)} faces known, named: {', '.join(named) or 'none'}, {time.time() - t:.1f} s)")

    def label(self, pid):
        """'Kyle', 'Person 3', or 'someone' for '?'."""
        if pid == "?":
            return "someone"
        return self.names.get(pid) or "Person " + pid.lstrip("p")

    # ------------------------------------------------------------------ the models
    def detect(self, img):
        """[(box x1,y1,x2,y2, score, 5x2 landmarks)] in image pixels."""
        h, w = img.shape[:2]
        scale = DET_SIZE / max(h, w)
        nh, nw = int(h * scale), int(w * scale)
        canvas = np.zeros((DET_SIZE, DET_SIZE, 3), dtype=np.uint8)
        canvas[:nh, :nw] = cv2.resize(img, (nw, nh))
        blob = cv2.dnn.blobFromImage(canvas, 1 / 128, (DET_SIZE, DET_SIZE), (127.5, 127.5, 127.5), swapRB=True)
        outs = self.det.run(None, {self.det_in: blob})
        boxes, kpss = [], []
        for i, stride in enumerate((8, 16, 32)):
            scores = outs[i].reshape(-1)
            bb = outs[i + 3].reshape(-1, 4) * stride
            kp = outs[i + 6].reshape(-1, 10) * stride
            n = DET_SIZE // stride
            centers = np.stack(np.mgrid[:n, :n][::-1], axis=-1).astype(np.float32).reshape(-1, 2) * stride
            centers = np.repeat(centers, 2, axis=0)  # 2 anchors per cell
            pos = np.where(scores >= DET_THRESH)[0]
            c = centers[pos]
            b = np.stack([c[:, 0] - bb[pos, 0], c[:, 1] - bb[pos, 1], c[:, 0] + bb[pos, 2], c[:, 1] + bb[pos, 3], scores[pos]], axis=1)
            k = (np.repeat(c, 5, axis=0).reshape(-1, 5, 2) + kp[pos].reshape(-1, 5, 2))
            boxes.append(b)
            kpss.append(k)
        dets = np.concatenate(boxes)
        kpss = np.concatenate(kpss)
        if not len(dets):
            return []
        keep = _nms(dets)
        return [(dets[i, :4] / scale, float(dets[i, 4]), kpss[i] / scale) for i in keep]

    def embed(self, img, kps):
        m, _ = cv2.estimateAffinePartial2D(kps.astype(np.float32), ARCFACE_DST, method=cv2.LMEDS)
        face = cv2.warpAffine(img, m, (112, 112), borderValue=0)
        blob = cv2.dnn.blobFromImage(face, 1 / 127.5, (112, 112), (127.5, 127.5, 127.5), swapRB=True)
        e = self.rec.run(None, {self.rec_in: blob})[0][0]
        return e / np.linalg.norm(e)

    def identify(self, e):
        """(id, similarity) of the closest saved face, or ("?", best) if none is close enough."""
        best, sim = "?", -1.0
        for pid, embs in self.people.items():
            v = float(np.max(embs @ e))
            if v > sim:
                best, sim = pid, v
        return (best, sim) if sim >= MATCH else ("?", sim)

    def _new_id(self):
        n = 1 + max([int(p[1:]) for p in self.people if p[1:].isdigit()] + [0])
        return f"p{n}"

    def _save(self, pid):
        np.save(os.path.join(self.dir, "people", pid + ".npy"), self.people[pid])

    def remember(self, f):
        """Give a face a lasting id: its match, else a new id if the face is clear.
        A match that isn't near-identical adds to that id's fingerprints (new angles)."""
        clear = f["detect"] >= CLEAR_DET and f["size_px"] >= CLEAR_PX
        e = f["embedding"]
        if f["id"] == "?":
            if not clear:
                return
            pid = self._new_id()
            self.people[pid] = e[None, :]
            f["id"] = pid
            self._save(pid)
            self.log(f"new face: {self.label(pid)}")
        elif clear and f["similarity"] < 0.75:
            embs = self.people[f["id"]]
            self.people[f["id"]] = np.concatenate([embs, e[None, :]])[-KEEP_PER_ID:]
            self._save(f["id"])

    def faces_in(self, jpeg):
        """[{id, similarity, detect, box (fractions), size_px, embedding}] for one JPEG."""
        img = cv2.imdecode(np.frombuffer(jpeg, np.uint8), cv2.IMREAD_COLOR)
        if img is None:
            return []
        h, w = img.shape[:2]
        out = []
        for box, score, kps in self.detect(img):
            e = self.embed(img, kps)
            pid, sim = self.identify(e)
            x1, y1, x2, y2 = (float(v) for v in box)  # plain floats: they go out as JSON
            out.append({"id": pid, "similarity": round(sim, 3), "detect": round(score, 2),
                        "box": [round(x1 / w, 3), round(y1 / h, 3), round((x2 - x1) / w, 3), round((y2 - y1) / h, 3)],
                        "size_px": int(x2 - x1), "embedding": e})
        return out

    # ------------------------------------------------------------------ live use
    def process(self, ts, jpeg, write=True):
        faces = self.faces_in(jpeg)
        with self.lock:
            for f in faces:
                self.remember(f)
        for f in faces:
            f["name"] = self.label(f["id"])
        self.current = (ts, faces)
        if write:
            for f in faces:
                if ts - self._last_row.get(f["id"], 0) >= 1.0:
                    self._last_row[f["id"]] = ts
                    self._write(ts, f)
        return faces

    def _write(self, ts, f):
        day = time.strftime("%Y-%m-%d", time.localtime(ts))
        with self.lock:
            if day != self._sight_day:
                if self._sight_f:
                    self._sight_f.close()
                self._sight_f = open(os.path.join(self.dir, "sightings", day + ".csv"), "a")
                self._sight_day = day
            x, y, w, h = f["box"]
            self._sight_f.write(f"{ts:.3f},{f['id']},{f['similarity']},{x},{y},{w},{h}\n")
            self._sight_f.flush()

    def name_id(self, pid, name):
        """Name a face id. If that name already has other ids, they all stay that person."""
        name = clean_name(name)
        if pid not in self.people:
            raise ValueError(f"no face {pid}")
        with self.lock:
            self.names[pid] = name
            self._save_names()
        return name

    def forget_name(self, name):
        """Un-name a person: their ids go back to 'Person N'. Returns how many ids."""
        ids = [p for p, n in self.names.items() if n.lower() == str(name).strip().lower()]
        with self.lock:
            for p in ids:
                del self.names[p]
            self._save_names()
        return len(ids)

    def _save_names(self):
        tmp = os.path.join(self.dir, "names.json.tmp")
        with open(tmp, "w") as f:
            json.dump(self.names, f, indent=1, sort_keys=True)
        os.replace(tmp, os.path.join(self.dir, "names.json"))

    def sightings(self, t0, t1, gap=15.0):
        """{label: [(first, last, best similarity)]}: visits, split by gaps longer than gap s.
        Labels are looked up now, so ids named since then show their name."""
        rows = []
        days = sorted({time.strftime("%Y-%m-%d", time.localtime(t)) for t in (t0, t1)} |
                      {time.strftime("%Y-%m-%d", time.localtime(t)) for t in np.arange(t0, t1, 86400)})
        for d in days:
            p = os.path.join(self.dir, "sightings", d + ".csv")
            if os.path.exists(p):
                with open(p) as f:
                    for r in csv.reader(f):
                        ts = float(r[0])
                        if t0 <= ts <= t1:
                            rows.append((ts, self.label(r[1]), float(r[2])))
        out = {}
        for ts, name, sim in sorted(rows):
            visits = out.setdefault(name, [])
            if visits and ts - visits[-1][1] <= gap:
                a, _, s = visits[-1]
                visits[-1] = (a, ts, max(s, sim))
            else:
                visits.append((ts, ts, sim))
        return out


def clean_name(name):
    name = re.sub(r"[^A-Za-z0-9 _-]", "", str(name)).strip()
    if not name:
        raise ValueError("a name needs letters or numbers")
    return name[:40].capitalize() if name.islower() else name[:40]
