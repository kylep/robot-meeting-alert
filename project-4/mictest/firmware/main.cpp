// Push-to-talk mic test for the desk buddy rewire, plus the radar's view.
//   press and hold the button -> short high beep, the mic records while it is held (10 s at most)
//   let go -> low double-beep, then the recording goes to the laptop over USB.
// Pins: INMP441 I2S mic SCK GP2, WS GP3, SD GP4 (L/R to ground, VDD to 3.3 V), button GP11
// to ground, buzzer transistor GP8, radar on UART0 (Pico TX GP0 -> radar RX, radar TX -> GP1).
//
// USB serial lines to the laptop (mictest.py):
//   READY btn=<0|1> radar_bytes=<n> radar_frames=<n>   idle, once a second (wiring check)
//   REC                   the button was pressed, recording started
//   DONE                  the button was let go (or 10 s were up)
//   DATA <rate> <n>       then n little-endian int16 samples, then "\nEND\n"
//   LEVEL rms peak ones right   20 times a second: the mic's loudness (see struct Level)
//   RADAR x,y,v x,y,v x,y,v   up to 5 times a second; mm, mm, cm/s; "-" = empty slot
//   ERR <reason>
// From the laptop: "b" beeps (a buzzer check without the button); "e" swaps which
// clock edge the mic bit is read on (EDGE low = default, EDGE high = inverted SCK).
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "i2s_mic.pio.h"
#include "pico/stdlib.h"
#include "rma4/ld2450.hpp"

namespace {

constexpr uint kMicSck = 2, kMicSd = 4, kButton = 11, kBuzzer = 8;  // WS is GP3 (SCK + 1)
constexpr uint kRadarTx = 0, kRadarRx = 1;  // UART0
constexpr uint32_t kRadarBaud = 256000;

constexpr uint32_t kRate = 15625;      // samples a second; SCK = 64 x 15625 = 1 MHz (mic: 0.5-3.2 MHz)
constexpr uint32_t kPioHz = kRate * 128;  // 2 PIO cycles per SCK, 64 SCKs per frame: 150 MHz / 75
constexpr uint32_t kRecordMs = 10000;  // the longest hold that is kept
constexpr uint32_t kWords = kRate / 1000 * kRecordMs * 2 + 2;  // 2 words (left, right) per sample
constexpr uint32_t kMaxSamples = kWords / 2 + 1;
// The mic is -26 dBFS at 94 dB SPL, so speech is quiet in 24 bits: dropping 4 bits instead
// of 8 gives 24 dB of gain. Clipped to 16 bits above about -24 dBFS (a shout up close).
constexpr int kShift = 4;

constexpr uint32_t kRingWords = 8192;  // DMA ring: 32 KB, about 140 ms of mic bits
alignas(kRingWords * 4) uint32_t g_ring[kRingWords];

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
  g_offset = pio_add_program(g_pio, &i2s_mic_program);
  g_sm = pio_claim_unused_sm(g_pio, true);
  float div = static_cast<float>(clock_get_hz(clk_sys)) / static_cast<float>(kPioHz);
  i2s_mic_program_init(g_pio, g_sm, g_offset, kMicSck, kMicSd, div);
  gpio_pull_down(kMicSd);  // the datasheet asks for a pull-down; a missing mic reads as 0s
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
  gpio_put(kMicSck, false);
  g_mic_on = false;
}

uint32_t mic_words_in() { return g_mic_count - dma_channel_hw_addr(g_dma)->transfer_count; }

