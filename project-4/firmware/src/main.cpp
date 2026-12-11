// Project 4: the desk buddy. Project 3's meeting alert (Wi-Fi, calendar,
// buzzer; all behaviour in ../../project-3/shared/rma3) plus the touch screen
// and radar (buddy.cpp). The knob and the RGB LED are gone: volume is fixed for
// now, and the screen shows the meeting colour.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "lwip/apps/mdns.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/tcp.h"
#include "pico/cyw43_arch.h"
#include "pico/flash.h"
#include "pico/rand.h"
#include "pico/stdlib.h"
#include "buddy.hpp"
#include "pins.hpp"
#include "rma3/device.hpp"
#include "rma3/wifi.hpp"

namespace {

constexpr uint16_t kPort = 4242;
// Wi-Fi settings live in the last 4 KB sector of the 4 MB flash.
constexpr uint32_t kFlashOffset = PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE;

rma3::Device g_dev;
rma3::Tone g_tone;
uint32_t g_chirp_until = 0;  // a short beep when the screen is touched
// Where the knob would be: about 70 %, in raw ADC counts.
constexpr uint16_t kFixedKnobRaw = 2850;

uint32_t now_ms() { return to_ms_since_boot(get_absolute_time()); }

// ---------------------------------------------------------------- outputs

// All sound now comes out of the speaker amp on GP28; the buzzer pin is held low.
//
// GP28 runs PWM at ~586 kHz (wrap 255), far above hearing: the amp and the
// speaker only follow its average, so the 0-255 level is the sound wave. A
// second, pin-less PWM slice wraps 24,000 times a second and its interrupt
// sets the next level: a speech sample from the laptop if there is one
// ("!pcm N" + N raw bytes, unsigned 8-bit, 24 kHz), else a square-wave tone
// (alerts, game sounds, "!tone"), else silence at mid-level (128).
namespace amp {
constexpr uint kTimerSlice = NUM_PWM_SLICES - 1;  // slice 11: no pin on the Pico 2 W
constexpr uint32_t kRate = 24000;
constexpr uint32_t kBufSize = 32768;  // 1.4 s of speech
uint8_t g_buf[kBufSize];
volatile uint32_t g_rd = 0, g_wr = 0;  // ring buffer: the IRQ reads, the main loop writes
volatile uint32_t g_inc = 0, g_amp = 0;  // tone: phase step per sample, half-swing (0-127)
volatile uint32_t g_underruns = 0;
uint32_t g_tone_vol = 100;  // "!tvol N": loudness of all tones, 0-100 % (robot-prime's mixer)
uint16_t g_last_hz = 0, g_last_volume = 0;
uint32_t g_phase = 0, g_idle = 0;  // g_idle ramps 0 -> 128 after boot so it doesn't pop
volatile bool g_had_speech = false;
uint g_slice, g_chan;

void __not_in_flash_func(on_sample)() {
  pwm_clear_irq(kTimerSlice);
  uint32_t level;
  uint32_t rd = g_rd;
  if (rd != g_wr) {
    level = g_buf[rd];
    g_rd = (rd + 1) & (kBufSize - 1);
    g_had_speech = true;
  } else {
    if (g_had_speech) { g_had_speech = false; g_underruns = g_underruns + 1; }
    if (g_idle < 128 * 16) ++g_idle;
    uint32_t mid = g_idle / 16;
    if (g_inc) {
      g_phase += g_inc;
      level = (g_phase & 0x80000000u) ? mid + g_amp : mid - g_amp;
    } else {
      level = mid;
    }
  }
  pwm_set_chan_level(g_slice, g_chan, uint16_t(level));
}

void init() {
  g_slice = pwm_gpio_to_slice_num(pins::kAmp);
  g_chan = pwm_gpio_to_channel(pins::kAmp);
  pwm_config c = pwm_get_default_config();
  pwm_config_set_wrap(&c, 255);
  pwm_init(g_slice, &c, true);
  pwm_set_chan_level(g_slice, g_chan, 0);
  gpio_set_function(pins::kAmp, GPIO_FUNC_PWM);

  pwm_config tc = pwm_get_default_config();
  pwm_config_set_wrap(&tc, clock_get_hz(clk_sys) / kRate - 1);
  pwm_init(kTimerSlice, &tc, false);
  pwm_clear_irq(kTimerSlice);
  pwm_set_irq_enabled(kTimerSlice, true);
  irq_set_exclusive_handler(PWM_DEFAULT_IRQ_NUM(), on_sample);
  irq_set_enabled(PWM_DEFAULT_IRQ_NUM(), true);
  pwm_set_enabled(kTimerSlice, true);
}

// volume: the old buzzer duty in permille (500 = loudest) -> half-swing up to 127 (full)
void tone(uint16_t hz, uint16_t volume) {
  g_last_hz = hz, g_last_volume = volume;
  uint32_t a = (volume >= 500 ? 127 : volume * 127u / 500u) * g_tone_vol / 100u;
  if (hz == 0 || a == 0) { g_inc = 0; return; }
  g_amp = a;
  g_inc = uint32_t((uint64_t(hz) << 32) / kRate);
}

void set_tone_volume(int pct) {
  g_tone_vol = uint32_t(pct < 0 ? 0 : (pct > 100 ? 100 : pct));
  tone(g_last_hz, g_last_volume);
}

uint32_t space() { return (g_rd - g_wr - 1) & (kBufSize - 1); }
void push(uint8_t b) {
  if (space() == 0) return;  // laptop ran too far ahead: drop
  g_buf[g_wr] = b;
  g_wr = (g_wr + 1) & (kBufSize - 1);
}
void stop() { g_wr = g_rd; }  // drop queued speech (main loop only)
}  // namespace amp

// ---------------------------------------------------------------- servos
// Pan-tilt head: two 9 g servos on one PWM slice (GP26/GP27), 50 Hz, level = pulse
// width in microseconds. No pulses until the first "!look", so the head stays limp at
// boot. It moves at a set speed, so a far target doesn't jerk the head. The easing
// runs from a 10 ms hardware timer, not the main loop: a screen redraw holds the loop
// for up to ~100 ms, and stepping from there made the head move in ~10 Hz hops.
namespace servo {
constexpr int kMinUs = 600, kMaxUs = 2400, kMidUs = 1500;
int g_speed = 1000;   // top speed, microseconds of pulse width per second: about 90 degrees a second
int g_accel = 1500;   // us/s/s: 90 deg/s is reached in about 0.66 s; gentle enough that a
                      // slider pausing for a moment mid-drag doesn't make the head stop and start
int g_us[2] = {kMidUs, kMidUs}, g_target[2] = {kMidUs, kMidUs};
float g_pos[2] = {kMidUs, kMidUs}, g_vel[2] = {0, 0};  // eased position and its speed (us/s)
bool g_on = false;
uint64_t g_last = 0;

void write() {
  uint slice = pwm_gpio_to_slice_num(pins::kServoPan);
  pwm_set_both_levels(slice, uint16_t(g_on ? g_us[0] : 0), uint16_t(g_on ? g_us[1] : 0));
}

void init() {
  pwm_config c = pwm_get_default_config();
  pwm_config_set_clkdiv(&c, float(clock_get_hz(clk_sys)) / 1e6f);  // 1 tick = 1 us
  pwm_config_set_wrap(&c, 19999);                                  // 20 ms frame
  pwm_init(pwm_gpio_to_slice_num(pins::kServoPan), &c, true);
  write();
  gpio_set_function(pins::kServoPan, GPIO_FUNC_PWM);
  gpio_set_function(pins::kServoTilt, GPIO_FUNC_PWM);
}

// Pulse widths in microseconds; out-of-range values are clamped. speed is in
// microseconds per second (0 = keep the current speed). A new target mid-move keeps
// the head's current speed, so a stream of targets (a dragged slider) stays smooth.
void look(int pan_us, int tilt_us, int speed = 0) {
  uint32_t irq = save_and_disable_interrupts();  // the timer reads these
  if (speed > 0) g_speed = speed < 50 ? 50 : (speed > 20000 ? 20000 : speed);
  int v[2] = {pan_us, tilt_us};
  for (int i = 0; i < 2; ++i)
    g_target[i] = v[i] < kMinUs ? kMinUs : (v[i] > kMaxUs ? kMaxUs : v[i]);
  if (!g_on) {  // the first pulse can't be eased: the servo's position is unknown
    for (int i = 0; i < 2; ++i) g_us[i] = g_target[i], g_pos[i] = float(g_target[i]), g_vel[i] = 0;
    g_on = true;
  }
  write();
  restore_interrupts(irq);
}

void set_accel(int a) { g_accel = a < 200 ? 200 : (a > 100000 ? 100000 : a); }

void off() {
  uint32_t irq = save_and_disable_interrupts();
  g_on = false;
  g_vel[0] = g_vel[1] = 0;
  write();
  restore_interrupts(irq);
}

// Each axis speeds up at g_accel to g_speed, and slows down in time to stop on target.
void tick(uint64_t now_us) {
  float dt = float(now_us - g_last) * 1e-6f;
  g_last = now_us;
  if (!g_on) return;
  if (dt > 0.1f) dt = 0.1f;  // after a stall, don't lurch
  float a = float(g_accel), vmax = float(g_speed);
  for (int i = 0; i < 2; ++i) {
    float d = float(g_target[i]) - g_pos[i];
    if (d > -0.5f && d < 0.5f && g_vel[i] > -a * dt && g_vel[i] < a * dt) {
      g_pos[i] = float(g_target[i]), g_vel[i] = 0;
    } else {
      float stop = sqrtf(2.f * a * (d < 0 ? -d : d));  // fastest speed that can still stop in time
      float want = (d < 0 ? -1.f : 1.f) * (stop < vmax ? stop : vmax);
      float dv = want - g_vel[i], lim = a * dt;
      g_vel[i] += dv > lim ? lim : (dv < -lim ? -lim : dv);
      float next = g_pos[i] + g_vel[i] * dt;
      if ((float(g_target[i]) - next) * d < 0 && (g_vel[i] > 0) == (d > 0)) next = float(g_target[i]), g_vel[i] = 0;
      g_pos[i] = next;
    }
    g_us[i] = int(g_pos[i] + 0.5f);
  }
  write();
}

repeating_timer g_timer;
bool on_timer(repeating_timer*) {
  tick(time_us_64());
  return true;
}
void start() { add_repeating_timer_ms(-10, on_timer, nullptr, &g_timer); }
}  // namespace servo

void buzzer_init() {  // the buzzer is retired: keep its pin low
  gpio_init(pins::kBuzzer);
  gpio_put(pins::kBuzzer, false);
  gpio_set_dir(pins::kBuzzer, GPIO_OUT);
  amp::init();
  servo::init();
  servo::start();
}

void apply_outputs() {
  rma3::Tone t = g_dev.tone();
  if (t.hz == 0) {  // alerts win, then game sounds, then the touch chirp
    uint16_t hz = buddy::sound_hz(now_ms());
    if (hz) t = rma3::Tone{hz, 250};
    else if (now_ms() < g_chirp_until) t = rma3::Tone{2200, 150};
  }
  if (uint16_t hz = buddy::amp_hz(now_ms())) t = rma3::Tone{hz, 500};  // "!tone" test note
  if (t.hz != g_tone.hz || t.duty_permille != g_tone.duty_permille) {
    g_tone = t;
    amp::tone(t.hz, t.duty_permille);
  }
}

// ---------------------------------------------------------------- network

bool g_wifi_ok = false;  // the CYW43 chip started
rma3::StoredRecord g_record;  // Wi-Fi settings + pairing key, as saved in flash
rma3::WifiSupervisor g_sup;

// One TCP client at a time. lwIP callbacks run inside cyw43_arch_poll(), in
// the main loop, so no locking is needed.
tcp_pcb* g_client = nullptr;
uint32_t g_client_since = 0, g_client_rx = 0;  // ms: accepted, last bytes in
uint8_t g_rx[512];
size_t g_rx_head = 0, g_rx_len = 0;

struct netif* sta_netif() { return &cyw43_state.netif[CYW43_ITF_STA]; }

void drop_client() {
  if (!g_client) return;
  tcp_arg(g_client, nullptr);
  tcp_recv(g_client, nullptr);
  tcp_err(g_client, nullptr);
  if (tcp_close(g_client) != ERR_OK) tcp_abort(g_client);
  g_client = nullptr;
  g_rx_len = 0;
}

err_t on_recv(void*, tcp_pcb* pcb, pbuf* p, err_t) {
  if (pcb != g_client) {
    if (p) pbuf_free(p);
    return ERR_OK;
  }
  if (!p) {  // client closed
    drop_client();
    return ERR_OK;
  }
  if (p->tot_len > sizeof g_rx - g_rx_len) return ERR_MEM;  // lwIP offers it again later
  g_client_rx = now_ms();
  for (pbuf* q = p; q; q = q->next) {
    const uint8_t* d = static_cast<const uint8_t*>(q->payload);
    for (u16_t i = 0; i < q->len; ++i) g_rx[(g_rx_head + g_rx_len++) % sizeof g_rx] = d[i];
  }
  tcp_recved(pcb, p->tot_len);
  pbuf_free(p);
  return ERR_OK;
}

void on_err(void*, err_t) {  // lwIP already freed the pcb
  g_client = nullptr;
  g_rx_len = 0;
}

err_t on_accept(void*, tcp_pcb* pcb, err_t err) {
  if (err != ERR_OK || !pcb) return ERR_VAL;
  // A paired Mac that is actively talking keeps the robot; a newcomer can't
  // kick it off. Otherwise the newest connection wins (the work laptop can
  // take over once the personal Mac's app is quit or asleep).
  uint32_t t = now_ms();
  if (g_client && g_dev.net_authed() && t - g_client_rx < 5000) {
    tcp_abort(pcb);
    return ERR_ABRT;
  }
  drop_client();
  g_client = pcb;
  g_client_since = g_client_rx = t;
  g_rx_head = g_rx_len = 0;
  rng_128_t nonce;
  get_rand_128(&nonce);
  g_dev.begin_net_session(reinterpret_cast<const uint8_t*>(&nonce));
  ip_set_option(pcb, SOF_KEEPALIVE);  // notice a Mac that vanished
  pcb->keep_idle = 10000;
  pcb->keep_intvl = 2000;
  pcb->keep_cnt = 3;
  tcp_nagle_disable(pcb);
  tcp_recv(pcb, on_recv);
  tcp_err(pcb, on_err);
  return ERR_OK;
}

void server_start() {
  tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
  if (!pcb) return;
  if (tcp_bind(pcb, IP_ANY_TYPE, kPort) != ERR_OK) {
    tcp_close(pcb);
    return;
  }
  tcp_pcb* listener = tcp_listen_with_backlog(pcb, 1);
  if (!listener) {
    tcp_close(pcb);
    return;
  }
  tcp_accept(listener, on_accept);
}

void net_reply(const char* reply) {
  if (!g_client) return;
  size_t n = std::strlen(reply);
  if (tcp_sndbuf(g_client) < n + 2) return;  // client is not reading; it will time out
  tcp_write(g_client, reply, n, TCP_WRITE_FLAG_COPY | TCP_WRITE_FLAG_MORE);
  tcp_write(g_client, "\r\n", 2, TCP_WRITE_FLAG_COPY);
  tcp_output(g_client);
}

void mdns_txt(struct mdns_service* service, void*) {
  mdns_resp_add_service_txtitem(service, "v=3", 3);
}

void mdns_start() {
  mdns_resp_init();
  mdns_resp_add_netif(sta_netif(), "rma");
  mdns_resp_add_service(sta_netif(), "Robot Meeting Alert", "_rma", DNSSD_PROTO_TCP, kPort, mdns_txt,
                        nullptr);
}

rma3::WifiLink link_status() {
  switch (cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA)) {
    case CYW43_LINK_UP: return rma3::WifiLink::Up;
    case CYW43_LINK_JOIN:
    case CYW43_LINK_NOIP: return rma3::WifiLink::Joining;
    case CYW43_LINK_FAIL:
    case CYW43_LINK_NONET:
    case CYW43_LINK_BADAUTH: return rma3::WifiLink::Failed;
    default: return rma3::WifiLink::Down;
  }
}

