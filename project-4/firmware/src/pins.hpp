// GPIO numbers (not physical pin numbers). See ../../docs/design.md §2.2 (the rewire):
// each part's wires sit side by side on the Pico. buddy.cpp names the buses it
// uses (spi0, i2c1, uart0) directly, so a pin that changes bus needs both edited.
#pragma once

namespace pins {
// Radar: UART0
constexpr unsigned kRadarTx = 0;  // pin 1, Pico TX -> radar RX
constexpr unsigned kRadarRx = 1;  // pin 2, radar TX -> Pico RX
// GP6 is the speaker now; the mics move to GP2-GP5 (see docs/design.md, December 2026 plan).
// GP2-GP5 are kept for the car's motors.
constexpr unsigned kButton = 11;  // pin 15, push-to-talk: to ground when pressed
constexpr unsigned kBuzzer = 8;   // pin 11 (keep GP9 unused: same PWM slice)
constexpr unsigned kAmp = 6;      // pin 9, PWM sound -> 10k/1k divider -> PAM8403 L in (PWM timer 3)
// Pan-tilt head: both servos on PWM slice 5
constexpr unsigned kServoPan = 26;   // pin 31, bottom servo's signal
constexpr unsigned kServoTilt = 27;  // pin 32, top servo's signal
// Screen touch: I2C1
constexpr unsigned kTouchInt = 12;  // pin 16
constexpr unsigned kTouchRst = 13;  // pin 17
constexpr unsigned kTouchSda = 14;  // pin 19
constexpr unsigned kTouchScl = 15;  // pin 20
// Screen picture: SPI0
constexpr unsigned kLcdBl = 17;   // pin 22, backlight PWM (keep GP16 unused: same slice)
constexpr unsigned kLcdSck = 18;  // pin 24
constexpr unsigned kLcdMosi = 19; // pin 25
constexpr unsigned kLcdDc = 20;   // pin 26 (LCD_RS)
constexpr unsigned kLcdRst = 21;  // pin 27
constexpr unsigned kLcdCs = 22;   // pin 29
}  // namespace pins
