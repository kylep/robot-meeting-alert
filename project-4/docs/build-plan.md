# Desk robot: build plan

Agreed between Claude and astra (gpt-6.3-astra), 2026-12-12, from Kyle's sketch and brief.
Software is out of scope for now. Numbers marked ~ are estimates; measure before committing.

## 1. Three modules

| Module | Holds | Size (~) | Joint to the module above |
|---|---|---|---|
| Speaker block | speaker (cone up) on the mount plate, electronics tray under the speaker (base board, amp), front panel (LED, PTT button, amp knob), back panel (USB-C in, power switch), feet | 115 x 115 x ~90 mm, walls taper in | **twist-lock (bayonet)**: 3 lugs, ~25 deg twist, a flexible tongue clicks into a notch; press the tongue to unlock |
| Servo block | pan servo fixed in the block; ~70 mm printed turntable that carries the weight; on it a U-cradle with the tilt servo on one arm and a free pivot on the other; cable channel + guides | ~80 dia x ~55 mm + cradle arms | head **slides onto a keyed plate between the pivots** and a spring tab clicks |
| Head | screen, radar, camera cartridge, 3 mics, Pico on the head board, optional radio | ~150 w (incl. mic ears) x 112 h x 48 d | **front carrier** holds all parts; **rear shell** comes off with 4 clips |

Every seam also has a keyed plug in the cable bundle, so any module comes off with one twist
(or slide) and one connector. Fit tolerance starts at 0.3 mm per side, proven on a small test
coupon (one bayonet + one snap) before the big shells.

## 2. Weight and servos (the biggest risk)

Head ~160-180 g (screen ~50, camera 15, Pico 4, radar 5, mics 6, board/headers/wire 20, shell
50-70, misc 8). Weigh the real parts before finalising.
- **Tilt (GP27)**: axis through the head's centre of gravity, supported on both sides (servo
  shaft one side, free pin other side, ~0.5-1 mm axial play). Pivot position adjustable
  ~10 mm front-back; a small trim-weight pocket at the back. Target CG offset < 5 mm
  (0.09 kg.cm at 180 g; the 9 g servo stalls at ~1.6). Start at +-20 deg.
- **Pan (GP26)**: the turntable carries the weight; the servo horn only drives it through a
  slotted coupling with axial play. Mechanical end stops at +-60 deg protect the wiring.
- Fallback: MG90S metal-gear servo for tilt (same size, ~2.2 kg.cm).

## 3. Head layout

| Where | Part | Mount |
|---|---|---|
| centre | screen 55.5 x 98 module (pocket 56.5 x 99, window ~50 x 74.5) | rear clips + 1x14 female header on the head board; backed so touch presses don't flex the header |
| left cheek | radar 15 x 44 (pocket 17 x 46) | removable carrier behind a ~1 mm plastic window, ~6 mm air gap, nothing metal in front; 2.54 mm female jumpers on its 5V/GND/TX/RX pins (verified to fit) into a 1x4 socket |
| right cheek | camera 48 x 24 x 15 (channel 49 x 25 x 16) | vertical cartridge, USB-C end down; a male USB-C plug in its own small holder at the bottom, aligned with the camera fitted, then glued; a seating stop + detent so the plug doesn't carry the weight. Slides out without opening the head |
| sides | mic L, mic R at x = -63 / +63 mm from the screen centre | small removable pods with a direct acoustic hole and a thin gasket; edge ring insulated |
| lower left | mic C at (-35, -35) | same pod |
| behind screen | Pico 2 W socketed on the head board | BOOTSEL and USB reachable through the rear shell; antenna end clear of metal |
| top centre | radio (if used: 433 MHz receiver + ~17 cm wire or coil antenna) | blank cap for now |

## 4. Power

- **Power budget**: allow ~3.5 A for everything at its peak at once (camera charging ~0.5,
  amp ~0.8, two servos moving ~1.6, screen ~0.12, radar ~0.2, Pico + mics ~0.15, margin).
  Typical draw is far lower (~0.6-0.8 A). **Measure the worst case on a wall USB-C charger with
  a USB meter first**, and check what the laptop port advertises; only then try laptop-only:
  a USB-C breakout in the back of the speaker block with 5.1 kOhm CC resistors lets a laptop
  port offer more than 0.5 A, but only up to what that port advertises (it doesn't guarantee
  3 A). Data D+/D- go up the neck as a twisted pair to the Pico (cut micro-USB plug). If the
  measured worst case exceeds the port or 5 V sags below ~4.7 V, switch to plan B: laptop USB
  for the Pico (power + data) only, plus a regulated **5 V 4-5 A supply** (fused at the base)
  for servos, amp, screen, radar and camera; grounds joined at the base, positive rails kept
  separate, no backfeed.
- **Rear switch**: the ordered slide switch is rated 0.5 A, so it must not carry the robot's
  current. Two ways: (A) a **5 A DC-rated** switch in the 5 V line (double-pole if it must cut
  two supplies), or
  (B) keep the slide switch as a low-current control for a rated high-side switch (e.g. a
  P-MOSFET load-switch module). OFF must cut laptop VBUS and any external supply; check
  neither rail stays powered through the signal wires.