void join() {
  cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
  const rma3::WifiCreds& c = g_record.creds;
  bool open = c.pass[0] == '\0';
  cyw43_arch_wifi_connect_async(c.ssid, open ? nullptr : c.pass,
                                open ? CYW43_AUTH_OPEN : CYW43_AUTH_WPA2_MIXED_PSK);
}

// Onboard LED: off = no Wi-Fi settings, blinking = joining, solid = connected.
void status_led(uint32_t t) {
  static int last = -1;
  int on = 0;
  switch (g_sup.status()) {
    case rma3::kNetUp: on = 1; break;
    case rma3::kNetJoining:
    case rma3::kNetFailed: on = (t / 250) % 2; break;
    default: on = 0;
  }
  if (on != last) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
    last = on;
  }
}

void net_service(uint32_t t) {
  if (!g_wifi_ok) return;
  cyw43_arch_poll();
  // Five seconds to prove the pairing key, or the connection is closed.
  if (g_client && !g_dev.net_authed() && t - g_client_since > 5000) drop_client();
  if (g_sup.tick(t, link_status())) join();
  if (g_sup.take_came_up()) mdns_resp_restart(sta_netif());
  static rma3::NetStatus last = rma3::kNetNone;
  static uint32_t last_ip = 0;
  uint32_t ip = netif_ip4_addr(sta_netif())->addr;
  if (g_sup.status() != last || ip != last_ip) {
    last = g_sup.status();
    last_ip = ip;
    g_dev.set_net(last, last == rma3::kNetUp ? ip4addr_ntoa(netif_ip4_addr(sta_netif())) : "-");
  }
  status_led(t);
}

