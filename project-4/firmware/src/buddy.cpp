// Desk buddy screen: ST7796U display, FT6336U touch and LD2450 radar.
// Draws eyes that follow the nearest person, a top-down radar with a dot per
// person, and a ring wherever you touch. The top bar takes the meeting-state
// colour. main.cpp owns Wi-Fi, the meeting alerts, the RGB LED and buzzer.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "font8x8_basic.h"
#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/i2c.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "hardware/uart.h"
#include "hardware/watchdog.h"
#include "pico/flash.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#include "buddy.hpp"
#include "pins.hpp"
#include "rma4/ld2450.hpp"
#include "rma4/tracker.hpp"

namespace {

constexpr int W = 480, H = 320;
uint32_t now_ms() { return to_ms_since_boot(get_absolute_time()); }

// ---------------------------------------------------------------- settings changeable over serial
uint8_t g_madctl = 0xE8;  // landscape, turned 180° (Kyle mounts the screen upside down) + BGR
bool g_invert = true;     // IPS panels usually need colour inversion on
bool g_tswap = true, g_tfx = true, g_tfy = true;  // touch -> screen mapping
// Affine touch calibration from !cal; when on, it replaces the swap/flip mapping.
// Defaults measured on Kyle's screen with !cal (2026-11-30).
float g_tcal[6] = {0.0029f, -1.0011f, 476.4f, 1.1304f, -0.0005f, -23.6f};
bool g_tcal_on = true;
bool g_mirror = true;  // draw the radar as a mirror: walk right, dot goes right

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
  // 15 MHz, not 30: after the LEGO rebuild stretched the jumpers, 30 MHz updates stopped
  // reaching the glass (the frame buffer was right, the panel kept old pictures).
  spi_init(spi0, 15'000'000);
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
  // The maker's ST7796S IPS sequence for this module (lcdwiki MSP3526, ST7796_Init.txt).
  lcd_cmd_bytes(0x3A, {0x55});  // 16-bit colour
  lcd_cmd_bytes(0xF0, {0xC3});  // unlock command set 2
  lcd_cmd_bytes(0xF0, {0x96});
  lcd_cmd_bytes(0xB4, {0x02});  // 2-dot inversion
  lcd_cmd_bytes(0xB7, {0xC6});
  lcd_cmd_bytes(0xC0, {0xC0, 0x00});
  lcd_cmd_bytes(0xC1, {0x13});
  lcd_cmd_bytes(0xC2, {0xA7});
  lcd_cmd_bytes(0xC5, {0x21});  // VCOM
  lcd_cmd_bytes(0xE8, {0x40, 0x8A, 0x1B, 0x1B, 0x23, 0x0A, 0xAC, 0x33});
  lcd_cmd_bytes(0xE0, {0xD2, 0x05, 0x08, 0x06, 0x05, 0x02, 0x2A, 0x44, 0x46, 0x39, 0x15, 0x15, 0x2D, 0x32});
  lcd_cmd_bytes(0xE1, {0x96, 0x08, 0x0C, 0x09, 0x09, 0x25, 0x2E, 0x43, 0x42, 0x35, 0x11, 0x11, 0x28, 0x2E});
  lcd_cmd_bytes(0xF0, {0x3C});  // lock again
  lcd_cmd_bytes(0xF0, {0x69});
  sleep_ms(120);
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
  // On Kyle's panel a window that starts away from column 0 never reaches the glass (the
  // mini radar at x=200 stayed frozen while x=0 pushes worked). Always start at column 0.
  w += x;
  x = 0;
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

// ---------------------------------------------------------------- touch (FT6336U over I2C1)
int g_touch_addr = -1;
uint32_t g_touches = 0;

void touch_init() {
  i2c_init(i2c1, 100'000);  // slow: the module's pull-ups are weak
  gpio_set_function(pins::kTouchSda, GPIO_FUNC_I2C);
  gpio_set_function(pins::kTouchScl, GPIO_FUNC_I2C);
  gpio_pull_up(pins::kTouchSda);
  gpio_pull_up(pins::kTouchScl);
  // Long jumpers: soft, slow edges so the clock doesn't ring.
  for (unsigned p : {pins::kTouchSda, pins::kTouchScl}) {
    gpio_set_slew_rate(p, GPIO_SLEW_RATE_SLOW);
    gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_2MA);
  }
  gpio_init(pins::kTouchInt);
  gpio_set_dir(pins::kTouchInt, GPIO_IN);
  gpio_pull_up(pins::kTouchInt);
  gpio_init(pins::kTouchRst);
  gpio_set_dir(pins::kTouchRst, GPIO_OUT);
  gpio_put(pins::kTouchRst, 0);
  sleep_ms(10);
  gpio_put(pins::kTouchRst, 1);
  sleep_ms(400);  // the chip ignores the bus for a while after reset
}

void touch_scan() {
  g_touch_addr = -1;
  printf("i2c scan:");
  for (int a = 0x08; a < 0x78; ++a) {
    uint8_t rx;
    if (i2c_read_timeout_us(i2c1, a, &rx, 1, false, 3000) >= 0) {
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
  if (i2c_write_timeout_us(i2c1, g_touch_addr, &reg, 1, true, 3000) != 1) return false;
  if (i2c_read_timeout_us(i2c1, g_touch_addr, b, 5, false, 3000) != 5) return false;
  int n = b[0] & 0x0F;
  if (n < 1 || n > 2) return false;
  rawx = ((b[1] & 0x0F) << 8) | b[2];  // panel's own portrait axes: 0..319
  rawy = ((b[3] & 0x0F) << 8) | b[4];  //                           0..479
  int x, y;
  if (g_tcal_on) {
    x = int(g_tcal[0] * rawx + g_tcal[1] * rawy + g_tcal[2] + 0.5f);
    y = int(g_tcal[3] * rawx + g_tcal[4] * rawy + g_tcal[5] + 0.5f);
  } else {
    x = g_tswap ? rawy : rawx;
    y = g_tswap ? rawx : rawy;
    if (g_tfx) x = W - 1 - x;
    if (g_tfy) y = H - 1 - y;
  }
  sx = x < 0 ? 0 : (x >= W ? W - 1 : x);
  sy = y < 0 ? 0 : (y >= H ? H - 1 : y);
  return true;
}

// ---------------------------------------------------------------- radar (LD2450 over UART1, IRQ)
constexpr uint32_t kRxSize = 2048;
volatile uint8_t g_rxbuf[kRxSize];
volatile uint32_t g_rx_head = 0, g_rx_tail = 0, g_rx_over = 0, g_rx_bytes = 0;

void on_uart0() {
  while (uart_is_readable(uart0)) {
    uint8_t b = static_cast<uint8_t>(uart_get_hw(uart0)->dr);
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
  uart_init(uart0, 256000);
  gpio_set_function(pins::kRadarTx, GPIO_FUNC_UART);
  gpio_set_function(pins::kRadarRx, GPIO_FUNC_UART);
  uart_set_format(uart0, 8, 1, UART_PARITY_NONE);
  uart_set_hw_flow(uart0, false, false);
  uart_set_fifo_enabled(uart0, true);
  irq_set_exclusive_handler(UART0_IRQ, on_uart0);
  irq_set_enabled(UART0_IRQ, true);
  uart_set_irq_enables(uart0, true, false);
}


// Count signal edges on both radar wires (as plain inputs) for half a second,
// to see which wire the radar is talking on.
void radar_probe() {
  uart_set_irq_enables(uart0, false, false);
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
    watchdog_update();  // 500 ms here would otherwise trip the 500 ms watchdog
  }
  printf("probe: GP0 idle=%d edges=%lu | GP1 idle=%d edges=%lu\n", idle[0], (unsigned long)edges[0],
         idle[1], (unsigned long)edges[1]);
  // A line that follows a pull-down is floating: nothing is driving it.
  for (unsigned p : {pins::kRadarTx, pins::kRadarRx}) gpio_pull_down(p);
  sleep_ms(5);
  printf("probe: with pull-down GP0=%d GP1=%d (0 = floating, 1 = driven high)\n",
         gpio_get(pins::kRadarTx), gpio_get(pins::kRadarRx));
  for (unsigned p : {pins::kRadarTx, pins::kRadarRx}) gpio_disable_pulls(p);
  gpio_set_function(pins::kRadarTx, GPIO_FUNC_UART);
  gpio_set_function(pins::kRadarRx, GPIO_FUNC_UART);
  uart_set_irq_enables(uart0, true, false);
}

rma4::Ld2450Parser g_parser;
rma4::RadarFrame g_frame;      // what the views use: capped by distance, steady targets only
rma4::RadarFrame g_frame_raw;  // exactly what the radar sent (for the raw view)

// Setting: ignore anything farther than this. Bounded 0.5 to 6 m in 0.5 m steps.
constexpr int kMaxMin = 500, kMaxMax = 6000, kMaxStep = 500;
rma4::Tracker g_tracker;
int& g_max_mm = g_tracker.max_mm;
uint32_t g_frame_at = 0, g_seen_at = 0;

uint8_t g_win[30], g_raw_pending[30];  // rolling window of the last 30 bytes
bool g_rlog = false;  // "!rlog 1": print every radar frame over USB for the laptop's recorder

bool radar_poll() {
  bool got = false;
  while (g_rx_tail != g_rx_head) {
    uint8_t b = g_rxbuf[g_rx_tail];
    g_rx_tail = (g_rx_tail + 1) % kRxSize;
    rma4::RadarFrame f;
    memmove(g_win, g_win + 1, sizeof g_win - 1);
    g_win[sizeof g_win - 1] = b;
    if (g_parser.feed(b, f)) {
      memcpy(g_raw_pending, g_win, sizeof g_win);
      g_frame_raw = f;
      g_frame = g_tracker.update(f);
      g_frame_at = now_ms();
      got = true;
      if (g_rlog) {  // "R <pico ms> x,y,v x,y,v x,y,v": mm, mm, cm/s as the radar sent them; "-" = empty
        printf("R %lu", (unsigned long)g_frame_at);
        for (const auto& tg : f.t) {
          if (tg.present) printf(" %d,%d,%d", tg.x_mm, tg.y_mm, tg.speed_cms);
          else printf(" -");
        }
        printf("\n");
      }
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
void test_pattern(bool reverse = false) {
  const uint16_t c0[6] = {RED, GREEN, BLUE, WHITE, YELLOW, BLACK};
  const char* n0[6] = {"RED", "GREEN", "BLUE", "WHITE", "YELLOW", "BLACK"};
  uint16_t c[6];
  const char* name[6];
  for (int i = 0; i < 6; ++i) {
    c[i] = c0[reverse ? 5 - i : i];
    name[i] = n0[reverse ? 5 - i : i];
  }
  for (int i = 0; i < 6; ++i) {
    fill(i * 80, 0, 80, H, c[i]);
    uint16_t ink = (i == 3 || i == 4) ? BLACK : WHITE;
    text(i * 80 + (80 - 8 * int(strlen(name[i]))) / 2, 150, name[i], 1, ink);
  }
  text(8, 8, "TOP LEFT", 2, BLACK);
  push(0, 0, W, H);
}

constexpr int kBarH = 0;  // the old title bar is gone; views start at the top
constexpr int kEyesW = 200;

uint32_t g_fps = 0;  // radar frames in the last second

uint16_t g_bar = BAR;  // meeting-state colour, set by main

// Meeting alerts: a dot in the top-left corner in the light's colour (dim ring when quiet).
constexpr int kDotX = 10, kDotY = 10, kDotR = 7, kDotBox = 20;
bool g_dot_on = true;  // setting: show the meeting dot
void draw_meeting_dot() {
  if (!g_dot_on) return;
  fill(0, 0, kDotBox, kDotBox, BG);
  if (g_bar == BAR) {  // quiet: a faint ring
    disc(kDotX, kDotY, kDotR, rgb(50, 56, 72));
    disc(kDotX, kDotY, kDotR - 2, BG);
  } else {
    disc(kDotX, kDotY, kDotR, g_bar);
  }
}

uint32_t g_blink_at = 0;
uint32_t g_dbg_frames = 0, g_dbg_rpush = 0, g_dbg_blinks = 0, g_dbg_asleep = 0;
float g_px = 0, g_py = 0;  // smoothed pupil offset

bool g_eyes_full = true;  // setting: eyes fill the screen (no mini radar)
int g_face_key = -1;       // changes when the face needs a full repaint (sleep, words)
constexpr uint32_t kDrowsyMs = 2000;  // nobody seen for this long: lids start to droop
constexpr uint32_t kSleepMs = 6000;   // ...and by now they are shut (zzz)
constexpr uint32_t kReturnMs = 1000;  // lost someone: the pupils glide home over this long

// Draws the face into x 0..w. Returns the band that changes every frame (the eyes) in
// band_y / band_h; when the rest of the face changes too, g_face_key changes.
int g_mouth = 0;           // "!mouth N": how open the mouth is, 0-100, while the laptop talks
uint32_t g_mouth_at = 0;  // when the last !mouth arrived

void draw_eyes(uint32_t t, int w, int& band_y, int& band_h) {
  fill(0, kBarH, w, H - kBarH, BG);
  const bool full = w > kEyesW;
  const float k = full ? 1.6f : 1.0f;
  const int r = int(40 * k), cy = full ? 140 : 150;
  const int ex[2] = {full ? w * 3 / 10 : 55, full ? w * 7 / 10 : 145};
  int n = people();
  const rma4::Target* near = nullptr;
  for (const auto& tg : g_frame.t)
    if (n && tg.present && (!near || tg.y_mm < near->y_mm)) near = &tg;
  // Signed difference: g_seen_at can be a little later than t.
  const int32_t since = g_seen_at == 0 ? INT32_MAX : int32_t(t - g_seen_at);
  bool asleep = since >= int32_t(kSleepMs);
  float want_x = 0, want_y = 0;
  if (near) {
    float ang = std::atan2(lateral(*near), float(near->y_mm > 1 ? near->y_mm : 1));
    want_x = ang / 1.05f;
    want_x = want_x < -1 ? -1 : (want_x > 1 ? 1 : want_x);
    float close = (2500.0f - float(near->y_mm)) / 2500.0f;
    want_y = close < 0 ? 0 : (close > 1 ? 1 : close);
  }
  // Ease toward the target over about 0.2 s, by elapsed time rather than per frame, so the
  // glide stays smooth whatever the frame rate.
  static uint32_t last_t = 0;
  float dt = (t - last_t) / 1000.0f;
  last_t = t;
  float a = 1.0f - std::exp(-(dt > 0.2f ? 0.2f : dt) / 0.2f);
  auto smooth = [](float u) { u = u < 0 ? 0 : (u > 1 ? 1 : u); return u * u * (3 - 2 * u); };
  static bool tracking = false;
  static float lost_x = 0, lost_y = 0;
  static uint32_t lost_at = 0;
  if (near) {
    tracking = true;
    g_px += (want_x * 20 - g_px) * a;
    g_py += (want_y * 10 - g_py) * a;
  } else {
    // Lost them: glide home from where the eyes were, slow-fast-slow, over kReturnMs.
    if (tracking) tracking = false, lost_x = g_px, lost_y = g_py, lost_at = t;
    float e = 1.0f - smooth(float(t - lost_at) / kReturnMs);
    g_px = lost_x * e, g_py = lost_y * e;
  }
  // How open the eyes are, 1 = wide. Drowsy from kDrowsyMs, shut at kSleepMs. Seeing
  // someone again plays that backwards: the lids open over half a second, slow-fast-slow.
  static float open = 0, wake_from = 0;
  static uint32_t wake_at = 0;
  static bool waking = false;
  float want_open = 1.0f - smooth(float(since - int32_t(kDrowsyMs)) / (kSleepMs - kDrowsyMs));
  if (since == INT32_MAX) want_open = 0;
  if (want_open > open + 0.01f && !waking) waking = true, wake_from = open, wake_at = t;
  if (waking && want_open > open - 0.01f) {
    float u = float(t - wake_at) / 500.0f;
    open = wake_from + (want_open - wake_from) * smooth(u);
    if (u >= 1) waking = false;
  } else {
    waking = false;
    open = want_open;
  }
  // Blink on a clock, not per frame (the frame rate varies): every 20-40 s, ~30 s on average.
  static uint32_t next_blink = 20000;
  if (int32_t(t - next_blink) >= 0) {
    g_blink_at = t, ++g_dbg_blinks;
    next_blink = t + 20000 + get_rand_32() % 20000;
  }
  if (asleep) ++g_dbg_asleep;
  bool blink = t - g_blink_at < 100;
  const float o = blink ? 0.0f : open;
  // Lids: keep the rows within hh of the middle, so the circle collapses from top and bottom
  // into a slit. Sleepy pupils sink a little.
  const int hh = 3 + int((r - 3) * o);
  for (int cx : ex) {
    int px = cx + int(g_px * k), py = cy + int(g_py * k) + int((1.0f - o) * 8 * k);
    disc(cx, cy, r, WHITE);
    if (hh > 8) {  // nearly shut: a clean white slit, no pupil peeking through
      disc(px, py, int(17 * k), BLACK);
      disc(px + int(6 * k), py - int(6 * k), int(4 * k), WHITE);
    }
    if (hh < r) {
      fill(cx - r - 1, cy - r - 1, 2 * r + 3, r + 1 - hh, BG);  // top lid
      fill(cx - r - 1, cy + hh, 2 * r + 3, r + 2 - hh, BG);     // bottom lid
      if (hh > 4) {  // a soft lid edge where the cut crosses the eye
        int cw = int(std::sqrt(float(r * r - hh * hh)));
        fill(cx - cw, cy - hh, 2 * cw + 1, 2, rgb(170, 176, 190));
        fill(cx - cw, cy + hh - 2, 2 * cw + 1, 2, rgb(170, 176, 190));
      }
    }
  }
  // Smile: the bottom of an ellipse ring. Asleep it is small and shallow; it broadens and
  // deepens as the eyes open (follows the lids, not blinks).
  const int sr = int(45 * k), scx = w / 2, scy = full ? 190 : 195;
  const int A = int(sr * (0.45f + 0.55f * open)), B = int(sr * (0.25f + 0.75f * open));
  const int sw = int(k * (3.0f + 2.0f * open)) + 1;
  const int sy0 = scy + sr / 2 - B / 2;  // keep the top of the smile where it was
  // Talking ("!mouth N" from the laptop while it speaks): an open mouth whose height follows
  // the loudness. Opens fast, closes over ~80 ms, and shuts if the laptop goes quiet.
  static float mouth = 0;
  float mouth_want = int32_t(t - g_mouth_at) < 250 ? g_mouth / 100.0f : 0.0f;
  mouth += (mouth_want - mouth) * (mouth_want > mouth ? 0.8f : 1.0f - std::exp(-dt / 0.08f));
  if (mouth > 0.03f) {
    const int ha = int(sr * 0.6f), hb = int(sr * (0.12f + 0.38f * mouth)), mcy = scy + sr / 2;
    const float ia = float(ha - sw), ib = float(hb - sw);
    for (int dy = -hb; dy <= hb; ++dy)
      for (int dx = -ha; dx <= ha; ++dx) {
        float o2 = float(dx * dx) / (ha * ha) + float(dy * dy) / (hb * hb);
        if (o2 > 1.0f) continue;
        float i2 = ib > 0 ? float(dx * dx) / (ia * ia) + float(dy * dy) / (ib * ib) : 2;
        g_fb[(mcy + dy) * W + scx + dx] = i2 >= 1.0f ? WHITE : rgb(110, 20, 35);
      }
  } else {
    for (int dy = B / 2; dy <= B; ++dy)
      for (int dx = -A; dx <= A; ++dx) {
        float o2 = float(dx * dx) / (A * A) + float(dy * dy) / (B * B);
        float ia = float(A - sw), ib = float(B - sw);
        float i2 = ia > 0 && ib > 0 ? float(dx * dx) / (ia * ia) + float(dy * dy) / (ib * ib) : 2;
        if (o2 <= 1.0f && i2 >= 1.0f) g_fb[(sy0 + dy) * W + scx + dx] = WHITE;
      }
  }
  // The zzz arrive one at a time, at 7, 8 and 9 seconds, then stay.
  const int nz = since < 7000 ? 0 : (since >= 9000 ? 3 : 1 + (since - 7000) / 1000);
  if (asleep)
    for (int i = 0; i < nz; ++i)
      text(ex[1] - int(25 * k) + int(20 * k) * i, cy - int(45 * k) - int(12 * k) * i, "z",
           full ? 3 : 2, DIM);
  band_y = cy - r - 2;
  band_h = 2 * r + 4;
  // The zzz sit above the eyes. Repaint their area with the eyes while asleep and for a second
  // after waking, rather than trusting one full-screen push to wipe them.
  static uint32_t zzz_until = 0, smile_until = 0;
  static float last_open = -1;
  if (asleep) zzz_until = t + 1000;
  if (std::fabs(open - last_open) > 0.001f) smile_until = t + 300;  // smile is changing
  if (mouth > 0.005f || mouth_want > 0) smile_until = t + 300;  // talking
  last_open = open;
  if (int32_t(smile_until - t) > 0) band_h = scy + sr + 4 - band_y;  // reach down to the smile
  if (int32_t(zzz_until - t) > 0) {
    int top = cy - int(45 * k) - int(12 * k) * 2 - 4;
    band_h += band_y - top;
    band_y = top;
  }
  g_face_key = (asleep ? 2 : 0) + (full ? 1 : 0);
}

// ---------------------------------------------------------------- views
// A sidebar on the right picks what fills the rest of the screen.
constexpr int kSideW = 48, kCW = W - kSideW;  // content width
// It shows kSideN buttons at a time between an up and a down arrow, which scroll the list.
constexpr int kArrH = 24, kSideN = 5;
constexpr int kBtnH = (H - kBarH - 2 * kArrH) / kSideN;
enum Mode { FACE, BIG, HEAT, GAME, GRAPH, RAW, SETTINGS, kModes };
int g_mode = FACE;
int g_side_top = 0;  // first mode button shown in the sidebar

void show_mode(int m) {  // switch view and scroll its button into sight
  g_mode = m;
  if (m < g_side_top) g_side_top = m;
  if (m >= g_side_top + kSideN) g_side_top = m - kSideN + 1;
}
bool g_radar_dirty = true;  // a radar frame arrived since the last redraw

// Radar scale: tap a radar view to cycle 1.5 m / 3 m / 6 m.
constexpr int kRangeMm[3] = {1500, 3000, 6000};
int g_range = 0;

struct Scope { int ox, oy, r; };  // radar position on screen, full-range radius in px
constexpr Scope kMini{316, 312, 128};
constexpr Scope kBig{kCW / 2, 314, 240};

void to_px(const Scope& s, float side_mm, float out_mm, int& x, int& y) {
  float k = float(s.r) / kRangeMm[g_range];
  x = s.ox + int(side_mm * k);
  y = s.oy - int(out_mm * k);
}

uint16_t dim(uint16_t c, int num, int den) {  // scale a colour toward black
  int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
  return uint16_t(((r * num / den) << 11) | ((g * num / den) << 5) | (b * num / den));
}

uint16_t heat_colour(float v) {  // 0..1: dark blue, blue, green, yellow, red
  v = v < 0 ? 0 : (v > 1 ? 1 : v);
  auto mix = [](int a, int b, float f) { return uint8_t(a + (b - a) * f); };
  if (v < 0.25f) { float f = v / 0.25f; return rgb(0, 0, mix(40, 255, f)); }
  if (v < 0.5f) { float f = (v - 0.25f) / 0.25f; return rgb(0, mix(0, 220, f), mix(255, 0, f)); }
  if (v < 0.75f) { float f = (v - 0.5f) / 0.25f; return rgb(mix(0, 255, f), mix(220, 230, f), 0); }
  float f = (v - 0.75f) / 0.25f;
  return rgb(255, mix(230, 0, f), 0);
}

void line(int x0, int y0, int x1, int y1, uint16_t c) {
  int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  int dy = -(y1 > y0 ? y1 - y0 : y0 - y1), sy = y0 < y1 ? 1 : -1, err = dx + dy;
  for (;;) {
    if (x0 >= 0 && x0 < W && y0 >= 0 && y0 < H) g_fb[y0 * W + x0] = c;
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

// History, recorded on every radar frame whatever is on screen.
constexpr int kTrail = 20;
struct Trail { int16_t x[kTrail], y[kTrail]; int n = 0, head = 0; };
Trail g_trail[3];  // lateral / out in mm
constexpr int kHist = 380;  // graph samples, about 30 s
constexpr int16_t kNone = INT16_MIN;
int16_t g_hs[3][kHist], g_ho[3][kHist];
int g_hh = 0;
constexpr int kCell = 8, kHx = kCW / kCell, kHy = (H - kBarH) / kCell;
float g_heat[kHy][kHx];

void heat_add(int cx, int cy, float v) {
  if (cx >= 0 && cx < kHx && cy >= 0 && cy < kHy) g_heat[cy][cx] += v;
}

void record_frame() {
  for (int i = 0; i < 3; ++i) {
    const auto& t = g_frame.t[i];
    Trail& tr = g_trail[i];
    if (t.present) {
      int16_t side = int16_t(lateral(t));
      tr.x[tr.head] = side;
      tr.y[tr.head] = t.y_mm;
      tr.head = (tr.head + 1) % kTrail;
      if (tr.n < kTrail) ++tr.n;
      g_hs[i][g_hh] = side;
      g_ho[i][g_hh] = t.y_mm;
      int x, y;
      to_px(kBig, side, t.y_mm, x, y);
      int cx = x / kCell, cy = (y - kBarH) / kCell;
      heat_add(cx, cy, 1.0f);
      heat_add(cx - 1, cy, 0.4f), heat_add(cx + 1, cy, 0.4f);
      heat_add(cx, cy - 1, 0.4f), heat_add(cx, cy + 1, 0.4f);
    } else {
      tr.n = 0;
      g_hs[i][g_hh] = g_ho[i][g_hh] = kNone;
    }
  }
  g_hh = (g_hh + 1) % kHist;
  g_radar_dirty = true;
}

// Background, wedge (±60°) and range rings. With fill = false only the rings are drawn.
void draw_scope(const Scope& s, int x0, int w, bool fill_wedge = true) {
  if (fill_wedge) fill(x0, kBarH, w, H - kBarH, BG);
  const int rr[3] = {s.r / 3, 2 * s.r / 3, s.r};
  for (int y = s.oy - s.r - 1; y <= s.oy && y < H; ++y) {
    if (y < kBarH) continue;
    for (int x = x0; x < x0 + w; ++x) {
      int dx = x - s.ox, dy = s.oy - y;
      if (dx * dx > 3 * dy * dy) continue;  // outside ±60° (tan²60° = 3)
      int d2 = dx * dx + dy * dy;
      if (d2 > (s.r + 1) * (s.r + 1)) continue;
      bool on_ring = false;
      for (int k : rr) on_ring |= d2 >= (k - 1) * (k - 1) && d2 <= k * k;
      if (on_ring) g_fb[y * W + x] = RING;
      else if (fill_wedge) g_fb[y * W + x] = WEDGE;
    }
  }
  for (int k = 0; k < 3; ++k) {
    char lbl[8];
    snprintf(lbl, sizeof lbl, "%.1fm", kRangeMm[g_range] * (k + 1) / 3000.0f);
    text(s.ox + 4, s.oy - rr[k] - 10, lbl, 1, DIM);
  }
  if (g_max_mm < kRangeMm[g_range]) {  // the max-distance setting, as a red arc
    int rc = s.r * g_max_mm / kRangeMm[g_range];
    for (int y = s.oy - rc - 1; y <= s.oy; ++y)
      for (int x = s.ox - rc; x <= s.ox + rc; ++x) {
        int dx = x - s.ox, dy = s.oy - y, d2 = dx * dx + dy * dy;
        if (y >= kBarH && x >= x0 && x < x0 + w && dx * dx <= 3 * dy * dy &&
            d2 >= (rc - 1) * (rc - 1) && d2 <= rc * rc)
          g_fb[y * W + x] = rgb(170, 50, 50);
      }
  }
  if (w > 300) text(x0 + w - 92, kBarH + 6, "tap to zoom", 1, DIM);  // big view only
  disc(s.ox, s.oy, 4, GREY);
}

// Trails, dots and a text line per target. Big adds a "how sure" bubble and a motion arrow.
void draw_targets(const Scope& s, int x0, int w, bool big) {
  bool fresh = now_ms() - g_frame_at < 1500;
  auto inside = [&](int x, int y, int m) {
    return x >= x0 + m && x < x0 + w - m && y >= kBarH + m && y < H - m;
  };
  for (int i = 0; i < 3; ++i) {
    const auto& t = g_frame.t[i];
    char str[48];
    if (!(fresh && t.present)) {
      snprintf(str, sizeof str, "%d  -", i + 1);
      text(x0 + 8, kBarH + 8 + i * 14, str, 1, GREY);
      continue;
    }
    const Trail& tr = g_trail[i];
    int px[kTrail], py[kTrail];
    for (int k = 0; k < tr.n; ++k) {  // oldest first, fading in
      int idx = (tr.head - tr.n + k + kTrail) % kTrail;
      to_px(s, tr.x[idx], tr.y[idx], px[k], py[k]);
      if (inside(px[k], py[k], 4)) disc(px[k], py[k], big ? 3 : 2, dim(kDot[i], k + 1, tr.n + 2));
    }
    int x, y;
    to_px(s, lateral(t), t.y_mm, x, y);
    {
      float k = float(s.r) / kRangeMm[g_range];
      int rb = int(t.resolution_mm * k);
      const int rmin = big ? 14 : 10, rmax = big ? 70 : 40;
      rb = rb < rmin ? rmin : (rb > rmax ? rmax : rb);
      if (big && inside(x, y, rb)) ring(x, y, rb, rb - 2, dim(kDot[i], 1, 2));
      if (tr.n >= 6) {  // where it is heading: the last few positions, stretched out
        int ex = x + (px[tr.n - 1] - px[tr.n - 6]) * 3, ey = y + (py[tr.n - 1] - py[tr.n - 6]) * 3;
        if (inside(ex, ey, 4) && (ex != x || ey != y)) {
          line(x, y, ex, ey, WHITE);
          line(x + 1, y, ex + 1, ey, WHITE);
          disc(ex, ey, 3, WHITE);
        }
      }
      if (big)
        snprintf(str, sizeof str, "%d  %+.2fm side  %.2fm out  %+dcm/s", i + 1,
                 lateral(t) / 1000.0f, t.y_mm / 1000.0f, t.speed_cms);
      else
        snprintf(str, sizeof str, "%d %+.2fm side %.2fm out", i + 1, lateral(t) / 1000.0f,
                 t.y_mm / 1000.0f);
    }
    if (inside(x, y, big ? 10 : 8)) disc(x, y, big ? 10 : 8, kDot[i]);
    text(x0 + (x0 < kDotBox ? 26 : 8), kBarH + 8 + i * 14, str, 1, kDot[i]);
  }
}

void draw_heat() {
  fill(0, kBarH, kCW, H - kBarH, BG);
  float mx = 0;
  for (auto& row : g_heat)
    for (float v : row) mx = v > mx ? v : mx;
  if (mx > 0)
    for (int cy = 0; cy < kHy; ++cy)
      for (int cx = 0; cx < kHx; ++cx) {
        float v = g_heat[cy][cx] / mx;
        if (v < 0.03f) continue;
        fill(cx * kCell, kBarH + cy * kCell, kCell, kCell, heat_colour(v));
      }
  draw_scope(kBig, 0, kCW, false);
  bool fresh = now_ms() - g_frame_at < 1500;
  for (int i = 0; i < 3; ++i) {  // where they are right now: a white ring
    const auto& t = g_frame.t[i];
    if (!(fresh && t.present)) continue;
    int x, y;
    to_px(kBig, lateral(t), t.y_mm, x, y);
    if (x > 10 && x < kCW - 10 && y > kBarH + 10) ring(x, y, 8, 6, WHITE);
  }
  text(26, kBarH + 8, "WHERE PEOPLE HAVE BEEN", 1, WHITE);
  text(26, kBarH + 20, "fades over a few minutes", 1, DIM);
}

void draw_graph() {
  fill(0, kBarH, kCW, H - kBarH, BG);
  struct Panel { const char* title; int16_t (*d)[kHist]; int y0; };
  const Panel panels[2] = {{"SIDE TO SIDE  (up = right)", g_hs, kBarH + 22},
                           {"DISTANCE  (up = farther)", g_ho, kBarH + 166}};
  constexpr int px0 = 44, ph = 136;
  for (const auto& p : panels) {
    fill(px0, p.y0, kHist, ph, rgb(22, 28, 44));
    int lo = INT16_MAX, hi = INT16_MIN;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < kHist; ++j)
        if (p.d[i][j] != kNone) lo = p.d[i][j] < lo ? p.d[i][j] : lo, hi = p.d[i][j] > hi ? p.d[i][j] : hi;
    if (lo > hi) lo = 0, hi = 1000;
    if (hi - lo < 300) { int mid = (lo + hi) / 2; lo = mid - 150; hi = mid + 150; }
    int pad = (hi - lo) / 10;
    lo -= pad, hi += pad;
    auto ypix = [&](int v) { return p.y0 + ph - 1 - (v - lo) * (ph - 1) / (hi - lo); };
    if (p.d == g_hs && lo < 0 && hi > 0) fill(px0, ypix(0), kHist, 1, GREY);  // centre line
    char s[12];
    snprintf(s, sizeof s, "%.2f", hi / 1000.0f);
    text(0, p.y0, s, 1, DIM);
    snprintf(s, sizeof s, "%.2f", lo / 1000.0f);
    text(0, p.y0 + ph - 8, s, 1, DIM);
    text(px0 + 4, p.y0 + 4, p.title, 1, WHITE);
    for (int i = 0; i < 3; ++i) {
      int lx = -1, ly = 0;
      for (int j = 0; j < kHist; ++j) {  // oldest on the left
        int16_t v = p.d[i][(g_hh + j) % kHist];
        if (v == kNone) { lx = -1; continue; }
        int x = px0 + j, y = ypix(v);
        if (lx >= 0) {
          line(lx, ly, x, y, kDot[i]);
          line(lx, ly + 1, x, y + 1, kDot[i]);
        }
        lx = x, ly = y;
      }
    }
  }
  text(px0, H - 10, "metres, last 30 seconds", 1, DIM);
}

uint8_t g_raw[30];  // the last complete radar message, byte for byte

void draw_raw() {
  fill(0, kBarH, kCW, H - kBarH, BG);
  text(26, kBarH + 6, "WHAT THE RADAR SENDS", 2, WHITE);
  text(8, kBarH + 30, "#  SIDE   OUT SPEED  RES", 2, DIM);
  bool fresh = now_ms() - g_frame_at < 1500;
  for (int i = 0; i < 3; ++i) {
    const auto& t = g_frame_raw.t[i];
    char s[40];
    if (fresh && t.present)
      snprintf(s, sizeof s, "%d %5d %5d %5d %4u", i + 1, t.x_mm, t.y_mm, t.speed_cms,
               unsigned(t.resolution_mm));
    else
      snprintf(s, sizeof s, "%d     -     -     -    -", i + 1);
    text(8, kBarH + 50 + i * 18, s, 2, fresh && t.present ? kDot[i] : GREY);
  }
  text(8, kBarH + 108, "side/out in mm, speed in cm per second", 1, DIM);
  char s[64];
  snprintf(s, sizeof s, "%lu messages/s   %lu total   %lu bad bytes", (unsigned long)g_fps,
           (unsigned long)g_parser.frames(), (unsigned long)g_parser.dropped_bytes());
  text(8, kBarH + 122, s, 1, WHITE);
  text(8, kBarH + 142, "LAST MESSAGE, 30 BYTES:", 1, WHITE);
  for (int b = 0; b < 30; ++b) {
    uint16_t c = b < 4 || b >= 28 ? GREY : kDot[(b - 4) / 8];
    char h[4];
    snprintf(h, sizeof h, "%02X", g_raw[b]);
    text(8 + (b % 8) * 48, kBarH + 158 + (b / 8) * 22, h, 2, c);
  }
  text(8, H - 12, "AA FF 03 00 = start   55 CC = end", 1, DIM);
}

void draw_gear(int cx, int cy, int r, uint16_t c, uint16_t hole) {
  for (int k = 0; k < 8; ++k) {
    float a = k * 3.14159f / 4;
    disc(cx + int(std::cos(a) * r), cy + int(std::sin(a) * r), r / 3, c);
  }
  disc(cx, cy, r, c);
  disc(cx, cy, r / 2, hole);
}

// Settings buttons (content-area coordinates).
struct Btn { int x, y, w, h; };
constexpr Btn kEyesHalf{150, 70, 120, 50}, kEyesFull{286, 70, 120, 50};
constexpr Btn kMaxDown{150, 170, 60, 50}, kMaxUp{346, 170, 60, 50};
constexpr Btn kDotOn{150, 252, 120, 44}, kDotOff{286, 252, 120, 44};

bool hit(const Btn& b, int x, int y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

void draw_button(const Btn& b, const char* label, bool on) {
  fill(b.x, b.y, b.w, b.h, on ? rgb(50, 70, 130) : rgb(26, 32, 50));
  if (on) {
    fill(b.x, b.y, b.w, 2, WHITE), fill(b.x, b.y + b.h - 2, b.w, 2, WHITE);
    fill(b.x, b.y, 2, b.h, WHITE), fill(b.x + b.w - 2, b.y, 2, b.h, WHITE);
  }
  int tw = 16 * int(strlen(label));
  text(b.x + (b.w - tw) / 2, b.y + (b.h - 16) / 2, label, 2, on ? WHITE : DIM);
}

void draw_settings() {
  fill(0, kBarH, kCW, H - kBarH, BG);
  draw_gear(36, kBarH + 22, 12, DIM, BG);
  text(60, kBarH + 14, "SETTINGS", 2, WHITE);
  text(20, 87, "EYES", 3, WHITE);
  draw_button(kEyesHalf, "HALF", !g_eyes_full);
  draw_button(kEyesFull, "FULL", g_eyes_full);
  text(20, 130, "half: eyes + mini radar   full: just eyes", 1, DIM);
  text(20, 180, "MAX", 2, WHITE);
  text(20, 198, "DIST", 2, WHITE);
  draw_button(kMaxDown, "-", false);
  draw_button(kMaxUp, "+", false);
  char v[8];
  snprintf(v, sizeof v, "%.1fm", g_max_mm / 1000.0f);
  text(278 - 12 * int(strlen(v)), 183, v, 3, WHITE);
  text(20, 230, "ignores anything farther away (0.5 to 6 m)", 1, DIM);
  text(20, 258, "ALERT", 2, WHITE);
  text(20, 276, "DOT", 2, WHITE);
  draw_button(kDotOn, "ON", g_dot_on);
  draw_button(kDotOff, "OFF", !g_dot_on);
  text(20, H - 12, "meeting status dot in the top-left corner", 1, DIM);
}

// A game controller: grey body with grips, a D-pad on the left, red and blue buttons.
void draw_controller(int cx, int cy, int u) {
  const uint16_t body = rgb(200, 205, 215), dark = rgb(40, 44, 60);
  disc(cx - 11 * u, cy + 3 * u, 5 * u, body), disc(cx + 11 * u, cy + 3 * u, 5 * u, body);
  disc(cx - 9 * u, cy, 6 * u, body), disc(cx + 9 * u, cy, 6 * u, body);
  fill(cx - 9 * u, cy - 6 * u, 18 * u + 1, 12 * u + 1, body);
  fill(cx - 13 * u, cy - u, 7 * u, 2 * u + 1, dark);      // D-pad
  fill(cx - 10 * u, cy - 4 * u, 2 * u + 1, 7 * u + 1, dark);
  disc(cx + 7 * u, cy + u, 2 * u, rgb(230, 60, 60));      // buttons
  disc(cx + 11 * u, cy - 2 * u, 2 * u, rgb(70, 130, 255));
}

void chevron(int cx, int cy, bool up, uint16_t c) {
  int d = up ? 1 : -1;
  for (int k = 0; k < 3; ++k) {
    line(cx - 10, cy + 4 * d + k, cx, cy - 5 * d + k, c);
    line(cx, cy - 5 * d + k, cx + 10, cy + 4 * d + k, c);
  }
}

void draw_sidebar() {
  fill(kCW, kBarH, kSideW, H - kBarH, rgb(10, 12, 20));
  const int cx = kCW + kSideW / 2;
  const uint16_t on = WHITE, off = rgb(50, 56, 72);
  chevron(cx, kBarH + kArrH / 2 - 1, true, g_side_top > 0 ? on : off);
  chevron(cx, H - kArrH / 2 - 1, false, g_side_top < kModes - kSideN ? on : off);
  for (int i = g_side_top; i < g_side_top + kSideN && i < kModes; ++i) {
    int y0 = kBarH + kArrH + (i - g_side_top) * kBtnH, cy = y0 + kBtnH / 2;
    uint16_t bg = i == g_mode ? rgb(50, 70, 130) : rgb(26, 32, 50);
    fill(kCW + 3, y0 + 3, kSideW - 6, kBtnH - 6, bg);
    switch (i) {
      case FACE:
        disc(cx - 8, cy - 5, 5, WHITE), disc(cx + 8, cy - 5, 5, WHITE);
        fill(cx - 8, cy + 8, 17, 2, WHITE);
        break;
      case BIG:
        line(cx, cy + 14, cx - 15, cy - 12, RING), line(cx, cy + 14, cx + 15, cy - 12, RING);
        line(cx - 15, cy - 12, cx + 15, cy - 12, RING);
        disc(cx + 3, cy - 3, 4, kDot[0]);
        break;
      case HEAT:
        for (int k = 0; k < 9; ++k)
          fill(cx - 13 + (k % 3) * 9, cy - 13 + (k / 3) * 9, 8, 8, heat_colour((k * 5 % 9) / 8.0f));
        break;
      case GAME: draw_controller(cx, cy, 1); break;
      case GRAPH: {
        const int zx[5] = {-16, -8, 0, 8, 16}, zy[5] = {8, -6, 4, -10, 0};
        for (int k = 0; k < 4; ++k) {
          line(cx + zx[k], cy + zy[k], cx + zx[k + 1], cy + zy[k + 1], kDot[1]);
          line(cx + zx[k], cy + zy[k] + 1, cx + zx[k + 1], cy + zy[k + 1] + 1, kDot[1]);
        }
        break;
      }
      case RAW: text(cx - 16, cy - 8, "01", 2, WHITE); break;
      default: draw_gear(cx, cy, 11, DIM, bg); break;
    }
  }
}

bool g_redraw_all = true, g_was_down = false, g_ring_shown = false;
int g_tx = 0, g_ty = 0;
int g_inject = 0, g_inject_x = 0, g_inject_y = 0;  // !tap x y: a pretend touch

// ---------------------------------------------------------------- sound effects
// A short tune for the buzzer (hz 0 = a rest). main.cpp asks sound_hz() every loop.
struct Note { uint16_t hz, ms; };
Note g_notes[8];
int g_note_n = 0, g_note_i = 0;
uint32_t g_note_end = 0;

void play(std::initializer_list<Note> ns) {
  g_note_n = 0;
  for (const Note& n : ns)
    if (g_note_n < 8) g_notes[g_note_n++] = n;
  g_note_i = 0;
  g_note_end = 0;  // starts on the next sound_hz()
}

bool playing() { return g_note_i < g_note_n; }

// ---------------------------------------------------------------- push-to-talk button
// The laptop's recorder owns the microphone. The Pico only reports the button
// ("B 1 <ms>" down, "B 0 <ms>" up). The recorder answers "!beep" once its mic is
// really recording, so the go beep means "talk now"; letting go then double-beeps.
// With no recorder listening the button stays silent: nothing is being recorded.
bool g_btn_down = false, g_talk_live = false;
uint32_t g_btn_change = 0;  // when the raw reading last differed from g_btn_down (0 = it agrees)

void button_poll(uint32_t t) {
  bool raw = !gpio_get(pins::kButton);
  if (raw == g_btn_down) { g_btn_change = 0; return; }
  if (!g_btn_change) g_btn_change = t ? t : 1;
  if (t - g_btn_change < 20) return;  // 20 ms steady = a real change
  g_btn_down = raw;
  g_btn_change = 0;
  printf("B %d %lu\n", raw ? 1 : 0, (unsigned long)t);
  if (!raw && g_talk_live) {
    g_talk_live = false;
    play({{900, 60}, {0, 50}, {900, 60}});
  }
}

// ---------------------------------------------------------------- game: ZONE DASH
// One side of the radar fan glows. Run into it to score, then the next side lights up.
// A side only counts once it has been empty, so standing still never scores: if you are
// already in the new zone, step out and jump back in. Grab it within 2 s for +2.
namespace game {
enum State { MENU, COUNT, PLAY, OVER };
State st = MENU;
constexpr int kLenS[3] = {30, 60, 120};
constexpr const char* kLenLbl[3] = {"30s", "1m", "2m"};
constexpr int kColX[3] = {80, 216, 352};
constexpr Btn kLen[3] = {{24, 86, 112, 44}, {160, 86, 112, 44}, {296, 86, 112, 44}};
constexpr Btn kClear[3] = {{40, 186, 80, 26}, {176, 186, 80, 26}, {312, 186, 80, 26}};
constexpr Btn kStart{116, 228, 200, 54};
constexpr Btn kStop{176, kBarH + 6, 80, 28};
constexpr int kFastMs = 2000;

int len = 0;                 // chosen time option
uint16_t best[3] = {};       // high score per time option (kept in flash)
int score = 0, last_gain = 0, zone = 1, flash_zone = 0, empty_frames = 0, last_sec = -1;
int clear_ask = -1;          // the clear button waiting for a second tap ("sure?")
bool armed = false, new_best = false, save_pending = false, dirty = true;
uint32_t t0 = 0, end_at = 0, zone_at = 0, armed_at = 0, flash_until = 0, over_at = 0,
         clear_until = 0;

// High scores live in the second-to-last flash sector (the last one holds Wi-Fi settings).
constexpr uint32_t kScoresOffset = PICO_FLASH_SIZE_BYTES - 2 * FLASH_SECTOR_SIZE;
constexpr uint32_t kMagic = 0x5A445348;  // "ZDSH"
struct Saved { uint32_t magic; uint16_t best[3]; uint16_t check; };

uint16_t checksum(const Saved& v) { return uint16_t(~(v.best[0] + v.best[1] * 3 + v.best[2] * 7)); }

void load() {
  Saved v;
  memcpy(&v, reinterpret_cast<const void*>(XIP_BASE + kScoresOffset), sizeof v);
  if (v.magic == kMagic && v.check == checksum(v)) memcpy(best, v.best, sizeof best);
}

void flash_write(void* page) {
  flash_range_erase(kScoresOffset, FLASH_SECTOR_SIZE);
  flash_range_program(kScoresOffset, static_cast<const uint8_t*>(page), FLASH_PAGE_SIZE);
}

void save() {
  static uint8_t page[FLASH_PAGE_SIZE];
  memset(page, 0xFF, sizeof page);
  Saved v{kMagic, {best[0], best[1], best[2]}, 0};
  v.check = checksum(v);
  memcpy(page, &v, sizeof v);
  watchdog_enable(2000, true);  // a sector erase can take up to ~400 ms
  int rc = flash_safe_execute(flash_write, page, 100);
  watchdog_enable(500, true);
  printf("game: scores %u %u %u saved rc=%d\n", best[0], best[1], best[2], rc);
}

// Which third of the fan a target is in: -1 left, 0 middle, +1 right (as drawn).
int third(const rma4::Target& t) {
  float side = lateral(t), out = float(t.y_mm);
  if (out <= 0) return 0;
  return side < -0.364f * out ? -1 : (side > 0.364f * out ? 1 : 0);  // tan 20°
}

bool busy(int z) {
  if (now_ms() - g_frame_at > 1500) return false;
  for (const auto& t : g_frame.t)
    if (t.present && third(t) == z) return true;
  return false;
}

void new_zone(uint32_t t) {
  // Usually the other side (run!), sometimes the same one (out and back in).
  zone = get_rand_32() % 10 < 7 ? -zone : zone;
  armed = false;
  empty_frames = 0;
  zone_at = t;
}

void stop() {
  if (st == COUNT || st == PLAY) g_note_n = 0;
  st = MENU;
  dirty = true;
}

void finish(uint32_t t) {
  st = OVER;
  over_at = t;
  new_best = score > best[len];
  if (new_best) {
    best[len] = uint16_t(score);
    save_pending = true;
    play({{1047, 120}, {1319, 120}, {1568, 120}, {2093, 400}});
  } else {
    play({{784, 160}, {659, 160}, {523, 320}});
  }
}

void tap(int x, int y, uint32_t t) {
  dirty = true;
  if (st == MENU) {
    for (int i = 0; i < 3; ++i) {
      if (hit(kLen[i], x, y)) len = i;
      if (hit(kClear[i], x, y)) {
        if (clear_ask == i && int32_t(clear_until - t) > 0) {
          best[i] = 0, save_pending = true, clear_ask = -1;
        } else {
          clear_ask = i, clear_until = t + 3000;
        }
      }
    }
    if (hit(kStart, x, y)) st = COUNT, t0 = t, score = 0, last_sec = -1, clear_ask = -1;
  } else if (st == COUNT || st == PLAY) {
    if (hit(kStop, x, y)) stop();
  } else if (st == OVER && t - over_at > 1500) {
    st = MENU;
  }
}

void update(uint32_t t, bool radar_new) {
  if (clear_ask >= 0 && int32_t(t - clear_until) >= 0) clear_ask = -1, dirty = true;
  if (st == COUNT) {
    int sec = int((t - t0) / 1000);
    if (sec != last_sec) {
      last_sec = sec;
      if (sec < 3) {
        play({{660, 150}});
      } else {
        play({{1320, 350}});
        st = PLAY;
        end_at = t + kLenS[len] * 1000u;
        last_sec = -1;
        zone = get_rand_32() & 1 ? 1 : -1;  // first zone: either side
        armed = false, empty_frames = 0, zone_at = t;
      }
    }
  } else if (st == PLAY) {
    int32_t left = int32_t(end_at - t);
    if (left <= 0) return finish(t);
    int ls = (left + 999) / 1000;
    if (ls <= 5 && ls != last_sec) last_sec = ls, play({{1000, 60}});  // last five seconds
    if (!radar_new) return;
    bool in = busy(zone);
    if (!armed) {
      empty_frames = in ? 0 : empty_frames + 1;
      if (empty_frames >= 3 && t - zone_at >= 300) armed = true, armed_at = t;
    } else if (in) {
      last_gain = t - armed_at < kFastMs ? 2 : 1;
      score += last_gain;
      flash_zone = zone, flash_until = t + 450;
      if (last_gain == 2) play({{988, 60}, {1319, 60}, {1760, 120}});
      else play({{988, 70}, {1319, 110}});
      new_zone(t);
    }
  }
  if (save_pending && !playing() && st != COUNT && st != PLAY) save_pending = false, save();
}

bool animating() { return st != MENU; }

void ctext(int cx, int y, const char* s, int scale, uint16_t c) {
  text(cx - 4 * scale * int(strlen(s)), y, s, scale, c);
}

void box(const Btn& b, uint16_t bg, uint16_t edge) {
  fill(b.x, b.y, b.w, b.h, bg);
  fill(b.x, b.y, b.w, 2, edge), fill(b.x, b.y + b.h - 2, b.w, 2, edge);
  fill(b.x, b.y, 2, b.h, edge), fill(b.x + b.w - 2, b.y, 2, b.h, edge);
}

void draw_menu() {
  fill(0, kBarH, kCW, H - kBarH, BG);
  draw_controller(52, kBarH + 30, 2);
  text(100, kBarH + 14, "ZONE DASH", 3, YELLOW);
  text(102, kBarH + 42, "run into the glowing side!", 1, WHITE);
  char s[16];
  for (int i = 0; i < 3; ++i) {
    bool on = i == len;
    box(kLen[i], on ? rgb(50, 70, 130) : rgb(26, 32, 50), on ? WHITE : rgb(26, 32, 50));
    ctext(kColX[i], kLen[i].y + 10, kLenLbl[i], 3, on ? WHITE : DIM);
    ctext(kColX[i], 140, "BEST", 1, DIM);
    snprintf(s, sizeof s, "%u", best[i]);
    ctext(kColX[i], 152, s, 3, best[i] ? YELLOW : GREY);
    bool ask = clear_ask == i;
    box(kClear[i], ask ? rgb(150, 30, 30) : rgb(26, 32, 50), ask ? WHITE : rgb(60, 66, 84));
    ctext(kColX[i], kClear[i].y + 9, ask ? "sure?" : "clear", 1, ask ? WHITE : DIM);
  }
  box(kStart, rgb(30, 150, 60), WHITE);
  ctext(kStart.x + kStart.w / 2, kStart.y + 15, "START", 3, WHITE);
  snprintf(s, sizeof s, "%.1fm", g_max_mm / 1000.0f);
  char f[48];
  snprintf(f, sizeof f, "play area: up to %s away (set in the gear)", s);
  ctext(kCW / 2, H - 14, f, 1, DIM);
}

void draw_field(uint32_t t) {
  const Scope& sc = kBig;
  fill(0, kBarH, kCW, H - kBarH, BG);
  float p = 0.5f + 0.5f * std::sin(t * 0.009f);
  bool scored = int32_t(flash_until - t) > 0;
  int show = st != PLAY ? 9 : (scored ? flash_zone : zone);
  uint16_t zc = scored ? rgb(60, 210, 90)
                : armed ? rgb(uint8_t(150 + 105 * p), uint8_t(115 + 105 * p), uint8_t(20 + 30 * p))
                        : rgb(95, 60, 32);
  const int r = sc.r, half = r / 2;
  for (int y = sc.oy - r; y < H; ++y) {
    int dy = sc.oy - y;
    if (dy <= 0 || y < kBarH) continue;
    for (int x = 0; x < kCW; ++x) {
      int dx = x - sc.ox;
      if (dx * dx > 3 * dy * dy) continue;  // outside ±60°
      int d2 = dx * dx + dy * dy;
      if (d2 > r * r) continue;
      int sec = dx < -0.364f * dy ? -1 : (dx > 0.364f * dy ? 1 : 0);
      uint16_t c = sec == show ? zc : (sec == 0 ? rgb(20, 38, 30) : WEDGE);
      if ((d2 >= (half - 1) * (half - 1) && d2 <= half * half) || d2 >= (r - 2) * (r - 2)) c = RING;
      g_fb[y * W + x] = c;
    }
  }
  for (int z : {-1, 1}) line(sc.ox, sc.oy, sc.ox + z * 82, sc.oy - 225, RING);  // ±20° dividers
  if (st == PLAY) {  // label the lit zone
    int lx = sc.ox + show * 96, ly = 196;
    if (scored) {
      ctext(lx, ly - 16, last_gain == 2 ? "+2" : "+1", 5, WHITE);
      if (last_gain == 2) ctext(lx, ly + 28, "FAST!", 2, WHITE);
    } else if (armed) {
      ctext(lx, ly, "GO!", 3, rgb(50, 30, 0));
    } else {
      ctext(lx, ly - 6, "STEP OUT", 1, WHITE);
      ctext(lx, ly + 6, "THEN IN!", 1, WHITE);
    }
  }
  // Players: the radar's people, scaled so the fan edge is the max distance.
  float k = float(r) / g_max_mm;
  if (now_ms() - g_frame_at < 1500)
    for (int i = 0; i < 3; ++i) {
      const auto& tg = g_frame.t[i];
      if (!tg.present) continue;
      int x = sc.ox + int(lateral(tg) * k), y = sc.oy - int(tg.y_mm * k);
      if (y > kBarH + 60 && x > 12 && x < kCW - 12) disc(x, y, 12, WHITE), disc(x, y, 9, kDot[i]);
    }
  // Score, stop button, time left.
  char s[16];
  text(26, kBarH + 4, "SCORE", 1, DIM);
  snprintf(s, sizeof s, "%d", score);
  text(26, kBarH + 14, s, 3, WHITE);
  box(kStop, rgb(26, 32, 50), rgb(60, 66, 84));
  ctext(kStop.x + kStop.w / 2, kStop.y + 10, "STOP", 1, DIM);
  if (st == COUNT) {
    int n = 3 - int((t - t0) / 1000);
    snprintf(s, sizeof s, "%d", n < 1 ? 1 : n);
    ctext(kCW / 2, 120, s, 8, WHITE);
    ctext(kCW / 2, 196, "get ready...", 2, DIM);
    return;
  }
  int32_t left = int32_t(end_at - t);
  if (left < 0) left = 0;
  int secs = (left + 999) / 1000;
  snprintf(s, sizeof s, "%d:%02d", secs / 60, secs % 60);
  bool hurry = secs <= 5;
  text(kCW - 8 - 24 * int(strlen(s)), kBarH + 8, s, 3, hurry ? RED : WHITE);
  int bw = int(int64_t(kCW - 16) * left / (kLenS[len] * 1000));
  fill(8, kBarH + 40, kCW - 16, 6, rgb(30, 36, 56));
  fill(8, kBarH + 40, bw, 6, hurry ? RED : rgb(60, 200, 90));
}

void draw_over(uint32_t t) {
  fill(0, kBarH, kCW, H - kBarH, BG);
  ctext(kCW / 2, kBarH + 14, "TIME'S UP!", 4, WHITE);
  ctext(kCW / 2, 90, "SCORE", 2, DIM);
  char s[24];
  snprintf(s, sizeof s, "%d", score);
  ctext(kCW / 2, 112, s, 7, YELLOW);
  if (new_best) {
    if ((t / 300) % 2 == 0) ctext(kCW / 2, 186, "NEW HIGH SCORE!", 3, rgb(255, 200, 40));
  } else {
    snprintf(s, sizeof s, "best: %u", best[len]);
    ctext(kCW / 2, 190, s, 2, DIM);
  }
  draw_controller(kCW / 2, 240, 2);
  if (t - over_at > 1500) ctext(kCW / 2, H - 22, "tap to go back", 2, DIM);
}

void draw(uint32_t t) {
  if (st == MENU) draw_menu();
  else if (st == OVER) draw_over(t);
  else draw_field(t);
  dirty = false;
}
}  // namespace game

// ---------------------------------------------------------------- touch calibration
// !cal shows five dots one at a time. Each poke is averaged over the time the finger is
// down, then a least-squares affine fit maps raw touch -> screen (covers swap, flips,
// scale and offset at once).
constexpr int kCalN = 5;
constexpr int kCalX[kCalN] = {40, W - 40, W - 40, 40, W / 2};
constexpr int kCalY[kCalN] = {40, 40, H - 40, H - 40, H / 2};
int g_cal_step = -1;                 // -1 = not calibrating
float g_cal_rx[kCalN], g_cal_ry[kCalN];
float g_sum_x = 0, g_sum_y = 0;
int g_sum_n = 0;

// Solve the 3x3 system m * v = r by Cramer's rule. Returns false if singular.
bool solve3(const float m[3][3], const float r[3], float v[3]) {
  auto det = [](const float a[3][3]) {
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
           a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
           a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
  };
  float d = det(m);
  if (std::fabs(d) < 1e-6f) return false;
  for (int c = 0; c < 3; ++c) {
    float t[3][3];
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) t[i][j] = j == c ? r[i] : m[i][j];
    v[c] = det(t) / d;
  }
  return true;
}

bool cal_finish() {
  // Normal equations for screen = a*rx + b*ry + c, once for x and once for y.
  float m[3][3] = {}, rx3[3] = {}, ry3[3] = {};
  for (int i = 0; i < kCalN; ++i) {
    const float row[3] = {g_cal_rx[i], g_cal_ry[i], 1.0f};
    for (int a = 0; a < 3; ++a) {
      for (int b = 0; b < 3; ++b) m[a][b] += row[a] * row[b];
      rx3[a] += row[a] * kCalX[i];
      ry3[a] += row[a] * kCalY[i];
    }
  }
  float vx[3], vy[3];
  if (!solve3(m, rx3, vx) || !solve3(m, ry3, vy)) return false;
  for (int i = 0; i < 3; ++i) g_tcal[i] = vx[i], g_tcal[3 + i] = vy[i];
  g_tcal_on = true;
  printf("cal ok: x = %.4f*rx + %.4f*ry + %.1f ; y = %.4f*rx + %.4f*ry + %.1f\n", vx[0], vx[1],
         vx[2], vy[0], vy[1], vy[2]);
  for (int i = 0; i < kCalN; ++i) {
    float sx = vx[0] * g_cal_rx[i] + vx[1] * g_cal_ry[i] + vx[2];
    float sy = vy[0] * g_cal_rx[i] + vy[1] * g_cal_ry[i] + vy[2];
    printf("cal dot %d (%d,%d) raw=(%.0f,%.0f) fit=(%.0f,%.0f)\n", i + 1, kCalX[i], kCalY[i],
           g_cal_rx[i], g_cal_ry[i], sx, sy);
  }
  return true;
}

void cal_draw() {
  fill(0, 0, W, H, BLACK);
  int cx = kCalX[g_cal_step], cy = kCalY[g_cal_step];
  fill(cx - 18, cy - 1, 37, 3, WHITE);
  fill(cx - 1, cy - 18, 3, 37, WHITE);
  ring(cx, cy, 12, 9, RED);
  char msg[32];
  snprintf(msg, sizeof msg, "POKE THE DOT %d/%d", g_cal_step + 1, kCalN);
  text(W / 2 - 8 * 2 * 8, H / 2 + 40, msg, 2, WHITE);
  push(0, 0, W, H);
}
uint32_t g_ring_until = 0, g_next_frame = 0, g_next_bar = 0, g_frames_last = 0;

}  // namespace

namespace buddy {

void init() {
  gpio_init(pins::kButton);
  gpio_set_dir(pins::kButton, GPIO_IN);
  gpio_pull_up(pins::kButton);  // pressed = pulled to ground = reads 0
  gpio_init(pins::kLcdBl);  // backlight off until there is a picture
  gpio_set_dir(pins::kLcdBl, GPIO_OUT);
  gpio_put(pins::kLcdBl, 0);
  lcd_init();
  test_pattern();
  // Steady on, not PWM: at 85% PWM the touch chip reads back nothing but zeros.
  gpio_put(pins::kLcdBl, 1);
  touch_init();
  for (auto& row : g_hs) for (int16_t& v : row) v = kNone;
  for (auto& row : g_ho) for (int16_t& v : row) v = kNone;
  radar_init();
  game::load();
  sleep_ms(700);  // test pattern on screen for about a second
  touch_scan();
}

// "!tone hz ms": a plain square-wave note on the speaker amp (GP28), for testing it.
uint16_t g_amp_hz = 0;
uint32_t g_amp_until = 0;
uint16_t amp_hz(uint32_t t) { return int32_t(t - g_amp_until) < 0 ? g_amp_hz : 0; }

uint16_t sound_hz(uint32_t t) {
  if (!playing()) return 0;
  if (g_note_end == 0) g_note_end = t + g_notes[0].ms;
  while (g_note_i < g_note_n && int32_t(t - g_note_end) >= 0)
    if (++g_note_i < g_note_n) g_note_end += g_notes[g_note_i].ms;
  return playing() ? g_notes[g_note_i].hz : 0;
}

bool tick(uint32_t t, uint8_t r, uint8_t g, uint8_t b) {
  bool radar_new = radar_poll();
  t = now_ms();  // radar_poll stamps frames with now_ms(); keep t from lagging behind
  button_poll(t);
  // Missed the touch chip at boot? Look again every 2 s until it answers.
  static uint32_t next_scan = 0;
  if (g_touch_addr < 0 && t >= next_scan) {
    next_scan = t + 2000;
    touch_scan();
  }
  bool tapped = false;
  int sx, sy, rx, ry;
  bool down = touch_read(sx, sy, rx, ry);
  if (g_inject == 2) down = true, sx = g_inject_x, sy = g_inject_y, rx = ry = 0, g_inject = 1;
  else if (g_inject == 1) down = false, g_inject = 0;  // lift the fake finger
  if (down) {
    g_tx = sx;
    g_ty = sy;
    if (sx < kCW) g_ring_until = t + 600;  // no ring over the sidebar
    if (!g_was_down) {
      ++g_touches;
      tapped = true;
      printf("tap raw=(%d,%d) screen=(%d,%d)\n", rx, ry, sx, sy);
      if (g_cal_step < 0 && sy >= kBarH) {
        if (sx >= kCW) {  // sidebar: scroll arrows or a mode button
          if (sy < kBarH + kArrH) {
            if (g_side_top > 0) --g_side_top;
          } else if (sy >= H - kArrH) {
            if (g_side_top < kModes - kSideN) ++g_side_top;
          } else {
            int m = g_side_top + (sy - kBarH - kArrH) / kBtnH;
            if (m < kModes && m < g_side_top + kSideN) {
              if (m != GAME) game::stop();
              show_mode(m);
            }
          }
          g_redraw_all = true;
        } else if (g_mode == GAME) {
          game::tap(sx, sy, t);
        } else if (g_mode == SETTINGS) {
          if (hit(kEyesHalf, sx, sy)) g_eyes_full = false, g_redraw_all = true;
          if (hit(kEyesFull, sx, sy)) g_eyes_full = true, g_redraw_all = true;
          if (hit(kMaxDown, sx, sy) && g_max_mm > kMaxMin) g_max_mm -= kMaxStep, g_redraw_all = true;
          if (hit(kMaxUp, sx, sy) && g_max_mm < kMaxMax) g_max_mm += kMaxStep, g_redraw_all = true;
          if (hit(kDotOn, sx, sy)) g_dot_on = true, g_redraw_all = true;
          if (hit(kDotOff, sx, sy)) g_dot_on = false, g_redraw_all = true;
        } else if ((g_mode == FACE && !g_eyes_full && sx >= kEyesW) || g_mode == BIG ||
                   g_mode == HEAT) {
          g_range = (g_range + 1) % 3;
          for (auto& row : g_heat)
            for (float& v : row) v = 0;
          g_redraw_all = true;
        }
      }
    }
  }
  if (g_cal_step >= 0) {
    if (down) {
      g_sum_x += rx, g_sum_y += ry, ++g_sum_n;
    } else if (g_was_down && g_sum_n > 0) {  // finger lifted: record this dot
      g_cal_rx[g_cal_step] = g_sum_x / g_sum_n;
      g_cal_ry[g_cal_step] = g_sum_y / g_sum_n;
      printf("cal dot %d raw=(%.0f,%.0f) from %d samples\n", g_cal_step + 1, g_cal_rx[g_cal_step],
             g_cal_ry[g_cal_step], g_sum_n);
      g_sum_x = g_sum_y = 0, g_sum_n = 0;
      if (++g_cal_step == kCalN) {
        if (!cal_finish()) printf("cal failed: points too close together, run !cal again\n");
        g_cal_step = -1;
        g_redraw_all = true;
      } else {
        cal_draw();
      }
    }
    g_was_down = down;
    return tapped;
  }
  g_was_down = down;

  // Full brightness: scale the light's colour so its strongest channel is 255 (a dim or
  // breathing red still shows as 255,0,0).
  uint8_t mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
  uint16_t bar = mx ? rgb(uint8_t(r * 255 / mx), uint8_t(g * 255 / mx), uint8_t(b * 255 / mx)) : BAR;
  bool bar_changed = bar != g_bar;
  g_bar = bar;
  if (t >= g_next_bar) {
    g_next_bar = t + 1000;
    g_fps = g_parser.frames() - g_frames_last;
    g_frames_last = g_parser.frames();
  }
  if (radar_new) {
    memcpy(g_raw, g_raw_pending, sizeof g_raw);
    record_frame();
  }
  game::update(t, radar_new);
  static uint32_t next_decay = 0;
  if (t >= next_decay) {  // heat map fades: about half gone after 2 minutes
    next_decay = t + 1000;
    for (auto& row : g_heat)
      for (float& v : row) v *= 0.994f;
  }
  // The face animates at 25 fps. Other views redraw when there is news, at most 10 times a
  // second: a full content push takes about 70 ms.
  const uint32_t interval = g_mode == FACE ? 40 : 100;
  if (t >= g_next_frame) {
    g_next_frame = t + interval;
    bool ring_now = t < g_ring_until;
    bool content = g_redraw_all || ring_now || g_ring_shown ||
                   (g_mode != SETTINGS && g_mode != GAME && g_radar_dirty) ||
                   (g_mode == GAME && (game::dirty || game::animating()));
    if (g_redraw_all) draw_sidebar();
    int band_y = 0, band_h = 0;
    static int last_face_key = -2;
    bool radar_dirty = g_radar_dirty;
    g_radar_dirty = false;
    switch (g_mode) {
      case FACE:
        draw_eyes(t, g_eyes_full ? kCW : kEyesW, band_y, band_h);
        if (!g_eyes_full) {
          draw_scope(kMini, kEyesW, kCW - kEyesW);
          draw_targets(kMini, kEyesW, kCW - kEyesW, false);
        }
        break;
      case BIG:
        if (content) draw_scope(kBig, 0, kCW), draw_targets(kBig, 0, kCW, true);
        break;
      case HEAT: if (content) draw_heat(); break;
      case GRAPH: if (content) draw_graph(); break;
      case RAW: if (content) draw_raw(); break;
      case GAME: if (content) game::draw(t); break;
      default: if (content) draw_settings(); break;
    }
    if (ring_now) {
      ring(g_tx, g_ty, 26, 20, YELLOW);
      disc(g_tx, g_ty, 4, YELLOW);
    }
    draw_meeting_dot();  // last, so views never cover it
    if (g_redraw_all || (g_mode == FACE && (ring_now || g_ring_shown))) {
      push(0, 0, W, H);
      g_redraw_all = false;
    } else if (g_mode == FACE) {
      // One push per frame: on Kyle's panel a second push straight after the first did not
      // show (the mini radar froze until a tap forced full-screen pushes).
      // The mini radar repaints at most 4 times a second (a full content push takes ~70 ms),
      // so the eyes get many cheap frames in between and glide instead of stutter.
      static bool mini_pending = false;
      static uint32_t next_mini = 0;
      mini_pending |= radar_dirty;
      const bool mini_now = !g_eyes_full && mini_pending && t >= next_mini;
      const int fw = g_eyes_full ? kCW : kEyesW;
      if (g_face_key != last_face_key || mini_now) {
        push(0, kBarH, kCW, H - kBarH), ++g_dbg_rpush;  // face + mini radar
        mini_pending = false;
        next_mini = t + 250;
      } else {
        // Just the eyes; stretched up to the top when the meeting dot changed (one push).
        if (bar_changed) push(0, 0, fw, band_y + band_h);
        else push(0, band_y, fw, band_h);
      }
    } else {
      if (content) push(0, kBarH, kCW, H - kBarH);
      else if (bar_changed) push(0, 0, kDotBox, kDotBox);
    }
    g_ring_shown = ring_now;
    last_face_key = g_mode == FACE ? g_face_key : -2;
    ++g_dbg_frames;
  }
  return tapped;
}

void command(const char* s) {
  int a, b, c;
  if (strcmp(s, "beep") == 0) {  // the recorder's mic is live
    if (g_btn_down) { g_talk_live = true; play({{2500, 120}}); }
    return;
  }
  else if (sscanf(s, "mouth %d", &a) == 1) {  // sent ~20x a second while the laptop speaks
    g_mouth = a < 0 ? 0 : (a > 100 ? 100 : a);
    g_mouth_at = now_ms();
    return;
  }
  else if (sscanf(s, "beeps %d", &a) == 1) {  // "!beeps N": N short beeps, for scripts on the laptop
    if (a == 1) play({{2500, 150}});
    else if (a >= 2) play({{2500, 150}, {0, 120}, {2500, 150}});
    return;
  }
  else if (sscanf(s, "tone %d %d", &a, &b) == 2) {  // "!tone 440 1000": 440 Hz for 1 s on the amp
    g_amp_hz = uint16_t(a < 20 ? 0 : (a > 20000 ? 20000 : a));
    g_amp_until = now_ms() + uint32_t(b < 0 ? 0 : (b > 10000 ? 10000 : b));
    printf("tone %d Hz\n", g_amp_hz);
    return;
  }
  else if (sscanf(s, "rlog %d", &a) == 1) { g_rlog = a != 0; printf("rlog %d\n", g_rlog); return; }
  else if (sscanf(s, "inv %d", &a) == 1) g_invert = a != 0;
  else if (sscanf(s, "mad %x", &a) == 1) g_madctl = uint8_t(a);
  else if (sscanf(s, "tmap %d %d %d", &a, &b, &c) == 3) { g_tswap = a; g_tfx = b; g_tfy = c; }
  else if (strcmp(s, "mirror") == 0) g_mirror = !g_mirror;
  else if (strcmp(s, "cal") == 0) {
    g_cal_step = 0;
    g_sum_x = g_sum_y = 0, g_sum_n = 0;
    cal_draw();
    printf("cal: poke the dots on the screen\n");
    return;
  }
  else if (strcmp(s, "caloff") == 0) g_tcal_on = false;
  else if (strcmp(s, "ptest2") == 0) {
    // Four blocks, 3 s each, each pushed on its own: which ones reach the glass?
    struct B { int x, y, w, h; uint16_t c; const char* name; };
    const B bs[4] = {{0, 60, 120, 120, RED, "1 red: left edge"},
                     {150, 60, 120, 120, GREEN, "2 green: x=150"},
                     {300, 60, 120, 120, BLUE, "3 blue: x=300"},
                     {0, 200, 480, 60, WHITE, "4 white: full width"}};
    for (const B& b : bs) {
      fill(b.x, b.y, b.w, b.h, b.c);
      push(b.x, b.y, b.w, b.h);
      printf("ptest2 %s\n", b.name);
      for (int ms = 0; ms < 3000; ms += 50) { sleep_ms(50); watchdog_update(); }
    }
    g_redraw_all = true;
    return;
  }
  else if (strncmp(s, "spi ", 4) == 0) {  // "!spi 15": SPI clock in MHz, then redraw everything
    int mhz = atoi(s + 4);
    if (mhz >= 1 && mhz <= 62) printf("spi %u Hz\n", spi_set_baudrate(spi0, unsigned(mhz) * 1'000'000u));
    g_redraw_all = true;
    return;
  }
  else if (strcmp(s, "ptest") == 0) {  // flash the mini radar panel with the normal push()
    for (int i = 0; i < 8; ++i) {
      fill(kEyesW, kBarH, kCW - kEyesW, H - kBarH, i % 2 ? BLUE : RED);
      push(kEyesW, kBarH, kCW - kEyesW, H - kBarH);
      for (int ms = 0; ms < 500; ms += 50) { sleep_ms(50); watchdog_update(); }
    }
    g_redraw_all = true;
    printf("ptest done\n");
    return;
  }
  else if (strcmp(s, "snap") == 0 || strcmp(s, "snapf") == 0) {
    // Copy of the frame buffer (half resolution, or full with snapf): "SNAP w h", then one
    // hex line per row of RGB565 pixels (as stored: byte-swapped), then "SNAP END".
    const int st = strcmp(s, "snapf") == 0 ? 1 : 2;
    printf("SNAP %d %d\n", W / st, H / st);
    static char line[W * 4 + 2];
    for (int y = 0; y < H; y += st) {
      char* o = line;
      for (int x = 0; x < W; x += st) o += sprintf(o, "%04x", g_fb[y * W + x]);
      *o++ = '\n';
      *o = 0;
      fputs(line, stdout);
      watchdog_update();
    }
    printf("SNAP END\n");
    return;
  }
  else if (sscanf(s, "maxd %d", &a) == 1) {
    g_max_mm = a < kMaxMin ? kMaxMin : (a > kMaxMax ? kMaxMax : a);
    g_redraw_all = true;
    printf("max distance %d mm\n", g_max_mm);
    return;
  }
  else if (sscanf(s, "eyes %d", &a) == 1) {
    g_eyes_full = a != 0;
    g_redraw_all = true;
    printf("eyes %s\n", g_eyes_full ? "full" : "half");
    return;
  }
  else if (sscanf(s, "tap %d %d", &g_inject_x, &g_inject_y) == 2) {
    g_inject = 2;
    printf("tap %d %d\n", g_inject_x, g_inject_y);
    return;
  }
  else if (sscanf(s, "mode %d", &a) == 1) {
    if (g_mode == GAME && a != GAME) game::stop();
    show_mode(a >= 0 && a < kModes ? a : FACE);
    g_redraw_all = true;
    printf("mode %d\n", g_mode);
    return;
  }
  else if (strcmp(s, "scan") == 0) { touch_scan(); return; }
  else if (strcmp(s, "probe") == 0) { radar_probe(); return; }
  else if (sscanf(s, "rmode %d", &a) == 1 || strcmp(s, "rmode") == 0) {
    // LD2450 config: enable config (0x00FF), then query (0x0091) or set single (0x0080) /
    // multi (0x0090) tracking, then end config (0x00FE). Prints the raw ACK bytes.
    bool set = sscanf(s, "rmode %d", &a) == 1;
    uint16_t cmd = !set ? 0x0091 : (a == 1 ? 0x0080 : 0x0090);
    uart_set_irq_enables(uart0, false, false);
    auto send = [](uint16_t c, const uint8_t* v, int n) {
      uint8_t f[16] = {0xFD, 0xFC, 0xFB, 0xFA, uint8_t(2 + n), 0, uint8_t(c), uint8_t(c >> 8)};
      for (int i = 0; i < n; ++i) f[8 + i] = v[i];
      const uint8_t tail[4] = {0x04, 0x03, 0x02, 0x01};
      for (int i = 0; i < 4; ++i) f[8 + n + i] = tail[i];
      uart_write_blocking(uart0, f, 12 + n);
    };
    auto dump = [](const char* what) {
      // Collect bytes for 150 ms and print only ACK frames (FD FC FB FA ...).
      uint8_t buf[256];
      int n = 0;
      absolute_time_t end = make_timeout_time_ms(150);
      while (!time_reached(end) && n < int(sizeof buf))
        if (uart_is_readable(uart0)) buf[n++] = uart_getc(uart0);
      watchdog_update();
      printf("rmode %s:", what);
      for (int i = 0; i + 3 < n; ++i)
        if (buf[i] == 0xFD && buf[i + 1] == 0xFC && buf[i + 2] == 0xFB && buf[i + 3] == 0xFA) {
          for (int k = i; k < n && k < i + 18; ++k) printf(" %02x", buf[k]);
          break;
        }
      printf("\n");
    };
    const uint8_t on[2] = {0x01, 0x00};
    send(0x00FF, on, 2);
    dump("enable");
    send(cmd, nullptr, 0);
    dump(set ? "set" : "query");
    send(0x00FE, nullptr, 0);
    dump("end");
    uart_set_irq_enables(uart0, true, false);
    return;
  }
  else if (strcmp(s, "rpower") == 0) {
    // Stop the Pico's TX line from feeding the radar through its RX pin, then see whether
    // the radar's TX stays high. If it drops, the radar had no real 5 V supply.
    uart_set_irq_enables(uart0, false, false);
    for (unsigned p : {pins::kRadarTx, pins::kRadarRx}) {
      gpio_init(p);
      gpio_set_dir(p, GPIO_IN);
      gpio_pull_down(p);
    }
    for (int i = 0; i < 6; ++i) {
      for (int ms = 0; ms < 200; ms += 50) { sleep_ms(50); watchdog_update(); }
      printf("rpower %d ms: GP0=%d GP1=%d\n", (i + 1) * 200, gpio_get(pins::kRadarTx),
             gpio_get(pins::kRadarRx));
    }
    for (unsigned p : {pins::kRadarTx, pins::kRadarRx}) gpio_disable_pulls(p);
    gpio_set_function(pins::kRadarTx, GPIO_FUNC_UART);
    gpio_set_function(pins::kRadarRx, GPIO_FUNC_UART);
    uart_set_irq_enables(uart0, true, false);
    return;
  }
  else if (sscanf(s, "bl %d", &a) == 1) {  // 0 = off, 100 = steady on (no PWM), else PWM %
    if (a <= 0 || a >= 100) {
      gpio_init(pins::kLcdBl);
      gpio_set_dir(pins::kLcdBl, GPIO_OUT);
      gpio_put(pins::kLcdBl, a >= 100);
    } else {
      gpio_set_function(pins::kLcdBl, GPIO_FUNC_PWM);
      backlight_init(unsigned(a));
    }
    printf("backlight %d\n", a);
    return;
  }
  else if (sscanf(s, "i2c %d", &a) == 1) { printf("i2c now %u Hz\n", i2c_set_baudrate(i2c1, a)); return; }
  else if (strcmp(s, "tpins") == 0) {
    // Line levels of the four touch wires: with pull-ups, then with pull-downs.
    // A line that follows the pull is floating (not driven by anything).
    const unsigned p[4] = {pins::kTouchSda, pins::kTouchScl, pins::kTouchInt, pins::kTouchRst};
    for (unsigned q : p) gpio_set_function(q, GPIO_FUNC_SIO), gpio_set_dir(q, GPIO_IN);
    for (int pass = 0; pass < 2; ++pass) {
      for (unsigned q : p) gpio_set_pulls(q, pass == 0, pass == 1);
      sleep_ms(5);
      printf("tpins pull-%s: SDA=%d SCL=%d INT=%d RST=%d\n", pass ? "down" : "up", gpio_get(p[0]),
             gpio_get(p[1]), gpio_get(p[2]), gpio_get(p[3]));
    }
    touch_init();
    return;
  }
  else if (sscanf(s, "treset %d %d", &a, &b) == 2) {
    auto wait = [](int ms) {  // keep the watchdog fed
      for (; ms > 0; ms -= 50) { sleep_ms(ms < 50 ? ms : 50); watchdog_update(); }
    };
    gpio_set_dir(pins::kTouchRst, GPIO_OUT);
    gpio_put(pins::kTouchRst, 0);
    wait(a);
    gpio_put(pins::kTouchRst, 1);
    wait(b);
    printf("treset low %d ms, waited %d ms\n", a, b);
    return;
  }
  else if (strcmp(s, "tscanlow") == 0) {  // scan while RST is held low
    gpio_set_dir(pins::kTouchRst, GPIO_OUT);
    gpio_put(pins::kTouchRst, 0);
    sleep_ms(20);
    printf("RST low (pin reads %d) ", gpio_get(pins::kTouchRst));
    touch_scan();
    gpio_put(pins::kTouchRst, 1);
    return;
  }
  else if (strcmp(s, "trelease") == 0) {  // stop driving RST; the module's pull-up holds it high
    gpio_set_dir(pins::kTouchRst, GPIO_IN);
    printf("RST released\n");
    return;
  }
  else if (strcmp(s, "tbench") == 0) {
    // Chip-ID reads (register A3 must be 0x64) at a range of bus speeds.
    const unsigned hz[] = {5000, 8000, 10000, 15000, 20000, 30000, 50000, 100000};
    for (unsigned f : hz) {
      i2c_set_baudrate(i2c1, f);
      int ok = 0;
      for (int i = 0; i < 20; ++i) {
        uint8_t id = 0xA3, v = 0;
        if (i2c_write_timeout_us(i2c1, 0x38, &id, 1, false, 30000) == 1 &&
            i2c_read_timeout_us(i2c1, 0x38, &v, 1, false, 30000) == 1 && v == 0x64)
          ++ok;
        watchdog_update();
      }
      printf("tbench %6u Hz: %2d/20\n", f, ok);
    }
    i2c_set_baudrate(i2c1, 100000);
    return;
  }
  else if (sscanf(s, "pattern %d %d", &a, &b) == 2) {  // order (0/1), seconds
    test_pattern(a != 0);
    for (int ms = b * 1000; ms > 0; ms -= 50) { sleep_ms(50); watchdog_update(); }
    g_redraw_all = true;
    return;
  }
  else if (strcmp(s, "treg") == 0) {
    // Raw touch registers 0x00..0x0F, then a few ID registers, and the INT pin.
    uint8_t reg = 0, d[16] = {};
    int w = i2c_write_timeout_us(i2c1, 0x38, &reg, 1, false, 30000);
    int rd = i2c_read_timeout_us(i2c1, 0x38, d, 16, false, 30000);
    printf("treg w=%d r=%d int=%d:", w, rd, gpio_get(pins::kTouchInt));
    for (uint8_t v : d) printf(" %02x", v);
    for (uint8_t id : {0x80, 0x88, 0xA3, 0xA4, 0xA6, 0xA8, 0xA5}) {
      uint8_t v = 0xEE;
      i2c_write_timeout_us(i2c1, 0x38, &id, 1, false, 30000);
      i2c_read_timeout_us(i2c1, 0x38, &v, 1, false, 30000);
      printf(" [%02x]=%02x", id, v);
    }
    printf("\n");
    return;
  }
  else if (strcmp(s, "dbg") == 0) {  // counts since the last !dbg
    static uint32_t at = 0;
    uint32_t now = now_ms();
    printf("dbg %lu ms: frames=%lu radar_pushes=%lu blinks=%lu asleep_frames=%lu radar_frames=%lu seen_ago=%lu ms\n",
           (unsigned long)(now - at), (unsigned long)g_dbg_frames, (unsigned long)g_dbg_rpush,
           (unsigned long)g_dbg_blinks, (unsigned long)g_dbg_asleep, (unsigned long)g_parser.frames(),
           (unsigned long)(now - g_seen_at));
    uint32_t sum = 0;
    for (int y = kBarH; y < H; ++y)
      for (int x = kEyesW; x < kCW; ++x) sum = sum * 31 + g_fb[y * W + x];
    printf("dbg radar panel checksum %08lx mode=%d\n", (unsigned long)sum, g_mode);
    g_dbg_frames = g_dbg_rpush = g_dbg_blinks = g_dbg_asleep = 0;
    at = now;
    return;
  }
  else if (strcmp(s, "stat") == 0) {
    printf("buddy: radar %lu/s bytes=%lu dropped=%lu over=%lu | touch 0x%02x taps=%lu | ",
           (unsigned long)g_fps, (unsigned long)g_rx_bytes, (unsigned long)g_parser.dropped_bytes(),
           (unsigned long)g_rx_over, g_touch_addr < 0 ? 0 : g_touch_addr, (unsigned long)g_touches);
    for (int i = 0; i < 3; ++i) {
      const auto& tg = g_frame.t[i];
      if (tg.present && now_ms() - g_frame_at < 1500) printf("%d:(%d,%d) ", i + 1, tg.x_mm, tg.y_mm);
    }
    printf("| raw ");
    for (int i = 0; i < 3; ++i) {
      const auto& tg = g_frame_raw.t[i];
      if (tg.present) printf("%d:(%d,%d) ", i + 1, tg.x_mm, tg.y_mm);
    }
    printf("\n");
    return;
  } else {
    printf("buddy commands: !stat, !probe, !scan, !inv 0|1, !mad <hex>, !tmap <swap> <fx> <fy>, !mirror\n");
    return;
  }
  lcd_apply_orientation();
  g_redraw_all = true;
  printf("buddy ok: mad=%02x inv=%d tmap=%d %d %d mirror=%d\n", g_madctl, g_invert, g_tswap, g_tfx,
         g_tfy, g_mirror);
}

}  // namespace buddy
