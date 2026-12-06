// The CIC decimator turns a sigma-delta coded sine back into that sine.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "rma4/pdm.hpp"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

int main() {
  const double kBitRate = 1875000.0;  // the firmware's mic clock
  const uint32_t kR = 120;            // -> 15625 samples/s
  const double kHz = 440.0, kAmp = 0.5;
  const int kWords = 20000;

  // First-order sigma-delta modulator: the same kind of bit stream a PDM mic sends.
  std::vector<uint32_t> words(kWords, 0);
  double acc = 0;
  for (int i = 0; i < kWords * 32; ++i) {
    double in = kAmp * std::sin(2 * M_PI * kHz * i / kBitRate);
    int bit = acc + in >= 0 ? 1 : 0;
    acc += in - (bit ? 1.0 : -1.0);
    if (bit) words[i / 32] |= 1u << (31 - i % 32);
  }

  rma4::PdmDecimator dec(kR);
  std::vector<int16_t> out;
  for (uint32_t w : words) dec.push_word(w, 12, [&](int16_t s) { out.push_back(s); });

  CHECK(out.size() == static_cast<size_t>(kWords) * 32 / kR);

  // Skip the filter's start-up, then fit the expected sine: correlation must be strong.
  double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0; int n = 0;
  int16_t peak = 0;
  for (size_t k = 20; k < out.size(); ++k) {
    // A CIC's output lags its input by about 2*R bits (half its 4*R-bit window).
    double t = (k * kR - 2.0 * kR) / kBitRate;
    double x = std::sin(2 * M_PI * kHz * t), y = out[k];
    sx += x; sy += y; sxx += x * x; syy += y * y; sxy += x * y; ++n;
    if (std::abs(out[k]) > peak) peak = static_cast<int16_t>(std::abs(out[k]));
  }
  double r = (n * sxy - sx * sy) / std::sqrt((n * sxx - sx * sx) * (n * syy - sy * sy));
  std::printf("samples %zu, correlation %.4f, peak %d\n", out.size(), r, peak);
  CHECK(r > 0.98);
  // Full scale is R^4 / 2^12 ~ 50625; half amplitude lands near 25000 (no clipping).
  CHECK(peak > 20000 && peak < 30000);

  // Silence (alternating bits) decodes to near zero.
  rma4::PdmDecimator quiet(kR);
  int16_t worst = 0; int count = 0;
  for (int i = 0; i < 4000; ++i)
    quiet.push_word(0xAAAAAAAAu, 12, [&](int16_t s) { if (++count > 5 && std::abs(s) > worst) worst = static_cast<int16_t>(std::abs(s)); });
  CHECK(worst < 50);

  if (fails) return 1;
  std::printf("test_pdm ok\n");
  return 0;
}