// ---------------------------------------------------------------- flash

const uint8_t* flash_record() {
  return reinterpret_cast<const uint8_t*>(XIP_BASE + kFlashOffset);
}

struct FlashJob {
  uint8_t page[rma3::kWifiRecordSize];
};

void flash_job(void* arg) {
  auto* job = static_cast<FlashJob*>(arg);
  flash_range_erase(kFlashOffset, FLASH_SECTOR_SIZE);
  flash_range_program(kFlashOffset, job->page, sizeof job->page);
}

// Only ever reached from USB-only commands: WIFIGO, WIFICLR and KEY.
void handle_flash_actions() {
  rma3::StoredRecord next = g_record;
  rma3::WifiCreds c;
  rma3::WifiAction a = g_dev.take_wifi_action(&c);
  bool wifi_changed = a != rma3::WifiAction::None;
  if (a == rma3::WifiAction::Save) {
    next.creds = c;
    next.has_creds = true;
  } else if (a == rma3::WifiAction::Clear) {
    next.creds = rma3::WifiCreds{};
    next.has_creds = false;
  }
  uint8_t key[16];
  bool key_changed = g_dev.take_new_key(key);
  if (key_changed) {
    std::memcpy(next.key, key, sizeof key);
    next.has_key = true;
  }
  if (!wifi_changed && !key_changed) return;

  FlashJob job{};
  rma3::encode_record(next, job.page);
  watchdog_enable(2000, true);   // a sector erase can take up to ~400 ms
  int rc = flash_safe_execute(flash_job, &job, 100);
  watchdog_enable(500, true);
  g_tone = rma3::Tone{};
  if (rc != PICO_OK) return;
  g_record = next;
  if (wifi_changed) {
    if (!g_record.has_creds && g_wifi_ok) cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    g_sup.set_have_creds(g_record.has_creds, now_ms());
  }
}

