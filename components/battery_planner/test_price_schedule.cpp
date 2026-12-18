// Host unit test of the price schedule.  build: g++ -O2 -std=c++17 -o tps test_price_schedule.cpp && ./tps
#include "price_schedule.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

using namespace esphome::battery_planner;

// Epoch of a local date/time (Europe/Paris)
static time_t at(int y, int mo, int d, int h, int mi) {
  struct tm tm = {};
  tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d; tm.tm_hour = h; tm.tm_min = mi; tm.tm_isdst = -1;
  return mktime(&tm);
}

static PriceProfile make(const char *id, float off, float peak, int a, int b) {
  // off-peak [a, 1440) and [0, b); peak [b, a)
  PriceProfile p;
  p.id = id;
  p.segments = {{0, (uint16_t) b, off}, {(uint16_t) b, (uint16_t) a, peak}, {(uint16_t) a, 1440, off}};
  return p;
}

static bool eq(float a, float b) { return std::fabs(a - b) < 1e-6f; }

int main() {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);  // Europe/Paris
  tzset();

  PriceSchedule s;
  s.add_profile(make("hp_hc", 0.18f, 0.22f, 23 * 60, 6 * 60));
  s.add_profile(make("tempo_bleu", 0.13f, 0.16f, 22 * 60, 6 * 60));
  s.add_profile(make("tempo_rouge", 0.15f, 0.71f, 22 * 60, 6 * 60));
  assert(s.index_of("tempo_rouge") == 2 && s.index_of("nope") == -1);

  // 1. plain HP/HC with a day starting at midnight
  s.set_day_start_minutes(0);
  s.set_now_index(0); s.set_next_index(0);
  s.advance(at(2026, 12, 18, 12, 0));
  assert(eq(s.price_at(at(2026, 12, 18, 12, 0)), 0.22f));
  assert(eq(s.price_at(at(2026, 12, 18, 23, 0)), 0.18f));
  assert(eq(s.price_at(at(2026, 12, 19, 5, 59)), 0.18f));
  assert(eq(s.price_at(at(2026, 12, 19, 6, 0)), 0.22f));

  // 2. Tempo: day starts at 06:00. Today blue, tomorrow red.
  s.set_day_start_minutes(6 * 60);
  s.set_now_index(1); s.set_next_index(2);
  PriceSchedule t = s;
  t.set_current_ordinal(-1);
  t.advance(at(2026, 12, 18, 10, 0));
  assert(eq(t.price_at(at(2026, 12, 18, 10, 0)), 0.16f));   // blue peak
  assert(eq(t.price_at(at(2026, 12, 18, 23, 0)), 0.13f));   // blue off-peak (22h-6h)
  assert(eq(t.price_at(at(2026, 12, 19, 5, 30)), 0.13f));   // still the blue day before 06:00
  assert(eq(t.price_at(at(2026, 12, 19, 6, 0)), 0.71f));    // red day starts: peak
  assert(eq(t.price_at(at(2026, 12, 19, 23, 0)), 0.15f));   // red off-peak

  // 3. rollover at 06:00 next day: "next" becomes the current profile
  assert(t.advance(at(2026, 12, 19, 6, 5)));
  assert(t.now_index() == 2 && t.next_index() == 2);
  assert(eq(t.price_at(at(2026, 12, 19, 7, 0)), 0.71f));
  assert(!t.advance(at(2026, 12, 19, 9, 0)));                // same tariff day: nothing changes
  assert(t.now_index() == 2);

  // 4. before 06:00 the current tariff day is still the previous date
  PriceSchedule u = s;
  u.set_current_ordinal(-1);
  u.advance(at(2026, 12, 19, 3, 0));
  assert(eq(u.price_at(at(2026, 12, 19, 3, 0)), 0.13f));     // profile "now" (blue) applies at 03:00

  // 5. DST change (2026-03-29 02:00 -> 03:00): ordinals stay exact
  PriceSchedule d = s;
  d.set_current_ordinal(-1);
  d.advance(at(2026, 3, 29, 12, 0));
  assert(d.current_ordinal() == days_from_civil(2026, 3, 29));
  assert(eq(d.price_at(at(2026, 3, 30, 7, 0)), 0.71f));      // next tariff day = red

  // 6. coverage: every minute of every profile returns a price
  for (size_t i = 0; i < s.size(); i++)
    for (int m = 0; m < 1440; m++)
      assert(!std::isnan(s.profile(i).price_at_minute(m)));

  // 7. empty schedule
  PriceSchedule e;
  assert(std::isnan(e.price_at(at(2026, 12, 18, 12, 0))));
  puts("price schedule OK");
  return 0;
}
