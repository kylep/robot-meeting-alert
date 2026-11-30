// Project 4 bring-up: checks the new wiring and shows it working.
//   1. Colour test pattern (is the screen wired, are the colours right?)
//   2. Live screen: eyes that follow the nearest person, a top-down radar with
//      a dot per person, and a ring wherever you touch (with a chirp).
//   3. RGB LED: green while the radar sees someone, dim blue when nobody.
// A status line goes to USB serial every 2 s; a few commands fix screen
// orientation without reflashing (type "help").
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "font8x8_basic.h"
#include "hardware/clocks.h"
#include "hardware/i2c.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "hardware/uart.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#include "pins.hpp"
#include "rma4/ld2450.hpp"

namespace {

constexpr int W = 480, H = 320;
uint32_t now_ms() { return to_ms_since_boot(get_absolute_time()); }

// ---------------------------------------------------------------- settings changeable over serial
uint8_t g_madctl = 0xE8;  // landscape, turned 180° (Kyle mounts the screen upside down) + BGR
bool g_invert = true;     // IPS panels usually need colour inversion on
bool g_tswap = true, g_tfx = true, g_tfy = true;  // touch -> screen mapping
bool g_mirror = true;  // draw the radar as a mirror: walk right, dot goes right
bool g_mute = false;

// ---------------------------------------------------------------- LED + buzzer (as project 3)
constexpr unsigned kLedPins[3] = {pins::kRed, pins::kGreen, pins::kBlue};

void led_init() {
  for (unsigned pin : kLedPins) {
    uint slice = pwm_gpio_to_slice_num(pin);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_wrap(&cfg, 65535);
    pwm_config_set_clkdiv_int(&cfg, 1);
    pwm_config_set_output_polarity(&cfg, true, true);  // common anode: LOW = on
    pwm_init(slice, &cfg, false);
    pwm_set_chan_level(slice, pwm_gpio_to_channel(pin), 0);
  }
  for (unsigned pin : kLedPins) pwm_set_enabled(pwm_gpio_to_slice_num(pin), true);
  for (unsigned pin : kLedPins) gpio_set_function(pin, GPIO_FUNC_PWM);
}

void led_set(uint16_t r, uint16_t g, uint16_t b) {
  const uint16_t v[3] = {r, g, b};
  for (int i = 0; i < 3; ++i)
    pwm_set_chan_level(pwm_gpio_to_slice_num(kLedPins[i]), pwm_gpio_to_channel(kLedPins[i]), v[i]);
}

void buzzer_init() {
  uint slice = pwm_gpio_to_slice_num(pins::kBuzzer);
  pwm_config cfg = pwm_get_default_config();
  pwm_init(slice, &cfg, false);
  pwm_set_chan_level(slice, pwm_gpio_to_channel(pins::kBuzzer), 0);
  pwm_set_enabled(slice, true);
  gpio_set_function(pins::kBuzzer, GPIO_FUNC_PWM);
}

void buzzer_tone(uint32_t hz) {
  uint slice = pwm_gpio_to_slice_num(pins::kBuzzer);
  uint chan = pwm_gpio_to_channel(pins::kBuzzer);
  pwm_set_chan_level(slice, chan, 0);
  if (hz == 0 || g_mute) return;
  uint32_t sys = clock_get_hz(clk_sys);
  uint32_t div = (sys + 65536u * hz - 1) / (65536u * hz);
  if (div < 1) div = 1;
  if (div > 255) div = 255;
  uint32_t wrap = (sys + div * hz / 2) / (div * hz) - 1;
  if (wrap > 65535) wrap = 65535;
  pwm_set_clkdiv_int_frac(slice, div, 0);
  pwm_set_wrap(slice, wrap);
  pwm_set_chan_level(slice, chan, static_cast<uint16_t>((wrap + 1) * 3 / 10));  // 30 % duty
}

// Non-blocking beeps: a short queue of (hz, ms) notes played from the loop.
struct Note { uint16_t hz, ms; };
Note g_notes[8];
int g_note_n = 0, g_note_i = 0;
uint32_t g_note_end = 0;

void play(std::initializer_list<Note> notes) {
  g_note_n = 0;
  for (const Note& n : notes)
    if (g_note_n < 8) g_notes[g_note_n++] = n;
  g_note_i = -1;
  g_note_end = 0;
}

void sound_tick(uint32_t t) {
  if (g_note_i >= g_note_n) return;
  if (g_note_i >= 0 && t < g_note_end) return;
  ++g_note_i;
  if (g_note_i >= g_note_n) {
    buzzer_tone(0);
    return;
  }
  buzzer_tone(g_notes[g_note_i].hz);
  g_note_end = t + g_notes[g_note_i].ms;
}

// ---------------------------------------------------------------- screen (ST7796U over SPI0)
uint16_t g_fb[W * H];  // 300 KB frame buffer, pixels stored byte-swapped for SPI

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  uint16_t v = static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  return static_cast<uint16_t>((v >> 8) | (v << 8));
}

