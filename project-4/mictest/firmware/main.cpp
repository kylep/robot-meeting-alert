// Push-to-talk mic test for the desk buddy rewire, plus the radar's view.
//   press and hold the button -> short high beep, the mic records while it is held (10 s at most)
//   let go -> low double-beep, then the recording goes to the laptop over USB.
// Pins (Desk Buddy Rewire page): mic CLK GP6, DATA GP7 (SEL to ground), button GP11 to
// ground, buzzer transistor GP8, radar on UART0 (Pico TX GP0 -> radar RX, radar TX -> GP1).
//
// USB serial lines to the laptop (mictest.py):
//   READY btn=<0|1> radar_bytes=<n> radar_frames=<n>   idle, once a second (wiring check)
//   REC                   the button was pressed, recording started
//   DONE                  the button was let go (or 10 s were up)
//   DATA <rate> <n>       then n little-endian int16 samples, then "\nEND\n"
//   LEVEL rms peak ones   20 times a second: the mic's loudness (see struct Level)
//   RADAR x,y,v x,y,v x,y,v   up to 5 times a second; mm, mm, cm/s; "-" = empty slot
//   ERR <reason>
// From the laptop: "b" beeps (a buzzer check without the button); "e" swaps which
// clock edge the mic bit is read on (EDGE low = default, EDGE high = inverted clock).
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/uart.h"
#include "pdm_mic.pio.h"
#include "pico/stdlib.h"
#include "rma4/ld2450.hpp"
#include "rma4/pdm.hpp"

namespace {

constexpr uint kMicClk = 6, kMicData = 7, kButton = 11, kBuzzer = 8;
constexpr uint kRadarTx = 0, kRadarRx = 1;  // UART0
constexpr uint32_t kRadarBaud = 256000;

constexpr uint32_t kMicHz = 1875000;  // in the mic's standard range; 150 MHz / 8 / 10
constexpr uint32_t kDecimate = 120;   // 1.875 MHz / 120 = 15625 samples a second
constexpr uint32_t kRate = kMicHz / kDecimate;
constexpr uint32_t kRecordMs = 10000;  // the longest hold that is kept
constexpr uint32_t kWords = (kMicHz / 1000 * kRecordMs + 31) / 32;  // 32 mic bits per word
constexpr uint32_t kMaxSamples = kWords * 32 / kDecimate + 1;
constexpr int kShift = 12;  // full scale (120^4) / 2^12 ~ 50k, clipped to 16 bits

constexpr uint32_t kRingWords = 8192;  // DMA ring: 32 KB, about 140 ms of mic bits
alignas(kRingWords * 4) uint32_t g_ring[kRingWords];
int16_t g_samples[kMaxSamples];

uint32_t now_ms() { return to_ms_since_boot(get_absolute_time()); }

// ---------------------------------------------------------------- buzzer

void buzzer_init() {
  gpio_init(kBuzzer);
  gpio_put(kBuzzer, false);  // the coil never sits on a held-high pin
  uint slice = pwm_gpio_to_slice_num(kBuzzer);
  pwm_config cfg = pwm_get_default_config();
  pwm_init(slice, &cfg, false);
  pwm_set_chan_level(slice, pwm_gpio_to_channel(kBuzzer), 0);
  pwm_set_enabled(slice, true);
  gpio_set_function(kBuzzer, GPIO_FUNC_PWM);
}

// hz 0 = quiet. Integer divider so the note doesn't wobble; at most 50 % duty.
void tone(uint32_t hz) {
  uint slice = pwm_gpio_to_slice_num(kBuzzer), chan = pwm_gpio_to_channel(kBuzzer);
  pwm_set_chan_level(slice, chan, 0);
  if (hz == 0) return;
  uint32_t sys = clock_get_hz(clk_sys);
  uint32_t div = (sys + 65536u * hz - 1) / (65536u * hz);
  if (div < 1) div = 1;
  if (div > 255) div = 255;
  uint32_t wrap = sys / (div * hz) - 1;
  if (wrap > 65535) wrap = 65535;
  pwm_set_clkdiv_int_frac(slice, div, 0);
  pwm_set_wrap(slice, wrap);
  pwm_set_chan_level(slice, chan, static_cast<uint16_t>((wrap + 1) / 2));
}

// A list of {hz, until_ms} steps played from the main loop, so beeping never blocks the mic.
struct Step { uint32_t hz, until; };
Step g_steps[4];
int g_nsteps = 0, g_step = 0;
uint32_t g_tone_now = 0;

void play(std::initializer_list<std::pair<uint32_t, uint32_t>> notes) {  // {hz, length ms}
  uint32_t t = now_ms();
  g_nsteps = 0; g_step = 0;
  for (auto& n : notes) { t += n.second; g_steps[g_nsteps++] = {n.first, t}; }
}

void sound_tick() {
  uint32_t t = now_ms();
  while (g_step < g_nsteps && t >= g_steps[g_step].until) ++g_step;
  uint32_t want = g_step < g_nsteps ? g_steps[g_step].hz : 0;
  if (want != g_tone_now) { g_tone_now = want; tone(want); }
}

bool sound_busy() { return g_step < g_nsteps; }

// ---------------------------------------------------------------- mic

PIO g_pio = pio0;
uint g_sm = 0, g_offset = 0;
int g_dma = -1;

void mic_init() {
  g_offset = pio_add_program(g_pio, &pdm_mic_program);
  g_sm = pio_claim_unused_sm(g_pio, true);
  float div = static_cast<float>(clock_get_hz(clk_sys)) / (8.0f * kMicHz);
  pdm_mic_program_init(g_pio, g_sm, g_offset, kMicClk, kMicData, div);
  gpio_pull_down(kMicData);  // a missing mic reads as steady 0s, not noise
  g_dma = dma_claim_unused_channel(true);
}

// Clock on, and DMA copies the next `words` mic words into the ring.
uint32_t g_mic_count = 0;
bool g_mic_on = false;

void mic_start(uint32_t words) {
  pio_sm_set_enabled(g_pio, g_sm, false);
  dma_channel_abort(g_dma);
  pio_sm_clear_fifos(g_pio, g_sm);
  pio_sm_restart(g_pio, g_sm);
  pio_sm_exec(g_pio, g_sm, pio_encode_jmp(g_offset));
  dma_channel_config c = dma_channel_get_default_config(g_dma);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, true);
  channel_config_set_ring(&c, true, 15);  // wrap writes every 32 KB (= kRingWords * 4)
  channel_config_set_dreq(&c, pio_get_dreq(g_pio, g_sm, false));
  g_mic_count = words;
  dma_channel_configure(g_dma, &c, g_ring, &g_pio->rxf[g_sm], words, true);
  pio_sm_set_enabled(g_pio, g_sm, true);
  g_mic_on = true;
}

