// PDM to PCM: a 4th-order CIC decimator. The mic sends 1 bit per clock (more 1s
// = air pushed one way); averaging blocks of R bits four times over turns that
// into ordinary samples. Header-only so the firmware and the host tests share it.
#pragma once

#include <cstdint>

namespace rma4 {

class PdmDecimator {
 public:
  // R bits in per sample out. Gain is R^4, so R must keep R^4 under 2^31.
  explicit PdmDecimator(uint32_t r) : r_(r) {}

  // Feed one 32-bit word of PDM bits, oldest bit in the MSB. Calls out(sample)
  // for each finished sample. Samples are scaled down by 2^shift and clipped to 16 bits.
  template <typename Out>
  void push_word(uint32_t w, int shift, Out&& out) {
    for (int b = 31; b >= 0; --b) {
      int32_t x = ((w >> b) & 1u) ? 1 : -1;
      // Integrators wrap on overflow by design (unsigned math keeps that defined).
      i1_ += static_cast<uint32_t>(x); i2_ += i1_; i3_ += i2_; i4_ += i3_;
      if (++n_ == r_) {
        n_ = 0;
        uint32_t c1 = i4_ - d1_; d1_ = i4_;
        uint32_t c2 = c1 - d2_; d2_ = c1;
        uint32_t c3 = c2 - d3_; d3_ = c2;
        uint32_t c4 = c3 - d4_; d4_ = c3;
        int32_t v = static_cast<int32_t>(c4) >> shift;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out(static_cast<int16_t>(v));
      }
    }
  }

 private:
  uint32_t r_;
  uint32_t n_ = 0;
  uint32_t i1_ = 0, i2_ = 0, i3_ = 0, i4_ = 0;
  uint32_t d1_ = 0, d2_ = 0, d3_ = 0, d4_ = 0;
};

}  // namespace rma4
