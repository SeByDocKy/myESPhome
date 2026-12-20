#pragma once
// Update schedule and API quota arithmetic of the solcast component, free of any ESPHome dependency
// (unit-tested on a PC by test_solcast_schedule.cpp).
//
// A Solcast hobbyist account has a small daily quota (10 requests per UTC day for accounts created recently) and
// every rooftop site costs one request per update. The updates are therefore spread over a window of the local
// day (the quota is the only thing that matters, the forecast covers the next days at every call).
#include <algorithm>
#include <cstdint>
#include <ctime>

namespace esphome {
namespace solcast {

/// Day number of an epoch in UTC: the Solcast quota is reset at 00:00 UTC.
inline uint32_t utc_day(time_t t) { return static_cast<uint32_t>(t / 86400); }

/// Number of complete updates (all sites) that fit in the part of the quota kept for the schedule.
inline uint32_t updates_per_day(uint32_t api_limit, uint32_t reserved, uint32_t n_sites) {
  if (n_sites == 0 || api_limit <= reserved)
    return 0;
  return (api_limit - reserved) / n_sites;
}

/// Interval between two scheduled updates: the window [first_hour, last_hour) split into `updates` parts.
inline uint32_t update_interval_s(uint32_t first_hour, uint32_t last_hour, uint32_t updates) {
  if (updates == 0 || last_hour <= first_hour)
    return 0;
  return std::max<uint32_t>(((last_hour - first_hour) * 3600u) / updates, 1800u);
}

/// Time of the next scheduled update: `last_fetch + interval`, moved to the start of the window when it falls
/// outside of it. `utc_offset(t)` gives the offset of the local time zone at the epoch t (seconds, east positive).
template <typename OffsetFn>
time_t next_due(time_t last_fetch, uint32_t interval_s, uint32_t first_hour, uint32_t last_hour,
                OffsetFn utc_offset) {
  const time_t t = last_fetch + static_cast<time_t>(interval_s);
  const int32_t off = utc_offset(t);
  const int64_t local = static_cast<int64_t>(t) + off;
  const int64_t sod = ((local % 86400) + 86400) % 86400;
  const uint32_t hour = static_cast<uint32_t>(sod / 3600);
  if (hour >= first_hour && hour < last_hour)
    return t;
  const int64_t day_start = local - sod;
  const int64_t target_local = hour < first_hour ? day_start + first_hour * 3600LL
                                                 : day_start + 86400 + first_hour * 3600LL;
  return static_cast<time_t>(target_local - utc_offset(static_cast<time_t>(target_local - off)));
}

}  // namespace solcast
}  // namespace esphome