constexpr uint16_t BLACK = rgb(0, 0, 0), WHITE = rgb(255, 255, 255), RED = rgb(255, 0, 0),
                   GREEN = rgb(0, 255, 0), BLUE = rgb(0, 0, 255), YELLOW = rgb(255, 230, 0),
                   GREY = rgb(90, 96, 110), BG = rgb(16, 20, 32), BAR = rgb(30, 36, 56),
                   WEDGE = rgb(14, 48, 34), RING = rgb(40, 120, 80), DIM = rgb(150, 160, 180);
constexpr uint16_t kDot[3] = {rgb(255, 120, 60), rgb(80, 200, 255), rgb(240, 90, 220)};

void lcd_cmd(uint8_t c, const uint8_t* d = nullptr, size_t n = 0) {
  gpio_put(pins::kLcdCs, 0);
  gpio_put(pins::kLcdDc, 0);
  spi_write_blocking(spi0, &c, 1);
  if (n) {
    gpio_put(pins::kLcdDc, 1);
    spi_write_blocking(spi0, d, n);
  }
  gpio_put(pins::kLcdCs, 1);
}

void lcd_cmd_bytes(uint8_t c, std::initializer_list<uint8_t> d) {
  uint8_t buf[16];
  size_t n = 0;
  for (uint8_t b : d) buf[n++] = b;
  lcd_cmd(c, buf, n);
}

void lcd_apply_orientation() {
  lcd_cmd_bytes(0x36, {g_madctl});
  lcd_cmd(g_invert ? 0x21 : 0x20);
}

void lcd_init() {
  spi_init(spi0, 30'000'000);
  gpio_set_function(pins::kLcdSck, GPIO_FUNC_SPI);
  gpio_set_function(pins::kLcdMosi, GPIO_FUNC_SPI);
  for (unsigned p : {pins::kLcdCs, pins::kLcdDc, pins::kLcdRst}) {
    gpio_init(p);
    gpio_set_dir(p, GPIO_OUT);
    gpio_put(p, 1);
  }
  gpio_put(pins::kLcdRst, 0);
  sleep_ms(20);
  gpio_put(pins::kLcdRst, 1);
  sleep_ms(150);
  lcd_cmd(0x01);  // software reset
  sleep_ms(150);
  lcd_cmd(0x11);  // sleep out
  sleep_ms(120);
  lcd_cmd_bytes(0xF0, {0xC3});  // unlock command set 2
  lcd_cmd_bytes(0xF0, {0x96});
  lcd_cmd_bytes(0x3A, {0x55});  // 16-bit colour
  lcd_cmd_bytes(0xB4, {0x01});
  lcd_cmd_bytes(0xB6, {0x80, 0x02, 0x3B});
  lcd_cmd_bytes(0xE8, {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33});
  lcd_cmd_bytes(0xC1, {0x06});
  lcd_cmd_bytes(0xC2, {0xA7});
  lcd_cmd_bytes(0xC5, {0x18});
  lcd_cmd_bytes(0xE0, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54, 0x42, 0x3C, 0x17, 0x14, 0x18, 0x1B});
  lcd_cmd_bytes(0xE1, {0xE0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2B, 0x43, 0x42, 0x3B, 0x16, 0x14, 0x17, 0x1B});
  lcd_cmd_bytes(0xF0, {0x3C});  // lock again
  lcd_cmd_bytes(0xF0, {0x69});
  lcd_apply_orientation();
  sleep_ms(20);
  lcd_cmd(0x29);  // display on
}

