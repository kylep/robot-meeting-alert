"""Ears and mouth: the laptop mic (while the button is held) -> text, and text -> af_heart
through the laptop speakers, with the buddy's mouth moving to the loudness."""
import os
import queue
import re
import subprocess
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

    def __init__(self, stt_model, device, log):
        self.log = log
        self.device = device  # ffmpeg avfoundation input, ":default" = the Mac's default mic
        self.model_name = stt_model
        self.model = None
        self.level = 0.0
        self.recording = False
        self._chunks = []
        self._proc = None
        self._thread = None

    def load(self):
        from mlx_audio.stt.utils import load_model
        t = time.time()
        self.model = load_model(self.model_name)
        self.log(f"speech recognition ready ({self.model_name.split('/')[-1]}, {time.time() - t:.1f} s)")

    def _reader(self, proc):
        while True:
            try:
                block = proc.stdout.read(MIC_RATE // 10 * 2)  # 0.1 s of 16-bit samples
            except (ValueError, OSError):  # the pipe closed as ffmpeg stopped
                break
            if not block:
                break
            data = np.frombuffer(block, dtype=np.int16).astype(np.float32) / 32768
            self._chunks.append(data)
            self.level = min(1.0, float(np.sqrt(np.mean(data ** 2))) * 8)

    def start(self):
        """Starts the laptop mic through ffmpeg (PortAudio deadlocked opening the mic
        while the speaker was in use from another thread)."""
        if self.recording:
            return
        self._chunks = []
        self._proc = subprocess.Popen(
            ["ffmpeg", "-loglevel", "error", "-f", "avfoundation", "-i", self.device,
             "-ac", "1", "-ar", str(MIC_RATE), "-f", "s16le", "-"],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self._thread = threading.Thread(target=self._reader, args=(self._proc,), daemon=True)
        self._thread.start()
        self.recording = True

    def stop(self):
        """Stops recording; returns (text, seconds of audio, seconds to transcribe)."""
        if not self.recording:
            return "", 0.0, 0.0
        self.recording = False
        self._proc.terminate()
        try:
            _, err = self._proc.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            self._proc.kill()
            err = b""
        self._thread.join(2)
        self.level = 0.0
        if not self._chunks and err:
            self.log("mic: " + err.decode("utf-8", "replace").strip().splitlines()[-1][:120])
        audio = np.concatenate(self._chunks) if self._chunks else np.zeros(0, np.float32)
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

    def __init__(self, model, voice, speed, send_mouth, log, pico_write=None, boost=1.0):
        """pico_write(bytes) -> bool: play on the buddy's speaker instead of the laptop's."""
        self.model_name, self.voice, self.speed = model, voice, speed
        self.send_mouth, self.log, self.pico_write = send_mouth, log, pico_write
        self.boost = float(boost)  # buddy speaker only: 1 = as recorded, 3 = much louder
        self.volume = 1.0  # 0-1, both speakers (the window's mixer)
        self.use_pico = pico_write is not None  # the mixer's speaker choice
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
        self._gen += 1  # the playing sentence stops at its next audio block
        self.pending = ""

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
            if not (self.pico_write and self.use_pico and self._play_pico(audio, gen)):
                self._play(audio, gen)

    def _play_pico(self, audio, gen):
        """Stream to the Pico as unsigned 8-bit 24 kHz ("!pcm N" + N bytes per 50 ms block),
        a few blocks ahead of playback, moving the mouth in step. False if the Pico isn't there."""
        block, lead = TTS_RATE // MOUTH_HZ, 6
        peak = float(np.max(np.abs(audio))) or 1.0
        # Louder: boost and round off the peaks (tanh), so quiet syllables get nearer full swing.
        x = audio / peak
        if self.boost > 1:
            x = np.tanh(self.boost * x) / np.tanh(self.boost)
        pcm = np.clip(np.round(128 + x * 127 * self.volume), 0, 255).astype(np.uint8)
        blocks = [pcm[i:i + block] for i in range(0, len(pcm), block)]
        env = [float(np.sqrt(np.mean(audio[i:i + block] ** 2))) for i in range(0, len(audio), block)]
        top = max(env) or 1.0

        def send(i):
            return self.pico_write(f"!pcm {len(blocks[i])}\n".encode() + blocks[i].tobytes())

        if not send(0):
            return False
        self.speaking = True
        try:
            for i in range(1, min(lead, len(blocks))):
                send(i)
            t0 = time.time()
            for k in range(len(blocks)):
                if gen != self._gen:
                    self.pico_write(b"!hush\n")
                    break
                self.send_mouth(int(min(100, max(0, (env[k] / top - 0.08) * 130))))
                if k + lead < len(blocks):
                    send(k + lead)
                wait = t0 + (k + 1) / MOUTH_HZ - time.time()
                if wait > 0:
                    time.sleep(wait)
        finally:
            self.send_mouth(0)
            self.speaking = False
        return True

    def _play(self, audio, gen):
        audio = audio * self.volume
        hop = TTS_RATE // MOUTH_HZ
        n = len(audio) // hop
        env = [float(np.sqrt(np.mean(audio[i * hop:(i + 1) * hop] ** 2))) for i in range(n)]
        peak = max(env) if env else 1.0
        self.speaking = True
        pos = [0]

        def cb(out, frames, t, status):
            chunk = audio[pos[0]:pos[0] + frames] if gen == self._gen else audio[:0]
            out[:len(chunk), 0] = chunk
            out[len(chunk):, 0] = 0
            pos[0] += len(chunk)
            if len(chunk) < frames:
                raise sd.CallbackStop

        stream = sd.OutputStream(samplerate=TTS_RATE, channels=1, dtype="float32", callback=cb)
        t0 = time.time()
        try:
            with stream:
                for i in range(n):
                    if gen != self._gen:
                        break
                    lvl = env[i] / peak if peak > 0 else 0
                    self.send_mouth(int(min(100, max(0, (lvl - 0.08) * 130))))
                    wait = t0 + (i + 1) / MOUTH_HZ - time.time()
                    if wait > 0:
                        time.sleep(wait)
                while stream.active and gen == self._gen:
                    time.sleep(0.02)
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
    """Drop a leading time/source tag the model sometimes copies from the message, with or
    without brackets: '[2026-12-07 19:44:16, spoken] ', '7:44 PM, spoken: '."""
    text = re.sub(r"^\s*\[[^\]]{0,40}\]\s*", "", text)
    return re.sub(r"^\s*\d[\d\-: ]*(?:[ap]\.?m\.?)?\s*,\s*(?:spoken|typed)\s*[:\-\u2014]?\s*", "", text, flags=re.I)
