"""Ears and mouth: the laptop mic (while the button is held) -> text, and text -> af_heart
through the laptop speakers, with the buddy's mouth moving to the loudness."""
import os
import queue
import re
import tempfile
import threading
import time
import wave

import numpy as np
import sounddevice as sd

MIC_RATE = 16000
TTS_RATE = 24000
MOUTH_HZ = 20


class Ears:
    """Records the laptop mic between start() and stop(); level is 0..1 for the meter."""

    def __init__(self, stt_model, log):
        self.log = log
        self.model_name = stt_model
        self.model = None
        self.level = 0.0
        self.recording = False
        self._chunks = []
        self._stream = None

    def load(self):
        from mlx_audio.stt.utils import load_model
        t = time.time()
        self.model = load_model(self.model_name)
        self.log(f"speech recognition ready ({self.model_name.split('/')[-1]}, {time.time() - t:.1f} s)")

    def _cb(self, data, frames, t, status):
        self._chunks.append(data.copy())
        rms = float(np.sqrt(np.mean(data.astype(np.float32) ** 2)))
        self.level = min(1.0, rms * 8)

    def start(self):
        if self.recording:
            return
        self._chunks = []
        self._stream = sd.InputStream(samplerate=MIC_RATE, channels=1, dtype="float32", callback=self._cb)
        self._stream.start()
        self.recording = True

    def stop(self):
        """Stops recording; returns (text, seconds of audio, seconds to transcribe)."""
        if not self.recording:
            return "", 0.0, 0.0
        self.recording = False
        self._stream.stop()
        self._stream.close()
        self.level = 0.0
        audio = np.concatenate(self._chunks)[:, 0] if self._chunks else np.zeros(0, np.float32)
        secs = len(audio) / MIC_RATE
        if secs < 0.3 or self.model is None:
            return "", secs, 0.0
        path = os.path.join(tempfile.gettempdir(), f"prime-{os.getpid()}.wav")
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(MIC_RATE)
            w.writeframes((np.clip(audio, -1, 1) * 32767).astype(np.int16).tobytes())
        t = time.time()
        try:
            text = self.model.generate(path).text.strip()
        finally:
            os.remove(path)
        return text, secs, time.time() - t


SENTENCE_END = re.compile(r"(?<=[.!?])\s+")


class Mouth:
    """Speaks text as it streams in: whole sentences go to Kokoro as soon as they're complete,
    and play one after another. send_mouth(level 0-100) moves the face."""

    def __init__(self, model, voice, speed, send_mouth, log):
        self.model_name, self.voice, self.speed = model, voice, speed
        self.send_mouth, self.log = send_mouth, log
        self.model = None
        self.q = queue.Queue()
        self.pending = ""
        self.speaking = False
        self.last_latency = None
        self._gen = 0  # bumped by hush() so queued sentences are dropped
        self._load_lock = threading.Lock()

    def load(self):
        from mlx_audio.tts.utils import load_model
        t = time.time()
        self.model = load_model(self.model_name)
        list(self.model.generate(text="Ready.", voice=self.voice, speed=self.speed, lang_code="a"))  # warm up
        self.log(f"voice ready ({self.voice}, {time.time() - t:.1f} s)")

    def feed(self, delta):
        """Streaming text; speaks each finished sentence."""
        self.pending += delta
        parts = SENTENCE_END.split(self.pending)
        for s in parts[:-1]:
            self.say(s)
        self.pending = parts[-1]

    def flush(self):
        if self.pending.strip():
            self.say(self.pending)
        self.pending = ""

    def say(self, text):
        text = clean_for_speech(text)
        if text:
            self.q.put((self._gen, time.time(), text))

    def hush(self):
        self._gen += 1
        self.pending = ""
        sd.stop()

    def run(self, stop):
        while not stop.is_set():
            try:
                gen, queued_at, text = self.q.get(timeout=0.3)
            except queue.Empty:
                continue
            if gen != self._gen or self.model is None:
                continue
            t_gen = time.time()
            parts = [np.array(r.audio, dtype=np.float32)
                     for r in self.model.generate(text=text, voice=self.voice, speed=self.speed, lang_code="a")]
            if gen != self._gen or not parts:
                continue
            audio = np.concatenate(parts)
            self.last_latency = time.time() - t_gen  # time to make it, not queue wait
            self._play(audio, gen)

    def _play(self, audio, gen):
        hop = TTS_RATE // MOUTH_HZ
        n = len(audio) // hop
        env = [float(np.sqrt(np.mean(audio[i * hop:(i + 1) * hop] ** 2))) for i in range(n)]
        peak = max(env) if env else 1.0
        self.speaking = True
        sd.play(audio, TTS_RATE)
        t0 = time.time()
        try:
            for i in range(n):
                if gen != self._gen:
                    break
                lvl = env[i] / peak if peak > 0 else 0
                self.send_mouth(int(min(100, max(0, (lvl - 0.08) * 130))))
                wait = t0 + (i + 1) / MOUTH_HZ - time.time()
                if wait > 0:
                    time.sleep(wait)
            sd.wait()
        finally:
            self.send_mouth(0)
            self.speaking = False


def clean_for_speech(text):
    """Drop markdown and links so Kokoro doesn't read out symbols."""
    text = strip_tag(text)
    text = re.sub(r"```.*?```", " ", text, flags=re.S)
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    text = re.sub(r"https?://\S+", "", text)
    text = re.sub(r"[*_`#>|]", "", text)
    return re.sub(r"\s+", " ", text).strip()


def strip_tag(text):
    """Drop a leading '[time, spoken]' tag the model sometimes copies from the message."""
    return re.sub(r"^\s*\[[^\]]{0,40}\]\s*", "", text)
