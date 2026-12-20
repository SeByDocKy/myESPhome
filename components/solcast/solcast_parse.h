#pragma once
// Parsing of a Solcast "rooftop_sites/<id>/forecasts" response, read as a stream.
//
// The response of a hobbyist account holds up to 14 days of 30 min values (about 125 bytes each), far more than
// the planner needs and more than comfortably fits in the heap of an ESP32 next to a TLS session. The parser is
// therefore fed with the chunks as they arrive, keeps one forecast entry at a time, and stops (the caller can
// then close the connection) as soon as the values read cover `max_span_s` seconds.
//
// Expected body (units: kW, average over the period that ends at period_end):
//   {"forecasts":[{"pv_estimate":0.0,"pv_estimate10":0.0,"pv_estimate90":0.0,
//                  "period_end":"2026-12-20T07:30:00.0000000Z","period":"PT30M"}, ...]}
//
// Depends only on ArduinoJson, so it can be unit-tested on a PC (test_solcast_parse.cpp).
#include <ArduinoJson.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

namespace esphome {
namespace solcast {

/// Days since 1970-01-01 of a civil date (proleptic Gregorian, H. Hinnant's algorithm).
inline int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

/// Seconds since the epoch of broken-down time read as UTC (no time zone involved).
inline time_t epoch_from_tm_utc(const struct tm &t) {
  return static_cast<time_t>(days_from_civil(t.tm_year + 1900, static_cast<unsigned>(t.tm_mon + 1),
                                             static_cast<unsigned>(t.tm_mday)) *
                                 86400 +
                             t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec);
}

/// "2026-12-20T07:30:00.0000000Z", "2026-12-20T07:30:00+00:00", "2026-12-20T08:30:00+01:00" -> epoch (UTC).
/// A string without designator is read as UTC.
inline bool parse_iso_utc(const char *s, time_t &out) {
  if (s == nullptr)
    return false;
  int y, mo, d, h, mi, sec;
  int used = 0;
  if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &sec, &used) != 6 || used != 19)
    return false;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 60)
    return false;
  const char *p = s + used;
  if (*p == '.') {
    p++;
    while (*p >= '0' && *p <= '9')
      p++;
  }
  int offset_s = 0;
  if (*p == 'Z' || *p == 'z' || *p == '\0') {
    // UTC
  } else if (*p == '+' || *p == '-') {
    int oh, om;
    if (sscanf(p + 1, "%2d:%2d", &oh, &om) != 2)
      return false;
    offset_s = (oh * 3600 + om * 60) * (*p == '-' ? -1 : 1);
  } else {
    return false;
  }
  struct tm t = {};
  t.tm_year = y - 1900;
  t.tm_mon = mo - 1;
  t.tm_mday = d;
  t.tm_hour = h;
  t.tm_min = mi;
  t.tm_sec = sec;
  out = epoch_from_tm_utc(t) - offset_s;
  return true;
}

/// ISO 8601 duration of a period: "PT30M", "PT60M", "PT1H", "PT1H30M", "PT900S" -> seconds.
inline bool parse_iso_period(const char *s, uint32_t &out) {
  if (s == nullptr || s[0] != 'P' || s[1] != 'T')
    return false;
  uint32_t total = 0;
  const char *p = s + 2;
  bool any = false;
  while (*p != '\0') {
    char *end = nullptr;
    const unsigned long v = strtoul(p, &end, 10);
    if (end == p)
      return false;
    switch (*end) {
      case 'H':
        total += static_cast<uint32_t>(v) * 3600;
        break;
      case 'M':
        total += static_cast<uint32_t>(v) * 60;
        break;
      case 'S':
        total += static_cast<uint32_t>(v);
        break;
      default:
        return false;
    }
    any = true;
    p = end + 1;
  }
  if (!any || total == 0)
    return false;
  out = total;
  return true;
}

/// Which of the three Solcast estimates feeds the forecast.
enum Estimate : uint8_t { ESTIMATE_MEDIAN = 0, ESTIMATE_P10 = 1, ESTIMATE_P90 = 2 };

struct SolcastSeries {
  // W, mean power over each step (Solcast gives kW). p10 / p90 equal p50 when the API does not send them.
  std::vector<float> p50, p10, p90;
  time_t first{0};      // epoch (UTC) of the start of the first value
  uint32_t step{1800};  // seconds
  const std::vector<float> &pick(uint8_t e) const {
    return e == ESTIMATE_P10 ? this->p10 : (e == ESTIMATE_P90 ? this->p90 : this->p50);
  }
};

class SolcastStreamParser {
 public:
  /// `max_span_s`: stop once the values read cover that many seconds of forecast.
  explicit SolcastStreamParser(uint32_t max_span_s) : max_span_(max_span_s) {}

