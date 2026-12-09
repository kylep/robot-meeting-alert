// Desk buddy screen, touch and radar. See buddy.cpp.
#pragma once
#include <cstdint>

namespace buddy {
// Screen test pattern, touch scan, radar UART. Blocks ~1 s: call before the watchdog.
void init();
// Call often (every loop). r, g, b = the meeting-state colour for the top bar
// (all 0 = neutral). Returns true when a finger has just touched the screen.
bool tick(uint32_t now_ms, uint8_t r, uint8_t g, uint8_t b);
// The game's sound effect right now: a buzzer frequency in Hz, 0 = quiet.
uint16_t sound_hz(uint32_t now_ms);
// The speaker amp's tone right now ("!tone hz ms"), 0 = quiet.
uint16_t amp_hz(uint32_t now_ms);
// Debug commands typed over USB as "!<command>" (try "!help").
void command(const char* line);
}  // namespace buddy