- Bulk caps: 1000 uF near the servo supply, 470 uF near the amp, 100 nF ceramics locally.
  On laptop-only power, that much capacitance can trip the port's over-current protection at
  switch-on: add a soft-start (slew-rate-limited) load switch, or keep bulk caps small until
  plan B's supply exists.
- The camera has its own battery: the switch stops it charging but doesn't turn it off.

## 5. Boards and wiring

| Board | Where | Carries |
|---|---|---|
| Base board (perfboard) | speaker block, tray under the speaker | USB-C in, switch, 5 V bus + caps, speaker divider (10k/1k/10 nF) + amp, LED (330 R), PTT button, optional beeper |
| Servo breakout | servo block | two servo plugs, local 470 uF, harness pass-through |
| Head board (perfboard) | behind the screen | Pico in female headers; sockets for screen (1x14), radar (1x4), 3 mics (1x6 each), radio (1x3); 3.3 V rail for mics only |

Pins as agreed: radar GP0 TX -> radar RX, GP1 RX <- radar TX. Mics share SCK GP2 and WS GP3,
with SD GP4 (L strapped to GND, R to 3.3 V) and SD GP5 (C strapped to GND). Mic power from
pin 36, **3.3 V only**. Each mic gets 100 nF; each SD line a 100 kOhm pull-down if the boards
lack one. Speaker GP6, LED GP7 through 330 Ohm, optional beeper GP8 through a transistor,
momentary PTT GP11 to GND. Touch INT/RST GP12/13, SDA/SCL GP14/15. Screen GP17-22 as in the
firmware's pins.hpp (backlight GP17, SCK GP18, MOSI GP19, RS/DC GP20, RST GP21, CS GP22):
confirm before soldering. Pan GP26, tilt GP27.

**Neck harness**: flexible stranded wire (silicone-insulated), keyed current-rated plugs at
both seams, the USB data pair kept twisted, heavier wire for power, and enough slack to reach
and unplug each plug when taking a module off.

| Conductors | Base -> servo block | Servo block -> head |
|---|---|---|
| USB VBUS, GND, D+, D- | 4 | 4 |
| Peripheral 5 V and GND | 2 | 2 |
| Servo 5 V and GND | 2 | - |
| Speaker PWM and return | 2 | 2 |
| PTT, LED, beeper | 3 | 3 |
| Pan and tilt signals (from the Pico in the head) | - | 2 |
| **Total** | **13** | **13** |

**Cable path**: a ~16 x 12 mm passage beside the pan axis; a relaxed service loop around the
pan drive; up the free (pivot) side of the tilt cradle with a second small loop; clamps at
each fixed and moving end; nothing in the horn sweep, bearing faces, catches or speaker cone.
Start with 40-60 mm spare per joint, test by hand with the servos unplugged.

## 6. Speaker block

Cone up as drawn, 12-15 mm clear above the cone, slotted grille band right above it; a
gasketed baffle ring around the speaker frame. Amp low front-right in a removable bracket
with its knob through the wall; PTT button and LED beside it. Speaker on L+ and L- (bridged
outputs: never to ground). Audio wires away from servo power.

## 7. First print: speaker mount plate

- 110 x 110 x 4 mm plate, 8 mm corner radius, white PLA, flat side down, no supports.
- 4 posts on a 60 x 60 mm square, OD 9 mm, with root gussets. **Height 60 mm** (Kyle: "6cm
  up"), leaving ~34 mm under the magnet for the electronics tray. A 2.6 mm hole 12 mm deep at
  each post top: an M3 screw self-taps through the speaker tab, or glue.
- 2 clip recesses on opposite edges (16 long x 4 wide x 1.5 deep ledge, with a 13 x 2.5 mm
  slot through) for the speaker block's floor hooks.
- Underside: 4 pockets 12 mm dia x 1 mm for rubber/felt feet, 10 mm in from the edges; a wire
  notch at the back edge.
- 4 perimeters, ~20 % infill, 0.2 mm layers.

## 8. Draft of the rest (review only)

White tapered speaker shell with a black grille band; black rotating collar on the servo block;
slim black tilt arms with white pivot caps; head with a black inset face in a white faceted
rim; white mic pods with black holes; black camera cartridge; white rear shell. Colour split by
part, so prints stay single-colour.

## 9. Questions for Kyle
1. Post height: 60 mm (room for electronics under the speaker) or ~30 mm (shorter robot)?
2. Is a second 5 V power cable acceptable if the laptop port can't supply the full load?
3. Switch: a 5 A DC switch (A), or the slide switch driving a load switch (B)?
4. Must the rear switch also shut the camera down (it has its own battery)?
5. Screws on hand for the speaker tabs (M3? length?) and the tab hole size.

## 10. Build order
1. Speaker plate. 2. Fit coupon (bayonet + snap + camera rail). 3. Base board + power test
(measure current). 4. Head weight mock-up and balance. 5. Turntable + tilt cradle with the
mock-up. 6. Harness, full-travel test. 7. Speaker shell, servo shell. 8. Head shells.
9. Full load test and a maintenance teardown.

Before every print: an adversarial review of geometry, clearances, assembly order, service
access and printability, then Kyle's visual approval. Before the first plate print, confirm
the speaker tab holes, available screws and basket clearance against the posts.
