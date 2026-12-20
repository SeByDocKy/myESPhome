// Host test of the schedule and quota arithmetic.
// Build: g++ -std=c++17 -o t test_solcast_schedule.cpp && ./t
#include "solcast_schedule.h"

#include <cassert>
#include <cstdio>

using namespace esphome::solcast;

int main() {
  assert(updates_per_day(10, 0, 2) == 5);
  assert(updates_per_day(10, 2, 2) == 4);
  assert(updates_per_day(10, 0, 1) == 10);
  assert(updates_per_day(50, 0, 2) == 25);
  assert(updates_per_day(1, 0, 2) == 0 && updates_per_day(10, 10, 2) == 0 && updates_per_day(10, 0, 0) == 0);

  // 06:00-20:00 split in 5 updates: every 2 h 48
  assert(update_interval_s(6, 20, 5) == 14 * 3600 / 5);
  // never more often than every 30 min, even with a large quota
  assert(update_interval_s(6, 20, 100) == 1800);
  assert(update_interval_s(6, 20, 0) == 0 && update_interval_s(20, 6, 3) == 0);

  assert(utc_day(0) == 0 && utc_day(86399) == 0 && utc_day(86400) == 1);

  // France in winter: UTC+1
  const time_t base_utc = 1797724800;  // 2026-12-20 00:00 UTC
  auto cet = [](time_t) -> int32_t { return 3600; };
  const uint32_t iv = update_interval_s(6, 20, 5);
  // inside the window: simply last + interval
  time_t last = base_utc + 9 * 3600;  // 10:00 local
  assert(next_due(last, iv, 6, 20, cet) == last + iv);
  // after 20:00 local: next day 06:00 local = 05:00 UTC
  last = base_utc + 18 * 3600 + 1800;  // 19:30 local
  assert(next_due(last, iv, 6, 20, cet) == base_utc + 86400 + 5 * 3600);
  // before 06:00 local (e.g. a boot fetch at 03:00 local): the same day 06:00 local = 05:00 UTC
  last = base_utc + 2 * 3600;  // 03:00 local = 02:00 UTC
  assert(next_due(last, 1800, 6, 20, cet) == base_utc + 5 * 3600);
  // a zone east of UTC whose window straddles the UTC midnight (UTC+10, 06:00-20:00 = 20:00-10:00 UTC)
  auto aest = [](time_t) -> int32_t { return 10 * 3600; };
  last = base_utc + 9 * 3600;  // 19:00 local, 09:00 UTC
  // 19:00 + 2 h 48 = 21:48 local is outside the window: moved to 06:00 local on the next day (20:00 UTC)
  assert(next_due(last, iv, 6, 20, aest) == base_utc + 20 * 3600);
  last = base_utc + 2 * 3600;  // 12:00 local, 02:00 UTC: inside
  assert(next_due(last, iv, 6, 20, aest) == last + iv);
  puts("solcast schedule OK");
  return 0;
}
