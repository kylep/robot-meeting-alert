# Project 4 design: the desk buddy (touch screen + tracking radar)

Status: DRAFT for Kyle's review (2026-11-15). Parts ordered, not yet arrived.
Nothing is built. UI mockups are in Figma (link shared in chat); screen images
get saved to `docs/ui/` once Kyle and Claude agree on them.
Builds on project 3 (`../../project-3/docs/design.md`): same Pico 2 W, same
Wi-Fi link, pairing and calendar protocol.

## 0. Kyle's brief (2026-11-15)

New parts, and only these two (budget, keep it simple; more comes with the 3D printer):
- **3.5" IPS capacitive touch screen**, 320×480, ST7796U + FT6336U (Hosyond, Amazon B0CMD7Y55M)
- **JMT HLK-LD2450** 24 GHz tracking radar (Amazon B0CGNMCTRC)

Features, in Kyle's words where given:
1. **Red light, green light** as a widget: "touch to start/stop, requires kid
   to be standing on the correct third of the scannable area when it turns
   red, plays fun sounds on the tone thing, scores right/wrong, score resets
   each play".
2. **Radar widget**: "little radar image with dots on it".
3. **Eyes** that follow you.
4. **Meeting state as the UI's background colour**. The RGB LED stays on the
   board too (Kyle, 2026-11-28) and shows the same state colour.
5. **Touch controls replace the volume knob**. Eyes and meeting mode can be
   switched on and off; the tone is picked on a Settings (gear) page.
6. **Desk timer**: "time how long i spend there like with a trip meter". No nudges.
7. **Widgets**: layout `[Nav | Widget 1 | Widget 2]`, each widget chosen in
   Settings; some widgets are 2 columns wide. "nav should be very narrow, w1
   and w2 should be equal and take up most of the space. Assume the screen will
   be horizontal for now but dont preclude a rotate feature later."
8. "Design it in figma first and show me, and save images of the ui to the
   project phase once we are aligned on them."

Dropped: speed gun, nose boop, "Dad's on a call" guard, stretch nudges.
Kyle on the radar losing still people: "should it not just remember where it
saw them last?" Yes: §4.3.

## 1. Verified facts (2026-11-15)