void mic_stop() {
  pio_sm_set_enabled(g_pio, g_sm, false);
  dma_channel_abort(g_dma);
  gpio_put(kMicClk, false);
  g_mic_on = false;
}

uint32_t mic_words_in() { return g_mic_count - dma_channel_hw_addr(g_dma)->transfer_count; }

// Loudness over 50 ms windows, sent as "LEVEL <rms> <peak> <ones_permille>".
// rms and peak are in 16-bit sample units with the mic's steady offset removed.
// ones_permille is the share of 1 bits: about 500 from a working mic,
// near 0 or 1000 when the data line is stuck (unplugged, or read on the wrong clock edge).
struct Level {
  static constexpr uint32_t kWindow = kRate / 20;
  uint32_t n = 0, words = 0, ones = 0;
  int64_t sum = 0, sumsq = 0;
  int32_t lo = 32767, hi = -32768;
  void sample(int16_t v) {
    ++n; sum += v; sumsq += static_cast<int64_t>(v) * v;
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  void bits(uint32_t w) { ++words; ones += static_cast<uint32_t>(__builtin_popcount(w)); }
  bool ready() const { return n >= kWindow; }
  void send_and_reset();
};

void send_line(const char* s);

void Level::send_and_reset() {
  double mean = static_cast<double>(sum) / n;
  double var = static_cast<double>(sumsq) / n - mean * mean;
  int rms = var > 0 ? static_cast<int>(__builtin_sqrt(var)) : 0;
  int peak = static_cast<int>((hi - lo) / 2);
  unsigned permille = words ? static_cast<unsigned>(ones * 1000ull / (words * 32ull)) : 0;
  char line[64];
  std::snprintf(line, sizeof line, "LEVEL %d %d %u\n", rms, peak, permille);
  send_line(line);
  *this = Level{};
}

// ---------------------------------------------------------------- radar

rma4::Ld2450Parser g_parser;
uint32_t g_radar_bytes = 0;
rma4::RadarFrame g_frame;
bool g_have_frame = false;

void radar_init() {
  uart_init(uart0, kRadarBaud);
  gpio_set_function(kRadarTx, GPIO_FUNC_UART);
  gpio_set_function(kRadarRx, GPIO_FUNC_UART);
}

// Drain the UART (its FIFO holds ~1 ms of radar bytes, so call this often).
void radar_poll() {
  while (uart_is_readable(uart0)) {
    rma4::RadarFrame f;
    ++g_radar_bytes;
    if (g_parser.feed(static_cast<uint8_t>(uart_getc(uart0)), f)) { g_frame = f; g_have_frame = true; }
  }
}

// ---------------------------------------------------------------- USB

void send_line(const char* s) {
  if (stdio_usb_connected()) { fputs(s, stdout); fflush(stdout); }
}

// Raw bytes, no "\n" -> "\r\n" translation (samples contain 0x0A bytes).
void send_bytes(const uint8_t* p, size_t n) {
  while (n) {
    size_t k = n > 512 ? 512 : n;
    stdio_put_string(reinterpret_cast<const char*>(p), static_cast<int>(k), false, false);
    p += k; n -= k;
    sound_tick();
    radar_poll();
  }
  stdio_flush();
}

bool button_down() { return !gpio_get(kButton); }

void send_radar() {
  char line[96];
  int k = std::snprintf(line, sizeof line, "RADAR");
  for (const auto& t : g_frame.t) {
    if (t.present)
      k += std::snprintf(line + k, sizeof line - k, " %d,%d,%d", t.x_mm, t.y_mm, t.speed_cms);
    else
      k += std::snprintf(line + k, sizeof line - k, " -");
  }
  std::snprintf(line + k, sizeof line - k, "\n");
  send_line(line);
}

}  // namespace

