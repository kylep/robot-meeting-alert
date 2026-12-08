# robot-meeting-alert

A desk "meeting alert" robot, built in small projects on a Raspberry Pi
Pico 2 W from the Freenove FNK0064E starter kit. Each project is a working
step, made to teach electronics and programming to young kids along the way.

| Project | What it does | Status |
|---------|--------------|--------|
| [Project 1](project-1/) | A Mac app switches a red, a green and a blue LED and sounds a buzzer, over USB | Done. Wired, flashed and working on real hardware (2026-10-31). Videos: [assembly](https://youtu.be/4g2nbYdkmRA) · [how it works](https://youtu.be/0m0IxbFlooo) |
| [Project 2](project-2/) | One RGB LED (any colour, any brightness), a buzzer that plays melodies, and a knob that can set brightness and/or volume | Built and tested in software; wiring and hardware test next |
| [Project 3](project-3/) | The finished product: same board, now on Wi-Fi from a phone charger; the Mac app reads your calendar and the robot glows green / amber / red and plays a melody when a meeting starts | Built and tested in software (2026-11-01); flashing and hardware test next |
| [Project 3b](project-3b/) | Experimental: the project 3 app on **Windows**, reading a classic Outlook calendar (or any secret iCal link, which also works in the Mac app) | Builds in CI and cross-compiles; not yet tried on a real Windows PC |
| [Project 4](project-4/) | The desk buddy: a 3.5" touch screen and a 24 GHz people-tracking radar on the project 3 board. Eyes that follow you and doze off, radar views, a run-around radar game (ZONE DASH), and a meeting-status dot | Working on real hardware (2026-12-02). Next: a driving robot (motors, pan-tilt camera, mic, speaker) with the laptop as its brain |
| [Project 6](project-6/) | robot-prime: the buddy's brain on the laptop. Hold the button and talk; a Codex session answers out loud (Kokoro voice) while the buddy's mouth moves, and can look through the camera and radar, now or back in time | Working (2026-12-07), laptop mic and speakers for now |

## The finished board

Projects 2 and 3 use this wiring. Every wire end is labelled with its hole;
the [wiring page](project-3/docs/wiring.md) lists each wire and what it's for.

![The finished board: Pico 2 W, knob, RGB LED and buzzer, with every wire's holes labelled](project-3/docs/wiring.png)

Shared docs:
- [Kit inventory](docs/inventory.md): what's in the FNK0064E box
- [Wiring diagram](project-3/docs/wiring.md): the finished board (projects 2 and 3), every wire and hole

Each project folder has its own firmware, tests and docs.

## Tags

Each finished stage is tagged, so you can go back to it (`git checkout <tag>`):
`project-1-leds-buzzer-v1` · `project-2-rgb-melodies-knob-v1` ·
`project-3-wifi-calendar-alerts-v1` · `project-3b-windows-outlook-v1` ·
`project-4-desk-buddy-v1`
