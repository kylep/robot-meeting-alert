# Hardware inventory

Everything Kyle has for the robot projects, by where it came from. "In use" notes
follow the project 4 rewire plan (Desk Buddy Rewire page): GPn is the Pico GPIO
number. Last updated 2026-12-06.

## Desk buddy add-ons (Amazon.ca, Nov 2026)

| Qty | Part | Notes |
|----:|------|-------|
| 1 | Hosyond 3.5" IPS capacitive touch screen, 480×320 ([B0CMD7Y55M](https://www.amazon.ca/dp/B0CMD7Y55M)) | ST7796U display (SPI) + FT6336U touch (I2C). In use: the buddy's face |
| 1 | JMT HLK-LD2450 24 GHz radar ([B0CGNMCTRC](https://www.amazon.ca/dp/B0CGNMCTRC)) | Tracks up to 3 people. 2.0 mm pin header, no cable in the box. In use: UART0, GP0/GP1 |

## Car parts (RobotShop CA, ordered 2026-12-01, $114.16)

| Qty | Part | Notes |
|----:|------|-------|
| 2 | Dagu 65 mm wheel pair + TT 3–6 V DC gear motor (RB-Dag-129) | 4 wheels, 4 motors |
| 2 | DFRobot TB6612FNG 2×1.2 A DC motor driver (RB-Dfr-804) | One per side; planned on GP2–GP5 |
| 1 | Pololu 4-AA battery holder, 2×2 (RB-Pol-956) | Motors and servos only; disposable AAs for now |
| 1 | DFRobot FPV nylon pan & tilt kit, no servos (RB-Dfr-623) | Carries the camera |
| 3 | DFRobot micro servo (RB-Dfr-124) | Pan and tilt planned on GP26/GP27, one spare |
| 1 | Elecrow digital MEMS mic breakout, SPH0641LU4H-1 (RB-Ecw-218) | PDM, 3.3 V only, bottom port (hole on the back). Header 3.3, GND, CLK, DATA, SEL. In use: CLK GP6, DATA GP7, SEL to ground |
| 1 | M5Stack Timer Camera X, ESP32 + OV3660 | Streams to the laptop over Wi-Fi; own USB-C power. No wires to the Pico |
| 1 | Adafruit 3" speaker, 4 Ω 3 W (RB-Ada-493) | Bare solder tabs. Needs an amp (none yet) |

## Coming / to buy

| Qty | Part | Notes |
|----:|------|-------|
| 12 | PAM8403 mini amp boards with volume knob (Amazon.ca) | Drives the 3" speaker from 5 V. Planned input GP28 (pin 34), ground pin 33 |
| 1 | 10 nF ceramic capacitor ("103"), or an assortment | For the PWM filter into the amp. The kit has no capacitors |

## Other gear

- Soldering kit, with a tub of flux.
- Assorted female-to-male jumpers (red, black, green, purple and others), bought
  separately; the Freenove kit has only male-to-male.
- 2 ESP32 boards, bought earlier for Wi-Fi room-mapping tests. Not used yet.
- A 3D printer is due mid-December 2026 for the car's frame.

## Off the board in the rewire

Back in the Freenove box: the RGB LED and its three 220 Ω resistors, the
potentiometer (knob). Still on the board: the active buzzer with an S8050, a 1N4001
and a 1 kΩ (on GP8), and one push button (push-to-talk, on GP11).

## Freenove Basic Starter Kit for Raspberry Pi Pico (FNK0064)

- Variant: Raspberry Pi Pico 2 W (RP2350, dual Arm Cortex-M33 / Hazard3
  RISC-V, 150 MHz, 520 KB SRAM, Wi-Fi + Bluetooth)
- Purchased from: Amazon.ca, ASIN [B0DRJV9JJW](https://www.amazon.ca/dp/B0DRJV9JJW)
- Official repo (tutorials, code, datasheets, parts list):
  <https://github.com/Freenove/Freenove_Basic_Starter_Kit_for_Raspberry_Pi_Pico>
  - MicroPython tutorial: `Python/Python_Tutorial.pdf`
  - C tutorial: `C/C_Tutorial.pdf`
  - Parts list image: `Picture/PartsList.jpg` (it shows the original Pico,
    but the contents are otherwise the same)

### Contents (142 items)

| Qty | Part | Notes |
|----:|------|-------|
| 1 | Raspberry Pi Pico 2 W | Controller; headers pre-soldered |
| 1 | USB cable | Power + programming |
| 1 | Breadboard | |
| 65 | Jumper wires, male-to-male | |
| 20 | Resistor, 220 Ω | LED current limiting |
| 10 | Resistor, 1 kΩ | Transistor base, general use |
| 10 | Resistor, 10 kΩ | Pull-up/down, voltage dividers |
| 4 | LED, red | |
| 4 | LED, green | |
| 4 | LED, blue | |
| 1 | RGB LED | 4-pin |
| 1 | LED bar graph | 10 segments |
| 4 | Push button | Tactile switch |
| 1 | Potentiometer | Rotary |
| 1 | Photoresistor | Light sensor |
| 1 | Thermistor | Temperature sensor |
| 2 | Diode, 1N4001 | |
| 2 | NPN transistor, S8050 | |
| 2 | PNP transistor, S8550 | |
| 1 | Active buzzer | Fixed tone, on/off |
| 1 | Passive buzzer | PWM-driven, variable tone |
| 1 | Crowbar | Pin-header pry tool |
| 1 | Pinout card | |
| 1 | Pinout sticker | |
| 1 | Resistor color-code card | |
| 1 | Plastic box | |

### Not included

There is no display, servo, motor, motor driver or relay. The repo's
`Datasheet/` folder has LCD1602, MPU-6050 and L293D datasheets, but those
parts come with other Freenove Pico kits, not this one.
