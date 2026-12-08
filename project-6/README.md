# Project 6: robot-prime, the buddy's brain on the laptop

The [project 4](../project-4/) desk buddy, now with a brain. **robot-prime** runs on the
laptop and talks to the buddy over USB and to its camera over Wi-Fi:

- a window (a local web page) with the camera (every 5th frame), the radar, the mic level
  while you talk, status and a log, and a chat box;
- **hold the buddy's button and talk**: the laptop mic hears you, Parakeet turns it into
  text, and a Codex session (gpt-6-luna) answers. The reply is spoken in Kokoro's
  af_heart voice through the laptop speakers, and the buddy's mouth moves to the words.
  Pressing the button again cuts it off. Typing in the chat box works too;
- Codex can **look**: tools give it the radar and the camera, now or at any earlier time;
- it **recognises faces** on the laptop (no picture leaves it): every clear face gets a
  lasting id ("Person 2"), the camera header shows who's in view, and boxes and names are
  drawn on the picture. Tell the buddy your name ("I'm Kyle, remember me") and that id,
  with all its past sightings, gets your name. Codex's tools `who_is_here` and
  `face_sightings` answer "who's here" and "who came by today";
- it keeps the **history** of both (`recordings/prime/`, which git ignores): every camera
  frame for an hour, then 1 a second, 1 per 10 s after a day, 1 a minute after a week,
  all capped at 10 GB (the oldest goes first).

The Codex session starts with robot-prime and ends with it; each run is a fresh
conversation. The meeting alerts still come from the calendar app (project 3's), which
talks to the buddy over Wi-Fi and doesn't need robot-prime.

## Run it

```sh
cd prime
make setup     # once: a Python venv, plus the face models (models/, git-ignored)
make run       # opens http://127.0.0.1:8765; Ctrl-C quits
make test
```

- Needs Codex (logged in). The first run downloads the speech models.
- macOS asks for microphone access for the terminal the first time you talk.
- Settings are in `prime/config.toml`: the model (`gpt-6-luna`), reasoning effort, the
  buddy's instructions, voice, camera size and frame rate, history cap. Put your own
  changes (like the camera's IP address) in `prime/config.local.toml`, which git ignores.
- The camera's login comes from project 5's `secrets.h`.
- Don't run project 5's recorder at the same time: both want the Pico's USB port.

## How it fits together

| File | Does |
|---|---|
| `prime.py` | starts everything, the web window, and Codex's tools |
| `devices.py` | the Pico (radar frames, button, `!mouth`) and the camera stream |
| `history.py` | saving, thinning and looking up radar and camera history |
| `faces.py` | face ids: find (SCRFD), fingerprint (ArcFace), match, name, sightings log |
| `tracker.py` | raw radar → people, the same rules as the buddy's firmware |
| `voice.py` | mic → text (Parakeet), text → speech (Kokoro) with the mouth |
| `brain.py` | the Codex session (`codex app-server`) and its tools |

Codex's tools (`radar_now`, `radar_at`, `radar_between`, `camera_now`, `camera_at`) use
an experimental part of `codex app-server`. Pictures returned from a tool don't reach the
model in Codex 0.174, so the camera tools attach the picture to the running turn instead
(`turn/steer`). A Codex update may change either; `brain.py` is where to fix it.
