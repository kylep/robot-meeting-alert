// Host tests for the LD2450 decoder.
#include <cstdio>
#include <cstdlib>

#include "rma4/ld2450.hpp"

static int g_fail = 0;
#define CHECK(c)                                              \
  do {                                                        \
    if (!(c)) {                                               \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      ++g_fail;                                               \
    }                                                         \
  } while (0)

// The worked example from the Hi-Link manual: one target at
// x = -782 mm, y = 1713 mm, speed -16 cm/s, resolution 320 mm.
static const uint8_t kExample[30] = {
    0xAA, 0xFF, 0x03, 0x00, 0x0E, 0x03, 0xB1, 0x86, 0x10, 0x00, 0x40, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x55, 0xCC};

static int feed_all(rma4::Ld2450Parser& p, const uint8_t* d, int n, rma4::RadarFrame& f) {
  int frames = 0;
  for (int i = 0; i < n; ++i) frames += p.feed(d[i], f) ? 1 : 0;
  return frames;
}

int main() {
  CHECK(rma4::decode_signed(0x0E, 0x03) == -782);
  CHECK(rma4::decode_signed(0xB1, 0x86) == 1713);
  CHECK(rma4::decode_signed(0x00, 0x80) == 0);

  {
    rma4::Ld2450Parser p;
    rma4::RadarFrame f;
    CHECK(feed_all(p, kExample, 30, f) == 1);
    CHECK(f.t[0].present);
    CHECK(f.t[0].x_mm == -782);
    CHECK(f.t[0].y_mm == 1713);
    CHECK(f.t[0].speed_cms == -16);
    CHECK(f.t[0].resolution_mm == 320);
    CHECK(!f.t[1].present);
    CHECK(!f.t[2].present);
  }
  {  // Garbage first, including a false header start, then two frames.
    uint8_t d[3 + 2 + 60];
    d[0] = 0x12; d[1] = 0xAA; d[2] = 0x00;
    d[3] = 0xAA; d[4] = 0xAA;  // the second AA starts the real frame
    for (int i = 1; i < 30; ++i) d[4 + i] = kExample[i];
    for (int i = 0; i < 30; ++i) d[34 + i] = kExample[i];
    rma4::Ld2450Parser p;
    rma4::RadarFrame f;
    CHECK(feed_all(p, d, 64, f) == 2);
    CHECK(p.frames() == 2);
    CHECK(f.t[0].y_mm == 1713);
  }
  {  // Bad footer: rejected, next good frame still decodes.
    uint8_t d[60];
    for (int i = 0; i < 30; ++i) d[i] = kExample[i];
    d[29] = 0x00;
    for (int i = 0; i < 30; ++i) d[30 + i] = kExample[i];
    rma4::Ld2450Parser p;
    rma4::RadarFrame f;
    CHECK(feed_all(p, d, 60, f) == 1);
    CHECK(p.dropped_bytes() >= 30);
  }

  if (g_fail) return EXIT_FAILURE;
  std::printf("test_ld2450 ok\n");
  return 0;
}