| Fact | Value | Source |
|---|---|---|
| Screen pins | 14-pin header: 1 VCC, 2 GND, 3 LCD_CS, 4 LCD_RST, 5 LCD_RS (D/C), 6 SDI (MOSI), 7 SCK, 8 LED (backlight), 9 SDO (MISO), 10 CTP_SCL, 11 CTP_RST, 12 CTP_SDA, 13 CTP_INT, 14 SD_CS | [lcdwiki MSP3526](https://lcdwiki.com/3.5inch_IPS_SPI_Module_ST7796) |
| Screen power | 5 V supply; onboard level shifting, "compatible with 5V and 3.3V MCU"; backlight 95 mA, about 0.5 W typical | lcdwiki |
| Screen chips | ST7796U display over 4-wire SPI; FT6336U capacitive touch over I2C | lcdwiki, [Hosyond manual](https://manuals.plus/asin/B0CMD7Y55M) |
| Touch address | FT6336U is usually 0x38, but a buyer reports the library address was wrong for this module: **scan the bus** before trusting it | Hosyond reviews |
| Radar signals | 5 V, GND, TX, RX; UART 256000 baud 8N1, **3.3 V logic** (safe for the Pico directly) | [Hi-Link manual](https://manuals.plus/hi-link/hlk-ld2450-motion-target-detection-and-tracking-module-manual), [ShillehTek](https://shillehtek.com/blogs/shillehtek-product-manuals/hlk-ld2450-24ghz-mmwave-radar-human-body-tracking-sensor-module-manual) |
| Radar pin order | **Differs between sellers** (5V GND TX RX vs VCC RX TX GND). Read the silkscreen on the board | ElectroPeak vs Hi-Link |
| Radar connectors | Two, either works, never both: a 1.5 mm 4-pin socket (5V, RX, TX, GND) and a **2.0 mm-pitch 2×4 header** (5V, 3.3V, PA9, GND / RX, TX, DP, DM). The JMT unit arrived with **no cable**. Normal 2.54 mm female jumpers fit on 5V, GND, RX, TX if the other four pins stay bare (checked on the real board, 2026-11-28) | [Hi-Link manual §4](https://www.elemon.com.ar/images/productos/hojas-de-datos/radar-modulos/hlk-ld2450.pdf), Kyle |
| Radar data frame | 30 bytes: `AA FF 03 00`, 3 targets × 8 bytes, `55 CC`. Per target: x, y (mm), speed (cm/s), resolution, little-endian; x/y/speed use **bit 15 = 1 means positive**, value in bits 0–14. A target with x = y = 0 is empty | [ESPHome ld2450.cpp](https://api-docs.esphome.io/ld2450_8cpp_source) |
| Radar coverage | About ±60° wide, up to about 6–8 m | Hi-Link, reseller specs |
| Kit jumpers | Kit has **male-to-male only** (65). The screen and radar have male pins, so they need **female-to-male** jumpers | `docs/inventory.md` |

## 2. What changes on the board

The knob's job moves to the touch screen, so the knob comes **off** the
board with its wires 4 and 5. The RGB LED stays (GP10–12, wires 3 and 6–9 and
its three 220 Ω resistors): wires 3 and 6 still meet in column 30, so it keeps
its 3.3 V with the knob gone. The buzzer circuit and the Pico stay exactly as
they are. That frees GP26; none of the new wires use GP10–12 or a14–a16.

### 2.1 Pin plan

The Pico sits where it is now: column n on the near side (row a) is physical
pin n; column n on the far side (row j) is physical pin 41 − n.

| Part pin | Pico pin | GPIO | Hole | Job |
|---|---|---|---|---|
| Screen VCC | VBUS (5 V) | | top red rail | power |
| Screen GND | GND | | top blue rail | ground |
| Screen LCD_CS | pin 22 | GP17 | j19 | SPI0 chip select |
| Screen LCD_RST | pin 27 | GP21 | j14 | display reset |
| Screen LCD_RS | pin 26 | GP20 | j15 | data/command select |
| Screen SDI (MOSI) | pin 25 | GP19 | j16 | SPI0 data out |
| Screen SCK | pin 24 | GP18 | j17 | SPI0 clock |
| Screen LED | pin 29 | GP22 | j12 | backlight brightness (PWM) |
| Screen SDO, SD_CS | — | | not connected | we never read the screen; no SD card |
| Screen CTP_SDA | pin 6 | GP4 | a6 | I2C0 data (touch) |
| Screen CTP_SCL | pin 7 | GP5 | a7 | I2C0 clock (touch) |
| Screen CTP_INT | pin 9 | GP6 | a9 | touch interrupt (low = touched) |
| Screen CTP_RST | pin 10 | GP7 | a10 | touch reset |
| Radar 5V | VBUS | | top red rail | power |
| Radar GND | GND | | top blue rail | ground |
| Radar TX | pin 12 | GP9 | a12 | UART1 RX (radar talks, Pico listens) |
| Radar RX | pin 11 | GP8 | a11 | UART1 TX (only for setup commands) |
| RGB LED (unchanged) | pins 14–16 | GP10–12 | a14–a16 | as project 3, shows the meeting state |
| Buzzer (unchanged) | pin 20 | GP15 | b20 | as project 3 |

### 2.2 Rewire, December 2026 (what the firmware uses now)

The board was rebuilt so each part's wires sit side by side, and to free pins
for the car. The table in 2.1 is the original plan and no longer matches the
board. The RGB LED and its resistors came off: the screen shows the meeting
colour. `firmware/src/pins.hpp` is the source of truth.

| Part pin | Pico pin | GPIO | Hole | Job |
|---|---|---|---|---|
| Radar RX | pin 1 | GP0 | a1 | UART0 TX (only for setup commands) |
| Radar TX | pin 2 | GP1 | a2 | UART0 RX (radar talks, Pico listens) |
| Mic CLK, DATA | pins 9, 10 | GP6, GP7 | a9, a10 | PDM mic, `mictest/` only so far |
| Buzzer (1 kΩ to the transistor) | pin 11 | GP8 | a11 | beeps |
| Push-to-talk button | pin 15 | GP11 | a15 | to ground when pressed, `mictest/` only so far |
| Screen CTP_INT | pin 16 | GP12 | a16 | touch interrupt (low = touched) |
| Screen CTP_RST | pin 17 | GP13 | a17 | touch reset |
| Screen CTP_SDA | pin 19 | GP14 | a19 | I2C1 data (touch) |
| Screen CTP_SCL | pin 20 | GP15 | a20 | I2C1 clock (touch) |
| Screen LED | pin 22 | GP17 | j19 | backlight brightness (PWM) |
| Screen SCK | pin 24 | GP18 | j17 | SPI0 clock |
| Screen SDI (MOSI) | pin 25 | GP19 | j16 | SPI0 data out |
| Screen LCD_RS | pin 26 | GP20 | j15 | data/command select |
| Screen LCD_RST | pin 27 | GP21 | j14 | display reset |
| Screen LCD_CS | pin 29 | GP22 | j12 | SPI0 chip select |

Power: VBUS (pin 40) feeds the right red rail, with a jumper to the left red
rail. Ground is one wire per side: pin 3 to the left blue rail, pin 38 to the
right blue rail. Kept free for the car: GP2–GP5 (motors), GP26/GP27 (servos),
GP28 (speaker amp).

The original plan in 2.1 was 16 new wires: 12 for the screen and 4 for the radar. Danger holes stay
empty: **i4, j4, i11, j11** (they switch off or reset the Pico).

Power: everything runs from the USB charger through VBUS. Screen (~100 mA) +
radar + Pico with Wi-Fi is well under 1 A; any 1 A+ phone charger is fine.

### 2.2b Final build pin plan (2026-12-11)

Kyle's final scope: a desk robot that front-ends a voice session on the laptop. No motors.
Parts: speaker, 1-3 INMP441 mics, 2 servos, beeper, an LED, radar, screen. He rebuilt the
board from scratch with wiring kept on the pin 1-20 side where possible. Rails: **left red
= 3.3 V** (fed from pin 36, J5), **right red = 5 V** (VBUS, J1); blue rails from A3 and J3.

| Pin | GPIO | Hole | Job | PWM timer | Status |
|---|---|---|---|---|---|
| 1, 2 | GP0, GP1 | A1, A2 | radar UART0 TX/RX | - | planned |
| 4 | GP2 | A4 | mic SCK (all mics) | - | wired, mictest |
| 5 | GP3 | A5 | mic WS (all mics) | - | wired, mictest |
| 6 | GP4 | A6 | mic SD: mic 1 (L/R gnd) + mic 2 (L/R 3.3 V) | - | mic 1 wired |
| 7 | GP5 | A7 | mic SD: mic 3 | - | planned |
| 9 | GP6 | A9 | speaker: 10k to col 25 (amp L), 1k col 25 to col 28 (amp G), 10 nF across the 1k | 3 | wired, firmware |
| 10 | GP7 | A10 | LED (330 R to ground), on the speaker's timer | 3 | planned |
| 11 | GP8 | A11 | beeper transistor (optional: tones also play on the speaker) | 4 | planned |
| 15 | GP11 | A15 | push-to-talk button to ground (internal pull-up) | - | wired, mictest |
| 16, 17 | GP12, GP13 | A16, A17 | touch INT, RST | - | planned |
| 19, 20 | GP14, GP15 | A19, A20 | touch I2C1 SDA, SCL | - | planned |
| 22-29 | GP17-GP22 | I/J side | screen, as 2.2 | 0 | planned |
| 31, 32 | GP26, GP27 | I/J side | servos | 5 | planned |

Lessons from the bring-up: the INMP441 board's silver edge ring is ground (a solder smear
from SCK to it shorted the clock); the mic needs ~1/4 s to wake after its clock starts and
sends full-scale junk meanwhile, so mictest keeps it clocked all the time.

### 2.2 Placement
- **Screen**: on 20 cm female-to-male jumpers so it can stand upright,
  propped against something, facing your chair.
- **Radar**: upright, antenna face pointing **into the room** (it sees a
  120° wedge in front of it), at about desk height, near the screen. It
  should not face a wall or a fan (moving things look like people).
- **Desk zone**: the area right in front of the radar, set during setup by
  sitting in your chair and tapping "This is my desk" in Settings.

### 2.3 Wiring guide and video
A new `docs/wiring.md` and labelled board picture, in the project 3 style:
wire numbers, colours, exact holes and a "what connects to what" list. Then a
build video that follows the house rules: one part per step, exact holes said
and shown, safety checks as their own scene, and parts removed before new
ones added (knob out first).

## 3. Screen design (Figma)

480×320 landscape. Nav column 44 px; two equal widget columns of 209 px with
6 px gaps; a 2-wide widget is 424 px. Cards are dark and slightly
see-through, so the **meeting-state colour** shows around and through them:

| State | Colour |
|---|---|
| Free | green |
| Meeting soon (5 min) | amber |
| Meeting starting | red |
| In a meeting | dim red |
| No calendar (Mac offline) | dim blue |

Colours keep using project 3's per-status colour settings (`COL`), so the
Mac app can still change them. "Meeting colours" off = neutral background.

**Nav** (left): Home, Play, Settings; a speaker button at the bottom mutes.
**Home** shows the two chosen widgets. **Play** shows the game, 2-wide.
**Settings** has two cards: Screen (left widget, right widget, Eyes on/off,
Meeting colours on/off, "Rotate screen · later") and Sound & light (volume,
brightness, tone: Chirp / Bloop / Retro / Bell, Test sound).

Widgets, and their widths:

| Widget | Width | Shows |
|---|---|---|
| Eyes | 1 or 2 | two eyes and a smile; pupils follow the nearest person; closed with "z z z" when the room is empty |
| Meeting | 1 | next meeting time, "in 42 min", end time, how many more today; in a meeting, minutes left and a progress bar. Times only (§6) |
| Radar | 1 | top-down 120° wedge with 2/4/6 m rings, the desk zone shaded, a dot per person |
| Desk timer | 1 | this stretch, today, and a trip counter with "hold to reset" |
| Red light, green light | 2 | the light, the target third, the three zones with each kid's dot, ✓/✗ score |

Fonts: Fredoka (headings, numbers), Nunito (labels), JetBrains Mono (timer
digits). All are SIL Open Font License, so they can be turned into bitmaps
for the firmware.

Rotation later: the layout is computed from the screen's width and height,
never hard-coded, so a portrait mode can stack the two widgets instead.

## 4. Behaviour

### 4.1 Radar to "people"
- Read every 30-byte frame (about 10 per second). Decode x, y in mm,
  ignore empty slots, convert to distance and angle.
- Smooth each target (simple moving average) and drop anything outside the
  120° wedge or beyond 6 m.
- The radar's three slots are not stable identities (a slot can swap people).
  Match each new reading to the nearest tracked person from the last frame.

### 4.2 Eyes
- Look at the person nearest the robot; with two or more people, glance at a
  different one every few seconds.
- Pupil offset follows the person's angle (left/right) and distance (closer
  = pupils lower and wider apart). Small random blinks.
- Empty room for 2 minutes: eyes close ("z z z"). Anyone moving: they open.

### 4.3 Desk timer (sticky presence)
- **At desk** = a person inside the desk zone.
- If that person disappears **while inside the desk zone**, they are assumed
  to still be there (sitting still makes the radar drop people). They only
  count as gone when the radar sees someone walk out of the zone, or nothing
  moves anywhere for 10 minutes.
- Three counters: **this stretch** (resets when you leave), **today**
  (resets at local midnight), **trip** (resets only when you hold its
  button). Today and trip are saved to flash every 10 minutes and on
  reset, so a power blip loses at most 10 minutes.

### 4.4 Red light, green light
- Tap to start; tap again to stop. Score resets each new game.
- The scanned area is split into thirds by angle: left (−60° to −20°),
  middle (−20° to 20°), right (20° to 60°).
- **Green**: a happy tune plays, the screen shows which third to reach
  ("Get to the MIDDLE!"), for a random 3–6 seconds.
- **Red**: a buzzer "honk", and the robot checks each tracked kid about half
  a second later. In the right third: ✓ +1. Anywhere else: ✗ +1. With
  several kids, each one scores separately on the same counters.
- Then a short pause, a new random target third, and green again.
- Nobody in view at red = no score that round ("Where did everyone go?").
- Sounds use the chosen tone family; the game respects volume and mute.

### 4.5 Meeting
- Same stages as project 3 (free, soon at 5 min, start, in meeting), now
  shown as the background colour and the Meeting widget. Start and warning
  sounds as before.
- The widget needs clock times ("2:30 PM"), so the Mac also sends the local
  time (§6).

### 4.6 Settings
- Changed on the screen, saved to flash about 5 s after the last change
  (one write, not one per tap). Volume and brightness replace the knob.
- The robot is now the **owner** of its settings. The Mac app reads them
  with `CFG` instead of pushing its own on every connect (decision for Kyle,
  §8).

## 5. Firmware (`project-4/firmware`, namespace `rma4`)

Copy of project 3, as each project has been. New pieces:

| Piece | What it does |
|---|---|
| `st7796` | SPI0 at ~40 MHz with DMA; set window, push pixels. No full-screen buffer (a 480×320 frame is 300 KB of the Pico's 520 KB); the renderer draws in strips |
| `ft6336` | I2C0 touch: bus scan for the address, read on the INT pin, tap / hold / swipe detection |
| `ld2450` | UART1 at 256000 baud into a ring buffer; frame sync on header and footer; pure decoder (tested) |
| `tracker` | smoothing, slot matching, zones, thirds, sticky desk presence (pure, tested) |
| `ui` | tiny widget system: layout from screen size, dirty rectangles (only redraw what changed, e.g. just the pupils), pages Home / Play / Settings |
| `fonts` | the three fonts pre-rendered to 4-bit anti-aliased bitmaps by a host script, only the sizes and characters used |
| `game` | red-light-green-light state machine (pure, tested) |
| `desk_timer` | stretch / today / trip (pure, tested), flash save |
| `settings` | flash record (CRC, versioned), saved on a delay |

Removed: knob reading. The RGB LED driver stays and mirrors the background
state colour. Buzzer and melodies stay; new tone
families and game sounds are added to `melodies`.

Frame budget: eyes and radar dots redraw small areas only, so 20–30 updates
a second is realistic; full-page changes (switching pages) take about 70 ms.

## 6. Mac app and protocol (v4)

- Everything from project 3 stays: pairing, signed lines, `CAL`/`EV`/`CALGO`.
- New `TIME <unix seconds> <utc offset minutes>`, sent on connect and every
  10 minutes, so the robot can show clock times and reset "today" at midnight.
- **Meeting titles still never leave the Mac.** The protocol signs lines but
  doesn't encrypt them, so a title would be readable by anything on the home
  Wi-Fi. The Meeting widget shows times only.
- `CFG` grows to include the new settings (layout, eyes, meeting colours, tone).

## 7. Tests (host, no hardware) and acceptance

Host tests, before the parts even arrive:
- LD2450 decoder against captured and hand-made frames (sign bit, empty slots, resync after garbage).
- Tracker: slot swaps, sticky desk presence, zone and third boundaries.
- Game: target choice, scoring, no-one-in-view, stop and restart.
- Desk timer: stretch, midnight rollover, trip reset, flash round-trip.
- **Screen snapshots**: the renderer also builds on the Mac and writes PNGs of
  every screen, compared side by side with the Figma frames. This lets the UI
  be checked before any hardware exists.

Hardware acceptance, when the parts arrive (Kyle with Claude):
1. Screen alone: colour test pattern, then the Home screen.
2. Touch: bus scan finds the address; taps land where the finger is.
3. Radar alone: live dots on the Radar widget as you walk around.
4. Desk zone set; desk timer survives 15 minutes of sitting still.
5. Game with both kids, including red light with someone out of view.
6. Meeting colours with the Mac app, as project 3's acceptance.

## 8. Decisions for Kyle

1. Take the knob off the board? Yes. Keep the RGB LED? Yes (Kyle, 2026-11-28).
2. Settings owned by the robot, so the Mac app stops pushing its own on connect? (Assumed yes.)
3. Meeting widget shows times only, no titles? (Assumed yes, privacy.)
4. Female-to-male jumpers: 16 needed, about 20 cm (for example ELEGOO's mixed 120-pack, Amazon B01EV70C78).
5. Tone families: Chirp, Bloop, Retro, Bell. Fine, or other ideas from the kids?

## 9. Task order (after Kyle approves the design and the UI)

1. Save the agreed UI images to `docs/ui/`.
2. Host-side: LD2450 decoder, tracker, game, desk timer, settings record, with tests.
3. Renderer + fonts + widgets, with PNG snapshots compared to Figma.
4. Firmware drivers (screen, touch, radar), flashed when the parts arrive.
5. Mac app: `TIME`, `CFG` additions.
6. Wiring guide + board picture, then the hardware acceptance (§7).
7. Videos (build, then how it works), reviewed by Kyle before publishing.
