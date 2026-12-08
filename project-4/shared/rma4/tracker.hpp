// Turns raw LD2450 frames into "people": distance cap, steady-target filter, light
// smoothing, merging of split targets and dropping of echoes. Pure code, tested on the Mac.
#pragma once
#include "rma4/ld2450.hpp"

namespace rma4 {

class Tracker {
 public:
  static constexpr int kConfirm = 10;          // frames in a row before a target counts (~0.8 s)
  static constexpr int kMiss = 3;              // frames a counted target may drop out
  static constexpr int kMergeMm = 500;         // two targets closer than this are one person
  static constexpr int kEchoGapMm = 600;       // a target this much farther than another...
  static constexpr float kEchoAngle = 0.21f;   // ...within ~12 degrees of it is its echo
  static constexpr int kFrozen = 10;           // identical x,y this many frames in a row = a ghost

  int max_mm = 2000;  // ignore anything farther than this

  RadarFrame update(const RadarFrame& raw);

 private:
  int run_[3] = {}, missed_[3] = {}, age_[3] = {}, same_[3] = {};
  int16_t last_x_[3] = {}, last_y_[3] = {};
  float sx_[3] = {}, sy_[3] = {};
  Target held_[3];
};

}  // namespace rma4