void backlight_init(unsigned percent) {
  uint slice = pwm_gpio_to_slice_num(pins::kLcdBl);
  pwm_config cfg = pwm_get_default_config();
  pwm_config_set_clkdiv_int(&cfg, 15);  // 10 MHz
  pwm_config_set_wrap(&cfg, 999);       // 10 kHz, no flicker
  pwm_init(slice, &cfg, true);
  pwm_set_chan_level(slice, pwm_gpio_to_channel(pins::kLcdBl), static_cast<uint16_t>(percent * 10));
  gpio_set_function(pins::kLcdBl, GPIO_FUNC_PWM);
}

void push(int x, int y, int w, int h) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return;
  const int x1 = x + w - 1, y1 = y + h - 1;
  lcd_cmd_bytes(0x2A, {uint8_t(x >> 8), uint8_t(x), uint8_t(x1 >> 8), uint8_t(x1)});
  lcd_cmd_bytes(0x2B, {uint8_t(y >> 8), uint8_t(y), uint8_t(y1 >> 8), uint8_t(y1)});
  uint8_t c = 0x2C;
  gpio_put(pins::kLcdCs, 0);
  gpio_put(pins::kLcdDc, 0);
  spi_write_blocking(spi0, &c, 1);
  gpio_put(pins::kLcdDc, 1);
  for (int r = y; r <= y1; ++r)
    spi_write_blocking(spi0, reinterpret_cast<const uint8_t*>(&g_fb[r * W + x]), size_t(w) * 2);
  gpio_put(pins::kLcdCs, 1);
}

// ---------------------------------------------------------------- drawing into the frame buffer
void fill(int x, int y, int w, int h, uint16_t c) {
  int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
  int x1 = x + w > W ? W : x + w, y1 = y + h > H ? H : y + h;
  for (int r = y0; r < y1; ++r)
    for (int i = x0; i < x1; ++i) g_fb[r * W + i] = c;
}

void disc(int cx, int cy, int r, uint16_t c) {
  for (int dy = -r; dy <= r; ++dy) {
    int dx = static_cast<int>(std::sqrt(float(r * r - dy * dy)));
    fill(cx - dx, cy + dy, 2 * dx + 1, 1, c);
  }
}

void ring(int cx, int cy, int r_out, int r_in, uint16_t c) {
  for (int dy = -r_out; dy <= r_out; ++dy)
    for (int dx = -r_out; dx <= r_out; ++dx) {
      int d2 = dx * dx + dy * dy;
      if (d2 <= r_out * r_out && d2 >= r_in * r_in) {
        int x = cx + dx, y = cy + dy;
        if (x >= 0 && x < W && y >= 0 && y < H) g_fb[y * W + x] = c;
      }
    }
}

void text(int x, int y, const char* s, int scale, uint16_t c) {
  for (; *s; ++s, x += 8 * scale) {
    const uint8_t* g = font8x8_basic[static_cast<uint8_t>(*s) & 0x7F];
    for (int r = 0; r < 8; ++r)
      for (int b = 0; b < 8; ++b)
        if (g[r] & (1u << b)) fill(x + b * scale, y + r * scale, scale, scale, c);
  }
}

// ---------------------------------------------------------------- touch (FT6336U over I2C0)
int g_touch_addr = -1;
uint32_t g_touches = 0;

