// HLK-LD2450 radar frame decoder. Pure code: no hardware, tested on the Mac.
// Frame (30 bytes): AA FF 03 00, three 8-byte targets, 55 CC.
// Per target, little-endian: x mm, y mm, speed cm/s, resolution mm.
// x, y and speed are sign-magnitude with bit 15 = 1 meaning POSITIVE.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rma4 {

struct Target {
  bool present = false;  // false when the radar sent an empty slot (all zero)
  int16_t x_mm = 0;      // left/right of the radar's centre line
  int16_t y_mm = 0;      // distance straight out from the radar
  int16_t speed_cms = 0;
  uint16_t resolution_mm = 0;
};

struct RadarFrame {
  Target t[3];
};

int16_t decode_signed(uint8_t lo, uint8_t hi);

class Ld2450Parser {
 public:
  static constexpr size_t kFrameLen = 30;
  // Feed one byte. Returns true when `out` now holds a complete frame.
  bool feed(uint8_t b, RadarFrame& out);
  uint32_t frames() const { return frames_; }
  uint32_t dropped_bytes() const { return dropped_; }

 private:
  uint8_t buf_[kFrameLen] = {};
  size_t n_ = 0;
  uint32_t frames_ = 0, dropped_ = 0;
};

}  // namespace rma4