// ---------------------------------------------------------------- loop

void service() {
  uint32_t t = now_ms();
  net_service(t);
  g_dev.tick(t, stdio_usb_connected() || g_client != nullptr);
  apply_outputs();
  watchdog_update();
}

}  // namespace

int main() {
  buzzer_init();  // buzzer pin low before anything else so the coil never sees DC
  stdio_init_all();
  g_record = rma3::decode_record(flash_record());
  g_dev.set_key(g_record.has_key ? g_record.key : nullptr);

  // Starting the Wi-Fi chip blocks for a while, so it happens before the
  // watchdog is armed, and always (so WIFIGO never starts it inside the loop).
  if (cyw43_arch_init_with_country(CYW43_COUNTRY_CANADA) == 0) {
    g_wifi_ok = true;
    cyw43_arch_enable_sta_mode();
    server_start();
    mdns_start();
    g_sup.set_have_creds(g_record.has_creds, now_ms());
  }
  buddy::init();
  watchdog_enable(500, true);  // a hung firmware resets, which releases the buzzer

  char reply[rma3::Device::kMaxReply];
  uint32_t next_knob = 0;
  for (;;) {
    uint32_t t = now_ms();
    if (static_cast<int32_t>(t - next_knob) >= 0) {
      g_dev.knob_sample(kFixedKnobRaw);
      next_knob = t + 10;
    }
    service();
    {
      // The screen shows the colour the RGB LED used to (undo the LED's red balance).
      uint32_t r = (g_dev.led_level(0) >> 8) * 255u / rma3::Device::kDefaultBalance[0];
      uint8_t g = g_dev.led_level(1) >> 8, b = g_dev.led_level(2) >> 8;
      if (buddy::tick(now_ms(), r > 255 ? 255 : uint8_t(r), g, b)) g_chirp_until = now_ms() + 35;
    }
    static int pcm_left = 0;  // raw speech bytes still to come after "!pcm N"
    static uint32_t pcm_at = 0;
    if (pcm_left > 0 && now_ms() - pcm_at > 500) pcm_left = 0;  // a lost block: resync on text
    for (int n = 0; n < 16384; ++n) {  // bounded USB drain per iteration (speech arrives ~24 KB/s)
      int c = getchar_timeout_us(0);
      if (c == PICO_ERROR_TIMEOUT) break;
      if (pcm_left > 0) {
        amp::push(uint8_t(c));
        --pcm_left;
        pcm_at = now_ms();
        continue;
      }
      // "!..." lines are desk-buddy debug commands; everything else is protocol v3.
      static char dbg[48];
      static int dbg_n = -1;  // -1 = not in a "!" line
      static bool line_start = true;
      if (line_start && c == '!') {
        dbg_n = 0;
        line_start = false;
        continue;
      }
      if (dbg_n >= 0) {
        if (c == '\r' || c == '\n') {
          dbg[dbg_n] = 0;
          int nb;
          if (sscanf(dbg, "pcm %d", &nb) == 1) pcm_left = nb > 0 && nb <= 8192 ? nb : 0, pcm_at = now_ms();
          else if (strcmp(dbg, "hush") == 0) amp::stop();
          else if (sscanf(dbg, "tvol %d", &nb) == 1) amp::set_tone_volume(nb), printf("tvol %d\n", nb);
          else if (int pu, tu, sp = 0; sscanf(dbg, "look %d %d %d", &pu, &tu, &sp) >= 2) servo::look(pu, tu, sp), printf("look %d %d %d\n", servo::g_target[0], servo::g_target[1], servo::g_speed);
          else if (strcmp(dbg, "limp") == 0) servo::off(), printf("limp\n");
          else if (sscanf(dbg, "saccel %d", &nb) == 1) servo::set_accel(nb), printf("saccel %d\n", servo::g_accel);
          else if (strcmp(dbg, "amp") == 0) printf("amp space %lu underruns %lu\n", (unsigned long)amp::space(), (unsigned long)amp::g_underruns);
          else buddy::command(dbg);
          dbg_n = -1;
          line_start = true;
        } else if (dbg_n < int(sizeof dbg) - 1) {
          dbg[dbg_n++] = static_cast<char>(c);
        }
        continue;
      }
      line_start = (c == '\r' || c == '\n');
      if (g_dev.feed(rma3::Source::Usb, static_cast<char>(c), now_ms(), reply)) {
        service();
        std::printf("%s\n", reply);  // may block up to 20 ms
        service();
      }
    }
    for (int n = 0; n < 256 && g_rx_len > 0; ++n) {  // bounded network drain
      char c = static_cast<char>(g_rx[g_rx_head]);
      g_rx_head = (g_rx_head + 1) % sizeof g_rx;
      --g_rx_len;
      if (g_dev.feed(rma3::Source::Net, c, now_ms(), reply)) net_reply(reply);
    }
    handle_flash_actions();
    sleep_us(500);
  }
}