void touch_init() {
  i2c_init(i2c0, 400'000);
  gpio_set_function(pins::kTouchSda, GPIO_FUNC_I2C);
  gpio_set_function(pins::kTouchScl, GPIO_FUNC_I2C);
  gpio_pull_up(pins::kTouchSda);
  gpio_pull_up(pins::kTouchScl);
  gpio_init(pins::kTouchInt);
  gpio_set_dir(pins::kTouchInt, GPIO_IN);
  gpio_pull_up(pins::kTouchInt);
  gpio_init(pins::kTouchRst);
  gpio_set_dir(pins::kTouchRst, GPIO_OUT);
  gpio_put(pins::kTouchRst, 0);
  sleep_ms(10);
  gpio_put(pins::kTouchRst, 1);
  sleep_ms(300);
}

void touch_scan() {
  g_touch_addr = -1;
  printf("i2c scan:");
  for (int a = 0x08; a < 0x78; ++a) {
    uint8_t rx;
    if (i2c_read_timeout_us(i2c0, a, &rx, 1, false, 3000) >= 0) {
      printf(" 0x%02x", a);
      if (g_touch_addr < 0 || a == 0x38) g_touch_addr = a;
    }
  }
  printf(g_touch_addr < 0 ? " nothing found\n" : "\n");
}

// Returns true with screen coordinates while a finger is down.
bool touch_read(int& sx, int& sy, int& rawx, int& rawy) {
  if (g_touch_addr < 0) return false;
  uint8_t reg = 0x02, b[5];
  if (i2c_write_timeout_us(i2c0, g_touch_addr, &reg, 1, true, 3000) != 1) return false;
  if (i2c_read_timeout_us(i2c0, g_touch_addr, b, 5, false, 3000) != 5) return false;
  int n = b[0] & 0x0F;
  if (n < 1 || n > 2) return false;
  rawx = ((b[1] & 0x0F) << 8) | b[2];  // panel's own portrait axes: 0..319
  rawy = ((b[3] & 0x0F) << 8) | b[4];  //                           0..479
  int x = g_tswap ? rawy : rawx, y = g_tswap ? rawx : rawy;
  if (g_tfx) x = W - 1 - x;
  if (g_tfy) y = H - 1 - y;
  sx = x < 0 ? 0 : (x >= W ? W - 1 : x);
  sy = y < 0 ? 0 : (y >= H ? H - 1 : y);
  return true;
}

// ---------------------------------------------------------------- radar (LD2450 over UART1, IRQ)
constexpr uint32_t kRxSize = 2048;
volatile uint8_t g_rxbuf[kRxSize];
volatile uint32_t g_rx_head = 0, g_rx_tail = 0, g_rx_over = 0, g_rx_bytes = 0;

void on_uart1() {
  while (uart_is_readable(uart1)) {
    uint8_t b = static_cast<uint8_t>(uart_get_hw(uart1)->dr);
    uint32_t next = (g_rx_head + 1) % kRxSize;
    if (next == g_rx_tail) {
      ++g_rx_over;
    } else {
      g_rxbuf[g_rx_head] = b;
      g_rx_head = next;
    }
    ++g_rx_bytes;
  }
}

void radar_init() {
  uart_init(uart1, 256000);
  gpio_set_function(pins::kRadarTx, GPIO_FUNC_UART);
  gpio_set_function(pins::kRadarRx, GPIO_FUNC_UART);
  uart_set_format(uart1, 8, 1, UART_PARITY_NONE);
  uart_set_hw_flow(uart1, false, false);
  uart_set_fifo_enabled(uart1, true);
  irq_set_exclusive_handler(UART1_IRQ, on_uart1);
  irq_set_enabled(UART1_IRQ, true);
  uart_set_irq_enables(uart1, true, false);
}


// Count signal edges on both radar wires (as plain inputs) for half a second,
// to see which wire the radar is talking on.
void radar_probe() {
  uart_set_irq_enables(uart1, false, false);
  for (unsigned p : {pins::kRadarTx, pins::kRadarRx}) {
    gpio_init(p);
    gpio_set_dir(p, GPIO_IN);
    gpio_pull_up(p);
  }
  sleep_ms(5);
  uint32_t edges[2] = {0, 0};
  bool last[2] = {gpio_get(pins::kRadarTx), gpio_get(pins::kRadarRx)};
  bool idle[2] = {last[0], last[1]};
  absolute_time_t end = make_timeout_time_ms(500);
  while (!time_reached(end)) {
    bool v[2] = {gpio_get(pins::kRadarTx), gpio_get(pins::kRadarRx)};
    for (int i = 0; i < 2; ++i)
      if (v[i] != last[i]) { ++edges[i]; last[i] = v[i]; }
  }
  printf("probe: GP8 idle=%d edges=%lu | GP9 idle=%d edges=%lu\n", idle[0], (unsigned long)edges[0],
         idle[1], (unsigned long)edges[1]);
  for (unsigned p : {pins::kRadarTx, pins::kRadarRx}) gpio_disable_pulls(p);
  gpio_set_function(pins::kRadarTx, GPIO_FUNC_UART);
  gpio_set_function(pins::kRadarRx, GPIO_FUNC_UART);
  uart_set_irq_enables(uart1, true, false);
}

rma4::Ld2450Parser g_parser;
rma4::RadarFrame g_frame;
uint32_t g_frame_at = 0, g_seen_at = 0;

bool radar_poll() {
  bool got = false;
  while (g_rx_tail != g_rx_head) {
    uint8_t b = g_rxbuf[g_rx_tail];
    g_rx_tail = (g_rx_tail + 1) % kRxSize;
    rma4::RadarFrame f;
    if (g_parser.feed(b, f)) {
      g_frame = f;
      g_frame_at = now_ms();
      got = true;
    }
  }
  if (got)
    for (const auto& t : g_frame.t)
      if (t.present) g_seen_at = g_frame_at;
  return got;
}

int people() {
  if (now_ms() - g_frame_at > 1500) return 0;
  int n = 0;
  for (const auto& t : g_frame.t) n += t.present ? 1 : 0;
  return n;
}

// Lateral position as the person in front of the screen sees it.
float lateral(const rma4::Target& t) { return g_mirror ? -t.x_mm : t.x_mm; }

// ---------------------------------------------------------------- screens
void test_pattern() {
  const uint16_t c[6] = {RED, GREEN, BLUE, WHITE, YELLOW, BLACK};
  const char* name[6] = {"RED", "GREEN", "BLUE", "WHITE", "YELLOW", "BLACK"};
  for (int i = 0; i < 6; ++i) {
    fill(i * 80, 0, 80, H, c[i]);
    uint16_t ink = (i == 3 || i == 4) ? BLACK : WHITE;
    text(i * 80 + (80 - 8 * int(strlen(name[i]))) / 2, 150, name[i], 1, ink);
  }
  text(8, 8, "TOP LEFT", 2, BLACK);
  push(0, 0, W, H);
}

constexpr int kBarH = 26;
constexpr int kEyesW = 200;
constexpr int kOx = 340, kOy = 308;  // radar position on screen
constexpr float kPxPerMm = 160.0f / 6000.0f;

uint32_t g_fps = 0;  // radar frames in the last second

void draw_bar() {
  fill(0, 0, W, kBarH, BAR);
  text(6, 5, "DESK BUDDY", 2, WHITE);
  bool radar_ok = now_ms() - g_frame_at < 1500;
  char s[24];
  snprintf(s, sizeof s, radar_ok ? "RADAR %2lu/s" : "RADAR --", (unsigned long)g_fps);
  text(190, 5, s, 2, radar_ok ? GREEN : RED);
  text(370, 5, g_touch_addr >= 0 ? "TOUCH OK" : "TOUCH --", 2, g_touch_addr >= 0 ? GREEN : RED);
}

uint32_t g_blink_at = 0;
float g_px = 0, g_py = 0;  // smoothed pupil offset

void draw_eyes(uint32_t t) {
  fill(0, kBarH, kEyesW, H - kBarH, BG);
  int n = people();
  const rma4::Target* near = nullptr;
  for (const auto& tg : g_frame.t)
    if (n && tg.present && (!near || tg.y_mm < near->y_mm)) near = &tg;
  bool asleep = g_seen_at == 0 || t - g_seen_at > 60'000;
  float want_x = 0, want_y = 0;
  if (near) {
    float ang = std::atan2(lateral(*near), float(near->y_mm > 1 ? near->y_mm : 1));
    want_x = ang / 1.05f;
    want_x = want_x < -1 ? -1 : (want_x > 1 ? 1 : want_x);
    float close = (2500.0f - float(near->y_mm)) / 2500.0f;
    want_y = close < 0 ? 0 : (close > 1 ? 1 : close);
  }
  g_px += (want_x * 20 - g_px) * 0.35f;
  g_py += (want_y * 10 - g_py) * 0.35f;
  if (t > g_blink_at + 150 && get_rand_32() % 90 == 0) g_blink_at = t;
  bool blink = t - g_blink_at < 150;
  const int cy = 150, r = 40;
  for (int cx : {55, 145}) {
    if (asleep || blink) {
      fill(cx - r, cy - 3, 2 * r, 6, WHITE);
    } else {
      disc(cx, cy, r, WHITE);
      disc(cx + int(g_px), cy + int(g_py), 17, BLACK);
      disc(cx + int(g_px) + 6, cy + int(g_py) - 6, 4, WHITE);
    }
  }
  // Smile: the bottom part of a ring.
  for (int dy = 0; dy <= 45; ++dy)
    for (int dx = -45; dx <= 45; ++dx) {
      int d2 = dx * dx + dy * dy;
      if (dy > 22 && d2 <= 45 * 45 && d2 >= 40 * 40) g_fb[(195 + dy) * W + 100 + dx] = WHITE;
    }
  if (asleep) {
    text(120, 95, "z", 2, DIM);
    text(140, 80, "z", 2, DIM);
    text(160, 65, "z", 2, DIM);
  }
  char s[24];
  if (n == 0) snprintf(s, sizeof s, "nobody here");
  else snprintf(s, sizeof s, n == 1 ? "I see you!" : "I see %d of you", n);
  text((kEyesW - 16 * int(strlen(s))) / 2 > 0 ? (kEyesW - 16 * int(strlen(s))) / 2 : 0, 280, s,
       strlen(s) > 12 ? 1 : 2, WHITE);
}

void draw_radar() {
  fill(kEyesW, kBarH, W - kEyesW, H - kBarH, BG);
  // Wedge (±60°) with rings at 2, 4 and 6 m.
  const int rr[3] = {53, 107, 160};
  for (int y = kOy - 162; y <= kOy; ++y)
    for (int x = kEyesW; x < W; ++x) {
      int dx = x - kOx, dy = kOy - y;
      if (dx * dx * 1000 > 3 * 1000 * dy * dy) continue;  // outside ±60° (tan²60° = 3)
      int d2 = dx * dx + dy * dy;
      if (d2 > 161 * 161) continue;
      uint16_t c = WEDGE;
      for (int k : rr)
        if (d2 >= (k - 1) * (k - 1) && d2 <= k * k) c = RING;
      g_fb[y * W + x] = c;
    }
  text(kOx + 4, kOy - 53 - 2, "2m", 1, DIM);
  text(kOx + 4, kOy - 107 - 2, "4m", 1, DIM);
  text(kOx + 4, kOy - 160 - 2, "6m", 1, DIM);
  disc(kOx, kOy, 5, GREY);
  bool fresh = now_ms() - g_frame_at < 1500;
  for (int i = 0; i < 3; ++i) {
    const auto& t = g_frame.t[i];
    char s[40];
    if (fresh && t.present) {
      int x = kOx + int(lateral(t) * kPxPerMm), y = kOy - int(t.y_mm * kPxPerMm);
      disc(x, y, 8, kDot[i]);
      snprintf(s, sizeof s, "%d  %+.1fm side  %.1fm out", i + 1, lateral(t) / 1000.0f,
               t.y_mm / 1000.0f);
      text(kEyesW + 8, kBarH + 8 + i * 14, s, 1, kDot[i]);
    } else {
      snprintf(s, sizeof s, "%d  -", i + 1);
      text(kEyesW + 8, kBarH + 8 + i * 14, s, 1, GREY);
    }
  }
}

// ---------------------------------------------------------------- serial commands
char g_line[48];
int g_line_n = 0;
bool g_redraw_all = false;

void command(char* s) {
  int a, b, c;
  if (sscanf(s, "inv %d", &a) == 1) g_invert = a != 0;
  else if (sscanf(s, "mad %x", &a) == 1) g_madctl = uint8_t(a);
  else if (sscanf(s, "tmap %d %d %d", &a, &b, &c) == 3) { g_tswap = a; g_tfx = b; g_tfy = c; }
  else if (strcmp(s, "mirror") == 0) g_mirror = !g_mirror;
  else if (strcmp(s, "mute") == 0) g_mute = !g_mute;
  else if (strcmp(s, "scan") == 0) touch_scan();
  else if (strcmp(s, "probe") == 0) { radar_probe(); return; }
  else if (strcmp(s, "pattern") == 0) { lcd_apply_orientation(); test_pattern(); sleep_ms(3000); }
  else {
    printf("commands: inv 0|1, mad <hex>, tmap <swap> <flipx> <flipy>, mirror, mute, scan, probe, pattern\n");
    return;
  }
  lcd_apply_orientation();
  g_redraw_all = true;
  printf("ok: mad=%02x inv=%d tmap=%d %d %d mirror=%d mute=%d\n", g_madctl, g_invert, g_tswap, g_tfx,
         g_tfy, g_mirror, g_mute);
}

void serial_poll() {
  int ch;
  while ((ch = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
    if (ch == '\r' || ch == '\n') {
      if (g_line_n) {
        g_line[g_line_n] = 0;
        command(g_line);
        g_line_n = 0;
      }
    } else if (g_line_n < int(sizeof g_line) - 1) {
      g_line[g_line_n++] = char(ch);
    }
  }
}

}  // namespace

int main() {
  buzzer_init();  // first: the buzzer pin must never float high
  led_init();
  led_set(0, 0, 12000);
  stdio_init_all();
  backlight_init(85);
  lcd_init();
  test_pattern();
  touch_init();
  radar_init();
  sleep_ms(1500);  // give USB serial time to attach before the scan prints
  printf("\ndesk buddy bring-up %s\n", RMA_FW_VERSION);
  touch_scan();
  sleep_ms(1500);
  play({{880, 90}, {1320, 90}, {1760, 140}});

  bool was_down = false, ring_shown = false;
  int tx = 0, ty = 0;
  uint32_t ring_until = 0, next_frame = 0, next_bar = 0, next_log = 0, frames_last = 0;
  g_redraw_all = true;

  while (true) {
    uint32_t t = now_ms();
    sound_tick(t);
    serial_poll();
    bool radar_new = radar_poll();

    int sx, sy, rx, ry;
    bool down = touch_read(sx, sy, rx, ry);
    if (down) {
      tx = sx;
      ty = sy;
      ring_until = t + 600;
      if (!was_down) {
        ++g_touches;
        play({{2200, 35}});
        printf("touch raw=(%d,%d) screen=(%d,%d)\n", rx, ry, sx, sy);
      }
    }
    was_down = down;

    if (t >= next_bar) {
      next_bar = t + 1000;
      g_fps = g_parser.frames() - frames_last;
      frames_last = g_parser.frames();
    }
    int n = people();
    if (n) led_set(0, 30000, 0);
    else led_set(0, 0, 6000);

    if (t >= next_frame) {
      next_frame = t + 40;
      draw_bar();
      draw_eyes(t);
      draw_radar();
      bool ring_now = t < ring_until;
      if (ring_now) {
        ring(tx, ty, 26, 20, YELLOW);
        disc(tx, ty, 4, YELLOW);
      }
      if (g_redraw_all || ring_now || ring_shown) {
        push(0, 0, W, H);
        g_redraw_all = false;
      } else {
        push(0, 60, kEyesW, H - 60);
        if (radar_new) push(kEyesW, kBarH, W - kEyesW, H - kBarH);
        if (t + 40 >= next_bar) push(0, 0, W, kBarH);
      }
      ring_shown = ring_now;
    }

    if (t >= next_log) {
      next_log = t + 2000;
      printf("radar %lu/s bytes=%lu dropped=%lu over=%lu | touch 0x%02x taps=%lu | ",
             (unsigned long)g_fps, (unsigned long)g_rx_bytes, (unsigned long)g_parser.dropped_bytes(),
             (unsigned long)g_rx_over, g_touch_addr < 0 ? 0 : g_touch_addr, (unsigned long)g_touches);
      for (int i = 0; i < 3; ++i) {
        const auto& tg = g_frame.t[i];
        if (tg.present && t - g_frame_at < 1500) printf("%d:(%d,%d) ", i + 1, tg.x_mm, tg.y_mm);
      }
      printf("\n");
    }
  }
}
