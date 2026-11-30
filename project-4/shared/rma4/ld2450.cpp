#include "rma4/ld2450.hpp"

namespace rma4 {

namespace {
constexpr uint8_t kHeader[4] = {0xAA, 0xFF, 0x03, 0x00};
}

int16_t decode_signed(uint8_t lo, uint8_t hi) {
  int16_t v = static_cast<int16_t>(((hi & 0x7F) << 8) | lo);
  return (hi & 0x80) ? v : static_cast<int16_t>(-v);
}

bool Ld2450Parser::feed(uint8_t b, RadarFrame& out) {
  if (n_ < 4) {
    if (b == kHeader[n_]) {
      buf_[n_++] = b;
      return false;
    }
    // Mismatch: throw away what we had; this byte may start a new header.
    dropped_ += static_cast<uint32_t>(n_);
    n_ = 0;
    if (b == kHeader[0]) {
      buf_[n_++] = b;
    } else {
      ++dropped_;
    }
    return false;
  }
  buf_[n_++] = b;
  if (n_ < kFrameLen) return false;
  n_ = 0;
  if (buf_[28] != 0x55 || buf_[29] != 0xCC) {
    dropped_ += kFrameLen;
    return false;
  }
  for (int i = 0; i < 3; ++i) {
    const uint8_t* p = buf_ + 4 + i * 8;
    Target& t = out.t[i];
    bool empty = true;
    for (int k = 0; k < 8; ++k) empty = empty && p[k] == 0;
    t.present = !empty;
    t.x_mm = decode_signed(p[0], p[1]);
    t.y_mm = decode_signed(p[2], p[3]);
    t.speed_cms = decode_signed(p[4], p[5]);
    t.resolution_mm = static_cast<uint16_t>(p[6] | (p[7] << 8));
  }
  ++frames_;
  return true;
}

}  // namespace rma4
