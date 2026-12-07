# Camera: M5Stack Timer Camera X

The robot's eye. An M5Stack Timer Camera X (ESP32 + OV3660, 8 MB PSRAM,
4 MB flash, 140 mAh battery, no microphone) streams video to the laptop
over home Wi-Fi. It has no wires to the Pico. Its pan-tilt mount is in
`docs/inventory.md`.

The firmware in `timercam_web/` is M5Stack's official
[TimerCam-arduino](https://github.com/m5stack/TimerCam-arduino)
`examples/web_cam/sta`, changed so that:

- the Wi-Fi details and a stream login live in `secrets.h`, which git ignores;
- every page asks for that login (HTTP Basic auth);
- it gives up on a bad Wi-Fi password and restarts instead of hanging;
- a stream always ends when the viewer leaves, and a 15 s watchdog restarts a
  frozen camera;
- it runs cooler: 160 MHz CPU, Wi-Fi power saving on;
- resolution, quality, frame-rate cap and the LED can be set over Wi-Fi;
- the LED is off by default and doesn't flicker while streaming.

## Set up and flash

```sh
make setup                                   # once: ESP32 core 2.0.17 + Timer-CAM 1.0.1
cp timercam_web/secrets.h.example timercam_web/secrets.h
open -e timercam_web/secrets.h               # fill in all four values
make flash                                   # builds, then flashes over USB (~1 min)
make monitor                                 # boot log: shows the camera's IP address
```

- Keep `#define` on each line of `secrets.h`; change only the text in quotes.
- The ESP32 only joins **2.4 GHz** Wi-Fi.
- Use a USB-C cable that carries data. A power-only cable lights the camera
  but the Mac never sees it.
- Flash at 115200 baud (the Makefile does). Faster speeds fail on this board.
- The Timer-CAM library doesn't compile on ESP32 core 3.x, hence 2.0.17.
- `build/` holds the compiled firmware, which contains the passwords. Git
  ignores it; don't share it.

## Using it

Open `http://timercam.local/` (or `http://<camera-ip>/`) and log in with the
`STREAM_USER` / `STREAM_PASS` from `secrets.h`. Code can use
`http://<user>:<pass>@timercam.local/`.

| Path | Does |
|---|---|
| `/` or `/stream` | MJPEG video stream |
| `/config` | current settings and the last stream's frame rate |
| `/config?size=qvga&quality=15&fps=5` | change settings (any subset) |
| `/led` | LED brightness, 0–100 |
| `/led?on`, `/led?off`, `/led?30` | set the LED |

- `size`: `qqvga` 160×120, `qvga` 320×240, `vga` 640×480 (default), `svga`
  800×600, `xga` 1024×768, `hd` 1280×720, `uxga` 1600×1200, `qxga` 2048×1536
- `quality`: 4 (best, biggest) to 63 (worst, smallest); default 12
- `fps`: frame-rate cap; 0 = as fast as Wi-Fi allows (default)

Settings last until the camera restarts. One viewer at a time; for about a
second after a viewer leaves, a new connection can be refused, so retry once.

Measured (2026-12-06): VGA about 17–21 fps; QVGA capped at 10 gave 9.6 fps.

The login is plain HTTP: it keeps casual viewers out but isn't encrypted, so
use a password you don't use anywhere else.

## Power

No off switch. Hold PWR 2 s to turn it on from battery. To turn it off,
unplug USB and press the reset button under the LED (pinhole on the front).
On USB power it always stays on.

## Factory firmware

Out of the box it streams JPEGs over USB serial (921600+ baud), not Wi-Fi,
and makes no hotspot. Back it up before flashing anything else (4 MB, at the
default 115200 baud; read it in 1 MB pieces if the connection drops):

```sh
esptool --port /dev/cu.usbserial-XXXX read-flash 0 ALL timercamx-factory-backup.bin
```

Keep the backup outside the repo. To restore it:

```sh
esptool --port /dev/cu.usbserial-XXXX write-flash 0 timercamx-factory-backup.bin
```
