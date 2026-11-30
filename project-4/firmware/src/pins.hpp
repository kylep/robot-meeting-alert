// GPIO numbers (not physical pin numbers). See ../../docs/design.md §2.1.
#pragma once

namespace pins {
// Screen picture: SPI0
constexpr unsigned kLcdCs = 17;   // pin 22
constexpr unsigned kLcdSck = 18;  // pin 24
constexpr unsigned kLcdMosi = 19; // pin 25
constexpr unsigned kLcdDc = 20;   // pin 26 (LCD_RS)
constexpr unsigned kLcdRst = 21;  // pin 27
constexpr unsigned kLcdBl = 22;   // pin 29, backlight PWM
// Screen touch: I2C0
constexpr unsigned kTouchSda = 4;  // pin 6
constexpr unsigned kTouchScl = 5;  // pin 7
constexpr unsigned kTouchInt = 6;  // pin 9
constexpr unsigned kTouchRst = 7;  // pin 10
// Radar: UART1
constexpr unsigned kRadarTx = 8;  // pin 11, Pico TX -> radar RX
constexpr unsigned kRadarRx = 9;  // pin 12, radar TX -> Pico RX
// Unchanged from project 3
constexpr unsigned kRed = 10;     // pin 14
constexpr unsigned kGreen = 11;   // pin 15
constexpr unsigned kBlue = 12;    // pin 16
constexpr unsigned kBuzzer = 15;  // pin 20 (keep GP14 unused: same PWM slice)
}  // namespace pins