// Loudness over 50 ms windows, sent as "LEVEL <rms> <peak> <ones_permille>".
// rms and peak are in 16-bit sample units with the mic's steady offset removed.
// ones_permille is the share of 1 bits in the left words: a few hundred from a working mic,
// near 0 or 1000 when SD is stuck (unplugged, or the mic is off). right_permille is the same
// for the right words: it should be near 0; if it's high and ones is 0, L/R isn't grounded.
struct Level {
  static constexpr uint32_t kWindow = kRate / 20;
  uint32_t n = 0, words = 0, ones = 0, rwords = 0, rones = 0;
  int64_t sum = 0, sumsq = 0;
  int32_t lo = 32767, hi = -32768;
  void sample(int16_t v) {
    ++n; sum += v; sumsq += static_cast<int64_t>(v) * v;
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  void bits(uint32_t w) { ++words; ones += static_cast<uint32_t>(__builtin_popcount(w)); }
  void right_bits(uint32_t w) { ++rwords; rones += static_cast<uint32_t>(__builtin_popcount(w)); }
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
  unsigned right = rwords ? static_cast<unsigned>(rones * 1000ull / (rwords * 32ull)) : 0;
  char line[64];
  std::snprintf(line, sizeof line, "LEVEL %d %d %u %u\n", rms, peak, permille, right);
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

// ---------------------------------------------------------------- speaker passthrough
// "Monitor": the mic's sound goes straight out of the speaker amp (GP6), so a mic can be
// checked by ear without the laptop. 8-bit PWM at 586 kHz, one level per mic sample,
// clocked out by a timer at the mic's own rate ~16 ms behind. "m" toggles it, "+"/"-"
// change the gain. Keep the amp's volume low: a mic near the speaker will howl.
constexpr uint kAmp = 6;
constexpr uint32_t kOutN = 2048;
int16_t g_out[kOutN];
volatile uint32_t g_out_w = 0, g_out_r = 0;
volatile bool g_out_run = false;
bool g_monitor = false;  // live passthrough howls unless the mic is away from the speaker
int g_gain = 8;  // level = 128 + sample * gain / 1024
// Playback of the last push-to-talk recording, from g_samples (no feedback risk, so louder).
int16_t g_samples[kMaxSamples];
volatile uint32_t g_play_i = 0, g_play_n = 0;
int32_t g_play_dc = 0;
int g_play_gain = 32;  // set per recording so its loudest moment just fits (no clipping)
// Test switches (laptop keys): "u" straight-line smoothing on/off, "n" noise shaping on/off,
// "v" cycles the playback peak (115 / 80 / 50 of 127 PWM steps).
bool g_interp = true, g_shape = true;
uint32_t g_forced_ms = 0;  // nonzero while a laptop-triggered recording runs
int g_target = 115;
repeating_timer g_out_timer;

// 8-bit PWM is coarse, so each level is rounded with first-order noise shaping: the
// rounding error carries into the next step, which pushes the hiss up past hearing.
int32_t g_err = 0;
void amp_level(int v, int gain = g_gain) {
  int32_t x = 128 * 256 + (v * gain) / 4 + (g_shape ? g_err : 128);  // in 1/256ths of a step (128 = round)
  int32_t q = x >> 8;
  q = q < 0 ? 0 : (q > 255 ? 255 : q);
  g_err = x - q * 256;
  if (g_err > 256 || g_err < -256) g_err = 0;  // clipped: don't wind up
  pwm_set_gpio_level(kAmp, static_cast<uint16_t>(q));
}

// Runs 4 times per mic sample. Playback steps smoothly between samples (straight lines
// instead of stairs), so the sample rate's "mirror images" above 7.8 kHz stay quiet.
constexpr int kUp = 4;
int g_sub = 0;
bool on_out(repeating_timer*) {
  uint32_t pi = g_play_i, pn = g_play_n;
  if (pi < pn) {  // playing back the last recording
    int v0 = g_samples[pi] - g_play_dc;
    int v1 = (pi + 1 < pn ? g_samples[pi + 1] : g_samples[pi]) - g_play_dc;
    amp_level(g_interp ? v0 + (v1 - v0) * g_sub / kUp : v0, g_play_gain);
    if (++g_sub == kUp) {
      g_sub = 0;
      g_play_i = pi + 1;
      if (pi + 1 == pn) amp_level(0);
    }
    return true;
  }
  if (++g_sub < kUp) return true;  // passthrough: one new level per mic sample
  g_sub = 0;
  uint32_t w = g_out_w, r = g_out_r;
  if (!g_out_run) {
    if (w - r >= 256) g_out_run = true;  // ~16 ms buffered: start
    else return true;
  }
  if (r == w) { g_out_run = false; amp_level(0); return true; }  // ran dry: wait to refill
  amp_level(g_out[r % kOutN]);
  g_out_r = r + 1;
  return true;
}

void amp_init() {
  gpio_set_function(kAmp, GPIO_FUNC_PWM);
  uint slice = pwm_gpio_to_slice_num(kAmp);
  pwm_config c = pwm_get_default_config();
  pwm_config_set_clkdiv(&c, 1.f);
  pwm_config_set_wrap(&c, 255);  // 150 MHz / 256 = 586 kHz
  pwm_init(slice, &c, true);
  pwm_set_gpio_level(kAmp, 128);
  add_repeating_timer_us(-1000000 / static_cast<int>(kRate * kUp), on_out, nullptr, &g_out_timer);  // 16 us
}

// Plays g_samples[0..n) on the speaker, scaled so the loudest moment lands at g_target.
void start_playback(uint32_t n) {
  int64_t sum = 0;
  for (uint32_t i = 0; i < n; ++i) sum += g_samples[i];
  int32_t dc = n ? static_cast<int32_t>(sum / n) : 0;
  int32_t peak = 1;
  for (uint32_t i = 0; i < n; ++i) {
    int32_t a = g_samples[i] - dc;
    if (a < 0) a = -a;
    if (a > peak) peak = a;
  }
  int gain = static_cast<int>(g_target * 1024 / peak);
  if (gain > 256) gain = 256;  // don't blow up near-silence
  g_play_n = 0;
  g_play_dc = dc;
  g_play_gain = gain;
  g_play_i = 0;
  g_play_n = n;
  char line[96];
  std::snprintf(line, sizeof line, "PLAY n %lu peak %ld gain %d interp %d shape %d target %d\n",
                static_cast<unsigned long>(n), static_cast<long>(peak), gain, g_interp, g_shape, g_target);
  send_line(line);
}

void out_push(int16_t v) {
  uint32_t w = g_out_w;
  if (w - g_out_r >= kOutN) return;  // full: drop
  g_out[w % kOutN] = v;
  g_out_w = w + 1;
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
  amp_init();
  radar_init();
  play({{2500, 150}, {0, 100}, {2500, 150}});  // start-up chirp: the buzzer works

  enum { kIdle, kRecording } state = kIdle;
  constexpr uint32_t kMonitorWords = 0x0FFFFFF0u;  // about 76 minutes; restarted when used up
  uint32_t last_radar = 0, last_ready = 0, down_since = 0, up_since = 0, rec_start = 0, done_words = 0, nsamples = 0,
           rec_w0 = 0;  // done_words when the recording started
  bool armed = true, overrun = false;
  Level level;

  // Decode every word the DMA has delivered: feeds the level meter, and the
  // recording buffer while recording.
  auto pump = [&](bool keep) {
    uint32_t in = mic_words_in();
    if (in - done_words > kRingWords) {  // the ring lapped us: skip ahead (to a left word)
      overrun = true;
      done_words = (in - kRingWords / 2) & ~1u;
    }
    while (done_words < in) {
      uint32_t w = g_ring[done_words % kRingWords];
      bool left = (done_words & 1) == 0;  // word 0 is a left word: the PIO restarts with the DMA
      ++done_words;
      if (!left) { level.right_bits(w); continue; }
      level.bits(w);
      int32_t s = static_cast<int32_t>(w << 1) >> 8;  // drop the gap bit: 24-bit signed sample
      s >>= kShift;
      int16_t v = static_cast<int16_t>(s > 32767 ? 32767 : (s < -32768 ? -32768 : s));
      level.sample(v);
      if (keep && nsamples < kMaxSamples) g_samples[nsamples++] = v;
      if (g_monitor) {  // remove the mic's steady offset, then out to the speaker
        static int32_t dc = 0;
        dc += (static_cast<int32_t>(v) * 256 - dc) >> 10;
        int32_t hp = v - (dc >> 8);
        out_push(static_cast<int16_t>(hp > 32767 ? 32767 : (hp < -32768 ? -32768 : hp)));
      }
      if (level.ready()) level.send_and_reset();
    }
  };
  auto start_monitor = [&]() {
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
      if (ch == 'P') {  // "P<n>\n" then n little-endian int16 samples at kRate: play them
        uint32_t n = 0;
        for (int c; (c = getchar_timeout_us(200000)) >= '0' && c <= '9';) n = n * 10 + uint32_t(c - '0');
        uint32_t extra = n > kMaxSamples ? (n - kMaxSamples) * 2 : 0;  // too long: keep the start
        if (n > kMaxSamples) n = kMaxSamples;
        g_play_n = 0;
        char* b = reinterpret_cast<char*>(g_samples);
        uint32_t got = 0;
        while (got < n * 2) {  // bulk reads; give up after half a second of nothing
          int k = stdio_get_until(b + got, static_cast<int>(n * 2 - got), make_timeout_time_ms(500));
          if (k <= 0) break;
          got += uint32_t(k);
        }
        if (got < n * 2) { send_line("ERR short upload\n"); n = got / 2; }
        static char sink[512];  // swallow the part that didn't fit, so it isn't read as commands
        while (extra > 0) {
          int k = stdio_get_until(sink, static_cast<int>(extra > sizeof sink ? sizeof sink : extra), make_timeout_time_ms(500));
          if (k <= 0) break;
          extra -= uint32_t(k);
        }
        start_playback(n);
      }
      if (ch == 'u' || ch == 'n' || ch == 'v') {
        if (ch == 'u') g_interp = !g_interp;
        if (ch == 'n') g_shape = !g_shape;
        if (ch == 'v') g_target = g_target == 115 ? 80 : (g_target == 80 ? 50 : 115);
        char line[48];
        std::snprintf(line, sizeof line, "OUT interp %d shape %d target %d\n", g_interp, g_shape, g_target);
        send_line(line);
      }
      if (ch == 'm' || ch == '+' || ch == '-') {
        if (ch == 'm') g_monitor = !g_monitor;
        if (ch == '+') g_gain = g_gain * 2 > 1024 ? 1024 : g_gain * 2;
        if (ch == '-') g_gain = g_gain / 2 < 1 ? 1 : g_gain / 2;
        char line[48];
        std::snprintf(line, sizeof line, "MONITOR %s gain %d\n", g_monitor ? "on" : "off", g_gain);
        send_line(line);
      }
      if (ch == 'b') { play({{2500, 300}}); send_line("BEEP\n"); }
      if (ch == 'd') {  // wire check: is the clock toggling, and what does DATA do with each pull?
        uint32_t clk_hi = 0, d_hi = 0, ws_hi = 0, ws_edges = 0;
        bool ws_was = gpio_get(kMicSck + 1);
        for (int i = 0; i < 20000; ++i) {
          clk_hi += gpio_get(kMicSck); d_hi += gpio_get(kMicSd);
          bool ws = gpio_get(kMicSck + 1); ws_hi += ws; ws_edges += ws != ws_was; ws_was = ws;
        }
        gpio_disable_pulls(kMicSd); gpio_pull_up(kMicSd); sleep_us(200);
        uint32_t up_hi = 0;
        for (int i = 0; i < 20000; ++i) up_hi += gpio_get(kMicSd);
        gpio_disable_pulls(kMicSd); gpio_pull_down(kMicSd);
        char line[128];
        std::snprintf(line, sizeof line, "DIAG clk_high=%lu%% ws_high=%lu%% ws_edges=%lu data_high(pulldown)=%lu%% data_high(pullup)=%lu%%\n",
                      static_cast<unsigned long>(clk_hi / 200), static_cast<unsigned long>(ws_hi / 200),
                      static_cast<unsigned long>(ws_edges), static_cast<unsigned long>(d_hi / 200),
                      static_cast<unsigned long>(up_hi / 200));
        send_line(line);
      }
      if (ch == 's') {  // clock stopped: a sleeping mic lets go of DATA, so the pull-up should win
        mic_stop();
        gpio_disable_pulls(kMicSd); gpio_pull_up(kMicSd); sleep_ms(20);
        uint32_t hi = 0;
        for (int i = 0; i < 20000; ++i) hi += gpio_get(kMicSd);
        gpio_disable_pulls(kMicSd); gpio_pull_down(kMicSd);
        char line[64];
        std::snprintf(line, sizeof line, "SLEEP data_high(pullup)=%lu%%\n", static_cast<unsigned long>(hi / 200));
        send_line(line);  // the idle loop restarts the mic on its next pass
      }
      if (ch == 'f') {  // try another mic clock speed (wake-up check; recordings assume the default)
        static const uint32_t kTry[] = {kRate * 64, 2048000, 3072000, 512000};  // SCK, Hz
        static unsigned k = 0;
        k = (k + 1) % (sizeof kTry / sizeof kTry[0]);
        pio_sm_set_clkdiv(g_pio, g_sm, static_cast<float>(clock_get_hz(clk_sys)) / (2.0f * kTry[k]));
        char line[40];
        std::snprintf(line, sizeof line, "FREQ %lu\n", static_cast<unsigned long>(kTry[k]));
        send_line(line);
      }
      if (ch == 'e') {  // read the data bit on the other clock edge: invert the clock pin
        static bool inverted = false;
        inverted = !inverted;
        gpio_set_outover(kMicSck, inverted ? GPIO_OVERRIDE_INVERT : GPIO_OVERRIDE_NORMAL);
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
      static uint32_t forced_ms = 0;  // "R<ms>\n" from the laptop: record that long, no button
      if (ch == 'R') {
        uint32_t ms = 0;
        for (int c; (c = getchar_timeout_us(200000)) >= '0' && c <= '9';) ms = ms * 10 + uint32_t(c - '0');
        forced_ms = ms ? (ms > kRecordMs ? kRecordMs : ms) : 3000;
      }
      if (button_down() || forced_ms) {
        if (!down_since) down_since = t ? t : 1;
        if (forced_ms) { g_forced_ms = forced_ms; forced_ms = 0; armed = true; down_since = t - 20; }
        if (armed && t - down_since >= 20) {
          armed = false;
          play({{2500, 120}});
          g_play_n = 0;  // a new recording stops any playback (it reuses the buffer)
          level = Level{};
          // The mic keeps running: stopping its clock puts it to sleep, and it sends
          // ~1/4 s of full-scale junk when woken. Just start keeping what it hears.
          if (!g_mic_on || mic_words_in() >= kMonitorWords - kWords) start_monitor();
          rec_w0 = done_words & ~1u;
          done_words = rec_w0; nsamples = 0; overrun = false;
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
    bool released = g_forced_ms ? t - rec_start >= g_forced_ms : up_since && t - up_since >= 30;
    if (!released && done_words - rec_w0 < kWords && t - rec_start < kRecordMs) continue;

    uint32_t expect_words = (t - rec_start) * (kRate * 2 / 1000);
    send_line("DONE\n");
    if (g_forced_ms) g_forced_ms = 0;  // a laptop test: send it, don't play it
    else start_playback(nsamples);  // the robot plays it straight back
    play({{900, 60}, {0, 50}, {900, 60}});
    while (sound_busy()) { sound_tick(); radar_poll(); }  // the double-beep plays out, then the transfer

    if (overrun) send_line("ERR overrun: some sound was lost\n");
    if (done_words - rec_w0 < expect_words / 10 * 9) send_line("ERR mic data stopped early\n");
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
