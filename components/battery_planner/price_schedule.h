#pragma once
// Named daily price profiles (e.g. HP/HC, Tempo colours) expressed in local time.
// Pure C++ (no ESPHome dependency) so it can be unit-tested on a PC.
#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace esphome {
namespace battery_planner {

/// Half-open interval [start, end) of the local day, in minutes (0..1440), with a constant price.
struct PriceSegment {
  uint16_t start{0};
  uint16_t end{0};
  float price{0};
};

struct PriceProfile {
  std::string id;
  std::vector<PriceSegment> segments;  // sorted, non-overlapping, covering 0..1440 (checked by the YAML schema)

  float price_at_minute(int minute_of_day) const {
    for (const auto &s : this->segments)
      if (minute_of_day >= s.start && minute_of_day < s.end)
        return s.price;
    return NAN;
  }
};

/// Days since 1970-01-01 of a civil date (proleptic Gregorian), Howard Hinnant's algorithm.
inline int32_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int>(doe) - 719468;
}

/// Local broken-down time of an epoch (uses the process time zone, which the ESPHome time component sets).
inline bool local_tm(time_t t, struct tm &out) { return localtime_r(&t, &out) != nullptr; }

/// Ordinal of the tariff day containing the local time `tm`: the local date, minus one while the
/// local time is before `day_start_min` (Tempo days run from 06:00 to 06:00). Exact across DST changes.
inline int32_t tariff_ordinal(const struct tm &tm, int day_start_min) {
  int32_t o = days_from_civil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
  if (tm.tm_hour * 60 + tm.tm_min < day_start_min)
    o -= 1;
  return o;
}

/// Set of profiles plus the two active ones: the profile of the current tariff day and the one
/// of the following days.
class PriceSchedule {
 public:
  bool empty() const { return this->profiles_.empty(); }
  size_t size() const { return this->profiles_.size(); }
  const PriceProfile &profile(size_t i) const { return this->profiles_[i]; }

  void add_profile(PriceProfile p) { this->profiles_.push_back(std::move(p)); }
  void set_day_start_minutes(int m) { this->day_start_min_ = m; }
  int day_start_minutes() const { return this->day_start_min_; }

  int index_of(const std::string &id) const {
    for (size_t i = 0; i < this->profiles_.size(); i++)
      if (this->profiles_[i].id == id)
        return static_cast<int>(i);
    return -1;
  }

  size_t now_index() const { return this->now_; }
  size_t next_index() const { return this->next_; }
  void set_now_index(size_t i) { if (i < this->profiles_.size()) this->now_ = i; }
  void set_next_index(size_t i) { if (i < this->profiles_.size()) this->next_ = i; }

  /// Ordinal of the tariff day the schedule currently refers to (-1 until the first call to `advance`).
  int32_t current_ordinal() const { return this->ordinal_; }
  void set_current_ordinal(int32_t o) { this->ordinal_ = o; }

  /// Moves to the tariff day of `now`: when it is later than the stored one, the "next" profile
  /// becomes the current one. Returns true if the indices or the ordinal changed.
  bool advance(time_t now) {
    struct tm tm;
    if (this->profiles_.empty() || !local_tm(now, tm))
      return false;
    const int32_t o = tariff_ordinal(tm, this->day_start_min_);
    if (this->ordinal_ < 0 || o == this->ordinal_) {
      const bool changed = this->ordinal_ != o;
      this->ordinal_ = o;
      return changed;
    }
    if (o > this->ordinal_)
      this->now_ = this->next_;  // one or several tariff days elapsed: the best guess is the next profile
    this->ordinal_ = o;
    return true;
  }

  /// Price (EUR/kWh) at epoch `t`: profile "now" during the current tariff day, "next" afterwards.
  /// NaN if the schedule is empty.
  float price_at(time_t t) const {
    struct tm tm;
    if (this->profiles_.empty() || !local_tm(t, tm))
      return NAN;
    const int32_t o = tariff_ordinal(tm, this->day_start_min_);
    const size_t idx = (this->ordinal_ < 0 || o <= this->ordinal_) ? this->now_ : this->next_;
    return this->profiles_[idx].price_at_minute(tm.tm_hour * 60 + tm.tm_min);
  }

 private:
  std::vector<PriceProfile> profiles_;
  size_t now_{0}, next_{0};
  int day_start_min_{0};
  int32_t ordinal_{-1};
};

}  // namespace battery_planner
}  // namespace esphome
