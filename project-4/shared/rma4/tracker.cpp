#include "rma4/tracker.hpp"

#include <cmath>

namespace rma4 {

RadarFrame Tracker::update(const RadarFrame& raw) {
  RadarFrame out;
  for (int i = 0; i < 3; ++i) {
    const Target& t = raw.t[i];
    float d = std::hypot(float(t.x_mm), float(t.y_mm));
    // A real person always wobbles by a few mm between frames, even sitting still. A
    // target whose x,y stays exactly the same is a ghost the radar has latched onto
    // (seen in a room recording: frozen for 15 s where the camera showed nobody).
    if (t.present && t.x_mm == last_x_[i] && t.y_mm == last_y_[i]) {
      if (same_[i] < kFrozen) ++same_[i];
    } else {
      same_[i] = 0;
    }
    last_x_[i] = t.present ? t.x_mm : int16_t(0);
    last_y_[i] = t.present ? t.y_mm : int16_t(0);
    if (t.present && d <= max_mm && same_[i] < kFrozen) {
      run_[i] = run_[i] < kConfirm ? run_[i] + 1 : kConfirm;
      missed_[i] = 0;
      held_[i] = t;
    } else if (missed_[i] <= kMiss && ++missed_[i] > kMiss) {
      run_[i] = 0;
    }
    if (run_[i] >= kConfirm && missed_[i] <= kMiss) {
      // Light smoothing takes the edge off the radar's frame-to-frame jitter.
      if (age_[i] == 0) sx_[i] = held_[i].x_mm, sy_[i] = held_[i].y_mm;
      sx_[i] += (held_[i].x_mm - sx_[i]) * 0.4f;
      sy_[i] += (held_[i].y_mm - sy_[i]) * 0.4f;
      ++age_[i];
      out.t[i] = held_[i];
      out.t[i].x_mm = int16_t(std::lround(sx_[i]));
      out.t[i].y_mm = int16_t(std::lround(sy_[i]));
    } else {
      age_[i] = 0;
    }
  }
  Target* o = out.t;
  // Up close the radar often splits one person into two targets (body and legs, or a body
  // and the treadmill under it): keep the one tracked longer.
  for (int i = 0; i < 3; ++i)
    for (int j = i + 1; j < 3; ++j)
      if (o[i].present && o[j].present &&
          std::hypot(float(o[i].x_mm - o[j].x_mm), float(o[i].y_mm - o[j].y_mm)) < kMergeMm)
        o[age_[j] > age_[i] ? i : j] = Target{};
  // A target almost straight behind a nearer one is usually its echo off a wall or shelf
  // (a real person there would be hidden by the nearer one).
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) {
      if (i == j || !o[i].present || !o[j].present) continue;
      float ri = std::hypot(float(o[i].x_mm), float(o[i].y_mm));
      float rj = std::hypot(float(o[j].x_mm), float(o[j].y_mm));
      float da = std::fabs(std::atan2(float(o[j].x_mm), float(o[j].y_mm)) -
                           std::atan2(float(o[i].x_mm), float(o[i].y_mm)));
      if (rj > ri + kEchoGapMm && da < kEchoAngle) o[j] = Target{};
    }
  return out;
}

}  // namespace rma4