int main() {
  stdio_init_all();
  buzzer_init();
  gpio_init(kButton);
  gpio_set_dir(kButton, GPIO_IN);
  gpio_pull_up(kButton);  // pressed = pulled to ground = reads 0
  mic_init();
  radar_init();
  play({{2500, 150}, {0, 100}, {2500, 150}});  // start-up chirp: the buzzer works

  enum { kIdle, kRecording } state = kIdle;
  constexpr uint32_t kMonitorWords = 0x0FFFFFF0u;  // about 76 minutes; restarted when used up
  uint32_t last_radar = 0, last_ready = 0, down_since = 0, up_since = 0, rec_start = 0, done_words = 0, nsamples = 0;
  bool armed = true, overrun = false;
  rma4::PdmDecimator dec(kDecimate);
  Level level;

  // Decode every word the DMA has delivered: feeds the level meter, and the
  // recording buffer while recording.
  auto pump = [&](bool keep) {
    uint32_t in = mic_words_in();
    if (in - done_words > kRingWords) {  // the ring lapped us: skip ahead
      overrun = true;
      done_words = in - kRingWords / 2;
    }
    while (done_words < in) {
      uint32_t w = g_ring[done_words % kRingWords];
      ++done_words;
      level.bits(w);
      dec.push_word(w, kShift, [&](int16_t v) {
        level.sample(v);
        if (keep && nsamples < kMaxSamples) g_samples[nsamples++] = v;
      });
      if (level.ready()) level.send_and_reset();
    }
  };
  auto start_monitor = [&]() {
    dec = rma4::PdmDecimator(kDecimate);
    level = Level{};
    done_words = 0;
    mic_start(kMonitorWords);
  };

  for (;;) {
    sound_tick();
    radar_poll();
    uint32_t t = now_ms();
    if (g_have_frame && t - last_radar >= 200) { last_radar = t; g_have_frame = false; send_radar(); }

    if (state == kIdle) {
      if (!g_mic_on || mic_words_in() >= kMonitorWords) start_monitor();
      pump(false);
      int ch = getchar_timeout_us(0);
      if (ch == 'b') { play({{2500, 300}}); send_line("BEEP\n"); }
      if (ch == 'd') {  // wire check: is the clock toggling, and what does DATA do with each pull?
        uint32_t clk_hi = 0, d_hi = 0;
        for (int i = 0; i < 20000; ++i) { clk_hi += gpio_get(kMicClk); d_hi += gpio_get(kMicData); }
        gpio_disable_pulls(kMicData); gpio_pull_up(kMicData); sleep_us(200);
        uint32_t up_hi = 0;
        for (int i = 0; i < 20000; ++i) up_hi += gpio_get(kMicData);
        gpio_disable_pulls(kMicData); gpio_pull_down(kMicData);
        char line[96];
        std::snprintf(line, sizeof line, "DIAG clk_high=%lu%% data_high(pulldown)=%lu%% data_high(pullup)=%lu%%\n",
                      static_cast<unsigned long>(clk_hi / 200), static_cast<unsigned long>(d_hi / 200),
                      static_cast<unsigned long>(up_hi / 200));
        send_line(line);
      }
      if (ch == 's') {  // clock stopped: a sleeping mic lets go of DATA, so the pull-up should win
        mic_stop();
        gpio_disable_pulls(kMicData); gpio_pull_up(kMicData); sleep_ms(20);
        uint32_t hi = 0;
        for (int i = 0; i < 20000; ++i) hi += gpio_get(kMicData);
        gpio_disable_pulls(kMicData); gpio_pull_down(kMicData);
        char line[64];
        std::snprintf(line, sizeof line, "SLEEP data_high(pullup)=%lu%%\n", static_cast<unsigned long>(hi / 200));
        send_line(line);  // the idle loop restarts the mic on its next pass
      }
      if (ch == 'f') {  // try another mic clock speed (wake-up check; recordings assume the default)
        static const uint32_t kTry[] = {kMicHz, 1024000, 2400000, 3072000, 768000, 1536000};
        static unsigned k = 0;
        k = (k + 1) % (sizeof kTry / sizeof kTry[0]);
        pio_sm_set_clkdiv(g_pio, g_sm, static_cast<float>(clock_get_hz(clk_sys)) / (8.0f * kTry[k]));
        char line[40];
        std::snprintf(line, sizeof line, "FREQ %lu\n", static_cast<unsigned long>(kTry[k]));
        send_line(line);
      }
      if (ch == 'e') {  // read the data bit on the other clock edge: invert the clock pin
        static bool inverted = false;
        inverted = !inverted;
        gpio_set_outover(kMicClk, inverted ? GPIO_OVERRIDE_INVERT : GPIO_OVERRIDE_NORMAL);
        send_line(inverted ? "EDGE high\n" : "EDGE low\n");
      }
      if (t - last_ready >= 1000) {
        last_ready = t;
        char line[80];
        std::snprintf(line, sizeof line, "READY btn=%d radar_bytes=%lu radar_frames=%lu\n", button_down() ? 1 : 0,
                      static_cast<unsigned long>(g_radar_bytes), static_cast<unsigned long>(g_parser.frames()));
        send_line(line);
      }
      // 20 ms of steady press = a real press; the button must be let go before the next one.
      if (button_down()) {
        if (!down_since) down_since = t ? t : 1;
        if (armed && t - down_since >= 20) {
          armed = false;
          play({{2500, 120}});
          dec = rma4::PdmDecimator(kDecimate);
          level = Level{};
          done_words = 0; nsamples = 0; overrun = false;
          mic_start(kWords);
          rec_start = t;
          up_since = 0;
          state = kRecording;
          send_line("REC\n");
        }
      } else {
        down_since = 0;
        armed = true;
      }
      continue;
    }

    // Recording: until the button has been up for 30 ms, or the longest hold is reached.
    pump(true);
    if (button_down()) up_since = 0;
    else if (!up_since) up_since = t ? t : 1;
    bool released = up_since && t - up_since >= 30;
    if (!released && done_words < kWords && t - rec_start < kRecordMs) continue;

    uint32_t expect_words = (t - rec_start) * (kMicHz / 1000) / 32;
    mic_stop();
    send_line("DONE\n");
    play({{900, 120}, {0, 100}, {900, 120}});
    while (sound_busy()) { sound_tick(); radar_poll(); }  // the double-beep plays out, then the transfer

    if (overrun) send_line("ERR overrun: some sound was lost\n");
    if (done_words < expect_words / 10 * 9) send_line("ERR mic data stopped early\n");
    char hdr[48];
    std::snprintf(hdr, sizeof hdr, "DATA %lu %lu\n", static_cast<unsigned long>(kRate),
                  static_cast<unsigned long>(nsamples));
    if (stdio_usb_connected()) {
      send_line(hdr);
      send_bytes(reinterpret_cast<const uint8_t*>(g_samples), nsamples * 2);  // RP2350 is little-endian
      send_line("\nEND\n");
    }
    state = kIdle;
    last_ready = now_ms();
  }
}
