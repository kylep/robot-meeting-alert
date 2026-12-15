# Desk robot: build plan

Agreed between Claude and astra (gpt-6.3-astra), 2026-12-12, from Kyle's sketch and brief.
Software is out of scope for now. Numbers marked ~ are estimates; measure before committing.

## 1. Three modules

| Module | Holds | Size (~) | Joint to the module above |
|---|---|---|---|
| Speaker block | speaker (cone up) on the mount plate, base board and amp beside it, front panel (LED, PTT button, amp knob), back panel (USB-C in, power switch), feet | 115 x 115 x ~90 mm, walls taper in | **straight keyed slide-down** (Kyle, 2026-12-12: header pins can't twist): two guide posts (8 and 6 mm) enter sockets before the 1x13 header mates; hooks on the stage above catch under the deck |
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

Kyle's answers (2026-12-12): "i want it plugged into a wall usb port once we're done, it'll
talk to the laptop over wifi. I'd like to have one port". So:

- **One input**: a USB-C breakout on the back of the speaker block (with 5.1 kOhm CC
  resistors, or a USB-C charger won't turn on), fed by a **5 V 3 A wall charger**. The
  Raspberry Pi 15 W USB-C supply (5.1 V, 3 A, no PD negotiation needed) is a good fit.
- **One 5 V bus feeds everything**: Pico, camera, screen, radar, amp, servos. The Pico takes it
  on **VSYS through a Schottky diode** (1N5819 or similar), so plugging the Pico's own USB into
  the laptop for flashing can't fight the bus. The camera gets 5 V/GND from the bus through the
  USB-C plug glued in its channel. The laptop link is Wi-Fi (the Pico 2 W and the camera both
  have it); no USB data goes up the neck.
- **Budget**: ~0.6-0.8 A typical; a worst case with everything at once is ~3.5 A, which no
  single 3 A port covers, but real peaks (servo starts, loud speech) are brief and the bulk
  caps smooth them. Measure with a USB meter on the wall charger: if 5 V sags below ~4.75 V
  under load, add a bigger supply.
- **Switch** (Kyle: "cant the one i sent you work?"): it's rated 0.5 A and the robot draws
  ~0.7 A on average, so it's over its rating. It will probably work, but it's the weak spot:
  its contacts can warm up and drop voltage. Plan: fit it, then measure the voltage across
  the switch at full load. Under ~0.1 V and not warm: keep it. Otherwise swap in a 3-6 A
  mini rocker (KCD1 type, about a dollar). (astra's view: go straight to a 5 A switch.)
- **Camera** (Kyle: "gracefully shut down ... and boot up when it's receiving power"): the
  Timer Camera X stays on from its battery only while its firmware holds BAT_HOLD (GPIO33)
  high; with external power it's always on. So the camera firmware releases the battery hold:
  it turns off as soon as the switch cuts power and boots when power returns. A graceful
  few-second wind-down would need a way to sense the power loss, which the board doesn't
  document; not needed, since it has nothing to save. Test on the real camera.
- Bulk caps: 1000 uF near the servo supply, 470 uF near the amp, 100 nF ceramics locally.

## 5. Boards and wiring

| Board | Where | Carries |
|---|---|---|
| Base board (perfboard) | speaker block, beside the speaker | USB-C in, switch, 5 V bus + caps, speaker divider (10k/1k/10 nF) + amp, LED (330 R), PTT button, optional beeper |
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
both seams, heavier wire for power, and enough slack to reach
and unplug each plug when taking a module off.

| Conductors | Base -> servo block | Servo block -> head |
|---|---|---|
| 5 V and GND for the head | 2 | 2 |
| Servo 5 V and GND | 2 | - |
| Speaker PWM and return | 2 | 2 |
| PTT, LED, beeper | 3 | 3 |
| Pan and tilt signals (from the Pico in the head) | - | 2 |
| **Total** | **9** | **9** |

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

Speaker (Adafruit 1314, datasheet YF3-170201, +-0.5 mm): 78 mm frame, 25 mm deep overall,
magnet 32 mm across, 50 g, four **5 x 4 mm slotted holes on an 84 mm circle** (a 59.4 mm
square; Kyle measured ~60).
- 110 x 110 x 4 mm plate, 8 mm corner radius, white PLA, flat side down, no supports.
- 4 posts, OD 8 mm, **30 mm tall** (5 mm under the magnet; Kyle: "like 3cm"), root fillets,
  set 2.5 mm outward of the holes so they clear the 39 mm basket rim even with the speaker
  shifted in its slots.
- **No screws**: a 2.8 mm peg, 4 mm tall, on each post goes through a slot; a hot-glue blob
  wider than the slot holds it, keyed by a V-groove in the peg; peels off for repairs.
  (`fix = "screw"` swaps the pegs for 2.2 mm pilot holes.)
- The leads leave sideways between the posts, above the plate.
- Two open ledges on opposite edges (20 x 3 x 2 mm) for latches in the speaker block. The
  ledge face is only 2 mm above the plate's underside, so those latch arms must hang down from
  a root high on the block's wall.
- Feet go on the speaker block, not the plate. The base board and amp sit beside the speaker;
  the block may grow to ~125 mm square.
- Checked: the speaker stand-in with a worst-case 78.5 mm basket, shifted 0.55 mm in its slots,
  doesn't touch the plate or posts.

## 7b. Speaker block (designed 2026-12-12, Claude + astra, 12 astra rounds + a 7-model review)

Files: `print/speaker_block.scad` (parts), `print/speaker_block_coupon.scad` + `print/coupon/`
(fit test), `print/speaker_block_smalls.scad` (small parts on one plate), STLs in
`print/stl/speaker-block/`. 3D viewer: https://claude.ai/artifact/E3kDfvtvarVHSZGYBa55Kv (private).

- **Tray** 126 x 137 x 61.7 with Kyle's flat 15 mm ring (156 x 167 overall). The white plate drops
  into a floor recess; two flat-printed plate clips hang on wall rails, flex as the plate passes and
  snap over its ledges.
- **Front panel** (slides down rails): volume knob through a slot that allows +-0.5 mm sideways and
  +-0.6 mm up/down (8.4 x 8.6 hole; Kyle's washer is 11.25 mm, the old 9.6 x 10 hole was "a bit big"
  on the white fit test), pot axis measured ~5.7 mm from the amp board's edge, amp on the pot nut plus
  a glued shelf, printed knob for the 6 mm shaft. Push-to-talk cap and switch backer are the white
  ones from the fit test (Kyle likes the white button; the backer is hidden and glued), so both are off
  the black small-parts plate. Low-profile switch, status LED (measured: body 5.0, flange 5.2, base to tip
  8.88) in a 5.3 bore 7.6 deep: the flange stops on the tube's back end (the bore prints ~5.0) and the
  dome pokes ~0.3-1.3 mm out, depending on the flange thickness (not measured yet); glue it from behind.
  The front panel prints white (Kyle, 2026-12-14), on its own on nozzle 1, so it is off the black plate. (Fit test 2's 4.4 lip version sat ~3 mm too deep.)
  Panel grooves have 0.12 mm play each side (0.25 was ~0.3 loose on the fit test).
- **Header holder**: the slot is 35 mm long (Kyle: cutting a female strip close to 13 makes pin 13
  fall out). Cut through the 14th position, put pin 1's factory end against the slot's left end
  wall (that locates the pins for the stage above), the rough end goes right. Hot-glue it hard
  left with a dab under it before the cap: nothing else stops it sliding right (up to ~0.7 mm, more
  than the stage above's pins can take). Floor under the header is 0.4 mm so the short pins come
  through for soldering; the stage above must bottom on the deck, not on the header.
- **Fit test 2** (`print/speaker_block_coupon2.scad`, white, 22 min / 5 g): the changed rail groove,
  the flat-catch crown clip (tested in the white crown corner piece), the LED lip and the 35 mm
  header slot.
- **Back panel** (slides down rails): USB-C breakout + slide switch, placeholders until the parts are
  measured. Switch body measured 2026-12-13: 8.65 long x 4 wide x 4 deep; slider 1.45 wide, sticks
  out 3, travels 1.87, 3 pins out the bottom (opposite the
  slider; spacing to confirm; USB-C board not here yet). On the reprint: make the window receptacle-sized with the board backed against the panel
  so a cable tug doesn't load the glue.
- **Perfboard** 47 x 28 in guides on the left wall (a dab of glue in each slot): 5 V bus, caps,
  10k/1k/10 nF divider. Wires solder straight to it.
- **Harness disconnect**: `plug_dock`, glued on the baffle flange at the back under the crown: a keyed
  1x14 (pin 4 = key) lying flat. Lift the crown ~13 mm and unplug it in the open. Board-side wires
  ~120 mm so the baffle can lift 30 mm and set aside.
- **Baffle**: funnel from the speaker to the crown; its sleeve drops 2.5 mm round the frame's
  chamfered-square edge (78 across, corners 47) with 2.1 mm clearance, relieved round the plate posts.
- **Crown**: grille band + corner deck vents + flat deck with the 1x13 header (drops in from the top
  onto a floor; a glued cap over its edges takes the pull-off load) and two blind guide sockets (8 and 6
  mm posts, 16 deep). The stage above needs a 1.5 mm relief for the cap. Four corner pins locate the
  crown on the baffle; four crown clips (living in the tray) lock it on. After the white fit test
  (2026-12-13) Kyle asked for a flat catch under the top tooth, so the crown no longer pulls off:
  press the four teeth in through the crown windows (two each side) and lift, or use the release key
  (section 11). The tooth goes 2.4 mm into the window (0.1 below the outer face), 45 deg lead-in on
  top, with 0.6 mm vertical play so it still drops in if the crown sits a little high. The baffle's
  clip notches reach in to x 56.8 so the bent clip clears them. When fitting the crown, listen for
  four clicks; a clip that didn't snap stays bent and will creep.
- Header pins (from above, controls nearest you, pin 1 on the left): 1 GP6 audio PWM, 2 audio return,
  3 GP11 PTT, 4 GP7 LED, 5 GP8 beeper, 6-7 head GND, 8-9 head +5 V, 10-11 servo GND, 12-13 servo +5 V.
  (This replaces the 9-conductor table in section 5: power and ground are doubled.)
- Print, black PLA nozzle 2: coupon 1 h 34 / 35 g first (its front panel is now out of date: use the one on the small-parts plate), then tray
  3 h 11 / 118 g, crown 2 h 45 / 58 g black + 6 g white (two-colour: the thin grille slats are white, parts crown_print_black + crown_print_slats), baffle 1 h 23 / 45 g, small parts 1 h 02 / 27 g (all fits confirmed on fit tests 1-2 except the LED depth).
- Assembly order: plate clips on their rails, plate in (glue dabs at its corners stop rattle), perfboard
  into its guides, then the crown clips into the tray windows, front + back panels, baffle (with the
  dock glued on), crown.
- Electrical notes from the review: switch the power off before unplugging the stage above (the open
  header has 5 V next to GND); 1 k in series on the PTT line; a polyfuse after the switch later; the
  bulk caps (1000 + 470 uF) cover only a few ms of a 3.5 A peak on a 3 A charger, so measure the bus
  under servo + audio load and add capacitance or stagger servo moves if it sags; twist PWM with its
  return. Flashing: plug the laptop into the Pico's own USB in the head (the back port is power only),
  so the head must keep that port reachable.
- Accepted limits: the crown clip can tip ~1 deg (still holds); the sleeve leaks until
  foam is fitted (section 11); a stick through a 3 mm side slot could reach the cone; drawn wires are
  schematic.

## 8. Draft of the rest (review only)

White tapered speaker shell with a black grille band; black rotating collar on the servo block;
slim black tilt arms with white pivot caps; head with a black inset face in a white faceted
rim; white mic pods with black holes; black camera cartridge; white rear shell. Colour split by
part, so prints stay single-colour.

## 9. Answered (2026-12-12)
1. Posts: ~30 mm ("its 6cm on the horizontal plane, between each hole").
2. Power: one wall USB port, Wi-Fi to the laptop, one input feeding the Pico and camera.
3. Switch: try the 0.5 A slide switch and measure; swap if it warms or drops voltage.
4. Camera: turns off with the power (firmware releases the battery hold).
5. Screws: none on hand; pegs + hot glue.

## 10. Build order
1. Speaker plate. 2. Fit coupon (bayonet + snap + camera rail). 3. Base board + power test
(measure current). 4. Head weight mock-up and balance. 5. Turntable + tilt cradle with the
mock-up. 6. Harness, full-travel test. 7. Speaker shell, servo shell. 8. Head shells.
9. Full load test and a maintenance teardown.

Before every print: an adversarial review of geometry, clearances, assembly order, service
access and printability, then Kyle's visual approval. Before the first plate print, confirm
the speaker tab holes, available screws and basket clearance against the posts.

## 11. Later (not needed to build; Kyle is holding spending, 2026-12-12)
- Seal the speaker block's front from its back chamber (better bass; it works without):
  - Soft self-stick foam (~3 mm thick, 2.5 mm wide) stuck round the INSIDE wall of the baffle's
    bottom sleeve (2.5 mm tall), so it closes the ~2.1 mm gap to the speaker frame's edge.
  - A strip of tape over each of the four crown-clip notches in the baffle flange (~16 mm2 each).
  - Hot glue in the harness pass once the wires are in.
  Fit: press the crown clip teeth in and lift the crown off (~13 mm to clear the clips), lift the baffle out.
- Crown release key (optional, postponed by Kyle 2026-12-12). Specs, from print/speaker_block.scad:
  - What it's for: take the crown off. Since 2026-12-13 the clips lock (flat catch), so without it
    you press four teeth in at once by hand. Now more useful than when it was postponed.
  - Shape: a flat U printed flat (arms flex like a ruler, so no layer-line breaks). The arms reach
    down the crown's +-x sides; the back of the U is a finger grip across the deck.
  - Crown outer width 126 mm (x), depth 137 mm (y), deck top z 82. Arms' inner faces ~126.6 apart
    (0.3 clear each side); a stop under the grip sets the prong height.
  - Crown windows (`cwin_z`, `cc_y`): 2 per side at y = -35 and +35 (70 apart), z 72.5-77.0, each
    12.6 wide (y) and 4.5 tall, through the 2.5 mm wall.
  - Clip teeth: 2.4 deep into the window, flat catch at z 73.1, 45 deg lead-in up to z 75.5, tooth
    face 0.1 below the crown's outer surface. Prongs ~10 x 4.3 (y x z): the full window height, so
    lifting the key can't let a tooth spring back under the window edge (fable review). Long
    enough to push the teeth 2.5-2.7 mm in (prong ~3.0 long), bottom edge at the window bottom.
  - Squeeze force ~5 N per tooth, ~10 N per arm; lifting the key then lifts the crown on its prongs.
  - Storage: two small hooks on the outer face of the back panel, added when that panel is reprinted
    for the measured USB-C board and switch.
  - Before printing: astra review + Kyle's look, as for every design.

## 12. Servo block and head: rough drafts (2026-12-12)
Kyle: "i just wanna see how the whole thing vaguely fits together, we can clean it up from there."
Drafts live outside the repo until tidied; the full-robot 3D view is the viewer link in 7b.
- Servo block: a black dock plate (guide posts + male 1x13 into the deck, 4 pegs for Kyle's printed
  pan-tilt turned so the tilt axis runs left-right, a small servo breakout card) and two black half-cones
  that clip on and come off sideways without removing the head.
- Head: black face carrier + white shell, 150 x 112 x 48, about 250 g (target 180), CG ~86 mm above the
  tilt axis. **Do not print the head until Kyle has measured the radar, camera and mics.** Camera lens
  (M5Stack drawing, first-angle projection): d7, centred, 14 mm from the end OPPOSITE the USB-C port, so
  near the top when the camera stands on its USB-C plug.

- Back panel (2026-12-15, from Kyle's calipers): the USB-C breakout (20.5 x 14.25) drops into a pocket
  from above (socket end first clear of the panel), then slides forward 0.5 mm so the socket sits in the
  plug window; push it forward, hot-glue it there, and fill the ~0.75 mm gap behind it with glue so the
  far bar takes the plug's push. Floor rails stop 5.5 mm short of the pad row.
  The switch's header goes in from behind (cut through the 4th position, factory end left), then glue the
  printed sw_keeper over the sleeve's end (its U slot slides on from above over the soldered tails).
  Tug-test the switch in a spare header with a 0.6 mm shim between them (the stops hold it that far out). A switch whose slider snaps off needs the base opened. The slide switch plugs in from OUTSIDE into a 1x3 female header (cut from the
  2.54 strip) glued in a sleeve behind it (Kyle's idea), so a worn switch swaps without opening the base.
  Wire VBUS and the 5 V bus to the header's tails. The small switch is likely rated ~0.5 A: run
  `make servotest-flash` once the servos are wired and check the drop across it (under ~0.05 V is fine).