  /// Feed a chunk of the body. Returns false when the caller can stop reading: enough entries were read, or the
  /// body is not what we expect (finish() then says why).
  bool feed(const char *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
      if (!this->error_.empty() || this->full_)
        return false;
      const char c = data[i];
      if (this->in_str_) {
        if (this->cap_ && !this->push_(c))
          return false;
        if (this->esc_)
          this->esc_ = false;
        else if (c == '\\')
          this->esc_ = true;
        else if (c == '"')
          this->in_str_ = false;
        continue;
      }
      switch (c) {
        case '"':
          this->in_str_ = true;
          if (this->cap_ && !this->push_(c))
            return false;
          break;
        case '{':
        case '[':
          this->depth_++;
          if (!this->cap_ && this->depth_ == 3 && c == '{') {
            this->cap_ = true;  // an element of the "forecasts" array
            this->buf_.clear();
          }
          if (this->cap_ && !this->push_(c))
            return false;
          break;
        case '}':
        case ']':
          if (this->cap_ && !this->push_(c))
            return false;
          this->depth_--;
          if (this->cap_ && this->depth_ == 2) {
            this->cap_ = false;
            if (!this->entry_())
              return false;
            if (this->p50_.size() * static_cast<size_t>(this->step_) >= this->max_span_)
              this->full_ = true;
          }
          break;
        default:
          if (this->cap_ && static_cast<unsigned char>(c) > ' ' && !this->push_(c))
            return false;
      }
    }
    return this->error_.empty() && !this->full_;
  }

  /// To call once the body is over (or after feed() returned false).
  bool finish(SolcastSeries &out, std::string &error) const {
    if (!this->error_.empty()) {
      error = this->error_;
      return false;
    }
    if (this->p50_.empty()) {
      error = "no forecast entries in the response";
      return false;
    }
    if (!this->field_seen_) {
      error = "field 'pv_estimate' not found in the response";
      return false;
    }
    if (!this->full_ && this->depth_ != 0) {
      error = "truncated response";
      return false;
    }
    out.p50 = this->p50_;
    out.p10 = this->p10_;
    out.p90 = this->p90_;
    out.first = this->first_;
    out.step = this->step_;
    return true;
  }

 protected:
  static constexpr size_t MAX_ENTRY_BYTES = 768;

  bool push_(char c) {
    if (this->buf_.size() >= MAX_ENTRY_BYTES) {
      this->error_ = "forecast entry too large";
      return false;
    }
    this->buf_.push_back(c);
    return true;
  }

  bool entry_() {
    JsonDocument doc;
    if (deserializeJson(doc, this->buf_)) {
      this->error_ = "invalid JSON in a forecast entry";
      return false;
    }
    const char *pe = doc["period_end"] | static_cast<const char *>(nullptr);
    if (pe == nullptr)
      return true;  // not a forecast entry
    time_t end;
    if (!parse_iso_utc(pe, end)) {
      this->error_ = "invalid period_end";
      return false;
    }
    uint32_t step = 1800;
    const char *per = doc["period"] | static_cast<const char *>(nullptr);
    if (per != nullptr && !parse_iso_period(per, step)) {
      this->error_ = "invalid period";
      return false;
    }
    if (this->p50_.empty()) {
      this->step_ = step;
      this->first_ = end - static_cast<time_t>(step);
    } else if (step != this->step_) {
      this->error_ = "the period changes inside the forecast";
      return false;
    } else if (end != this->last_end_ + static_cast<time_t>(this->step_)) {
      this->error_ = "gap in the forecast";
      return false;
    }
    this->last_end_ = end;
    JsonVariantConst v = doc["pv_estimate"];
    if (!v.isNull())
      this->field_seen_ = true;
    const float w50 = std::max((v.isNull() ? 0.0f : v.as<float>()) * 1000.0f, 0.0f);
    JsonVariantConst v10 = doc["pv_estimate10"];
    JsonVariantConst v90 = doc["pv_estimate90"];
    this->p50_.push_back(w50);
    this->p10_.push_back(v10.isNull() ? w50 : std::max(v10.as<float>() * 1000.0f, 0.0f));
    this->p90_.push_back(v90.isNull() ? w50 : std::max(v90.as<float>() * 1000.0f, 0.0f));
    return true;
  }

  uint32_t max_span_;
  std::string buf_;
  std::string error_;
  std::vector<float> p50_, p10_, p90_;
  time_t first_{0}, last_end_{0};
  uint32_t step_{1800};
  int depth_{0};
  bool in_str_{false}, esc_{false}, cap_{false}, full_{false}, field_seen_{false};
};

}  // namespace solcast
}  // namespace esphome
