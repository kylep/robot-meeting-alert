# Project 4: the desk buddy

The project 3 board plus a 3.5" touch screen (ST7796U + FT6336U) and an
HLK-LD2450 24 GHz radar that tracks up to 3 people. Meeting alerts still work.

- **Eyes** follow the nearest person, droop after 2 s alone, sleep at 6 s.
- **Sidebar views:** eyes, big radar, heat map, game, line graphs, raw radar bytes, settings.
- **ZONE DASH:** a side of the radar fan glows; run into it to score. Best scores saved.
- **Settings:** half/full eyes, max distance, meeting dot on/off.

Stand the radar on its end, four squares on top. Run `make test` for the host
tests and `make flash` to build and load the firmware. Type `!help` over USB
serial for the debug commands.

Docs: [Design](docs/design.md) (the original plan).
