// Power-switch load test (2026-12-15). Both servos (pan GP26, tilt GP27, PWM slice 5) jump
// together between 20 and 160 degrees every 1.5 s: a full-speed move is where a servo draws
// the most current, so the power switch carries the worst case the robot will give it.
// Prints each move over USB serial. Flash the buddy firmware back with `make flash`.
#include <cstdio>
#include <initializer_list>
#include "pico/stdlib.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"

namespace {
constexpr unsigned kPan = 26, kTilt = 27;
// 1 us ticks (150 MHz / 150), 20 ms period = 50 Hz
void set_deg(unsigned gpio, float deg) {
  uint16_t us = uint16_t(500 + deg / 180.0f * 2000);   // 0.5-2.5 ms
  pwm_set_gpio_level(gpio, us);
}
}  // namespace

int main() {
  stdio_init_all();
  for (unsigned g : {kPan, kTilt}) gpio_set_function(g, GPIO_FUNC_PWM);
  unsigned slice = pwm_gpio_to_slice_num(kPan);
  pwm_config c = pwm_get_default_config();
  pwm_config_set_clkdiv(&c, float(clock_get_hz(clk_sys)) / 1e6f);
  pwm_config_set_wrap(&c, 20000 - 1);
  pwm_init(slice, &c, true);
  float target = 90;
  set_deg(kPan, target);
  set_deg(kTilt, target);
  sleep_ms(2000);
  for (unsigned n = 1;; ++n) {
    target = (n % 2) ? 160 : 20;
    set_deg(kPan, target);
    set_deg(kTilt, target);
    printf("move %u -> %.0f deg\n", n, target);
    sleep_ms(1500);
  }
}
