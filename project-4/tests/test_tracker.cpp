// Host tests for the people tracker.
#include <cstdio>

#include "rma4/tracker.hpp"

static int g_fail = 0;
#define CHECK(c)                                              \
  do {                                                        \
    if (!(c)) {                                               \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      ++g_fail;                                               \
    }                                                         \
  } while (0)

using rma4::RadarFrame;
using rma4::Target;
using rma4::Tracker;

static Target at(int x, int y) {
  Target t;
  t.present = true;
  t.x_mm = int16_t(x);
  t.y_mm = int16_t(y);
  return t;
}

static int count(const RadarFrame& f) {
  int n = 0;
  for (const Target& t : f.t) n += t.present ? 1 : 0;
  return n;
}

// Feed the same frame n times, with the 1 mm wobble a real person has; return the last output.
static RadarFrame feed(Tracker& tr, const RadarFrame& f, int n) {
  RadarFrame out;
  for (int i = 0; i < n; ++i) {
    RadarFrame w = f;
    for (Target& t : w.t)
      if (t.present) t.x_mm = int16_t(t.x_mm + i % 2);
    out = tr.update(w);
  }
  return out;
}

// Feed the exact same frame n times (no wobble at all).
static RadarFrame feed_frozen(Tracker& tr, const RadarFrame& f, int n) {
  RadarFrame out;
  for (int i = 0; i < n; ++i) out = tr.update(f);
  return out;
}

int main() {
  RadarFrame one;
  one.t[0] = at(100, 1000);

  {  // needs kConfirm frames in a row
    Tracker tr;
    CHECK(count(feed(tr, one, Tracker::kConfirm - 1)) == 0);
    CHECK(count(tr.update(one)) == 1);
  }
  {  // held through short dropouts, gone after longer ones
    Tracker tr;
    feed(tr, one, Tracker::kConfirm);
    RadarFrame empty;
    CHECK(count(feed(tr, empty, Tracker::kMiss)) == 1);
    CHECK(count(tr.update(empty)) == 0);
    CHECK(count(tr.update(one)) == 0);  // must confirm again
  }
  {  // a flickering reflection (seen 1 frame in 5) never confirms
    Tracker tr;
    RadarFrame empty;
    int shown = 0;
    for (int k = 0; k < 50; ++k) shown += count(tr.update(k % 5 == 0 ? one : empty));
    CHECK(shown == 0);
  }
  {  // distance cap
    Tracker tr;
    tr.max_mm = 900;
    CHECK(count(feed(tr, one, 20)) == 0);  // 1005 mm away
    tr.max_mm = 1500;
    CHECK(count(feed(tr, one, 20)) == 1);
  }
  {  // two targets 300 mm apart are one person; the older one stays
    Tracker tr;
    feed(tr, one, 15);
    RadarFrame two = one;
    two.t[1] = at(350, 1150);
    RadarFrame out = feed(tr, two, 15);
    CHECK(count(out) == 1);
    CHECK(out.t[0].present);
  }
  {  // two people 1 m apart both stay
    Tracker tr;
    RadarFrame two;
    two.t[0] = at(-500, 1200);
    two.t[1] = at(500, 1200);
    CHECK(count(feed(tr, two, 15)) == 2);
  }
  {  // echo: straight behind and much farther is dropped
    Tracker tr;
    RadarFrame two;
    two.t[0] = at(100, 1000);
    two.t[1] = at(180, 1800);
    RadarFrame out = feed(tr, two, 15);
    CHECK(count(out) == 1);
    CHECK(out.t[0].present);
  }
  {  // smoothing converges to the reading
    Tracker tr;
    RadarFrame out = feed(tr, one, 40);
    CHECK(out.t[0].x_mm >= 100 && out.t[0].x_mm <= 101 && out.t[0].y_mm == 1000);
  }
  {  // a target frozen to the mm is a ghost: dropped once frozen, back when it moves
    Tracker tr;
    CHECK(count(feed(tr, one, 15)) == 1);
    CHECK(count(feed_frozen(tr, one, Tracker::kFrozen + Tracker::kMiss + 1)) == 0);
    CHECK(count(feed_frozen(tr, one, 50)) == 0);
    CHECK(count(feed(tr, one, Tracker::kConfirm + 1)) == 1);
  }
  if (g_fail) return 1;
  std::printf("tracker: all passed\n");
  return 0;
}
