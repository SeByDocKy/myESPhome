#include "solar_forecast_hub.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <cinttypes>
#include <ctime>

namespace esphome {
namespace solar_forecast {

static const char *const TAG = "solar_forecast";

static bool time_valid_() { return ::time(nullptr) > 1700000000; }

// ---- SolarProvider helpers (need the hub definition) ----
static const std::vector<PlaneSpec> EMPTY_PLANES;
const std::vector<PlaneSpec> &SolarProvider::planes() const {
  return this->hub_ != nullptr ? this->hub_->get_planes() : EMPTY_PLANES;
}
void SolarProvider::submit(ProviderResult &&result) {
  if (this->hub_ != nullptr)
    this->hub_->submit(this, std::move(result));
}

// ---- Hub ----
void SolarForecastHub::add_provider(SolarProvider *p) {
  Slot s;
  s.provider = p;
  this->slots_.push_back(s);
  p->set_hub(this);
}

void SolarForecastHub::add_plane(const std::string &name, float kwp, float tilt, float azimuth, float eff,
                                 float max_power) {
  PlaneSpec p;
  p.name = name;
  p.kwp = kwp;
  p.tilt = tilt;
  p.azimuth = azimuth;
  p.efficiency = eff;
  p.max_power = max_power;
  this->specs_.push_back(p);
  this->planes_.emplace_back();
}

#ifdef USE_SENSOR
void SolarForecastHub::set_plane_power_sensor(size_t idx, sensor::Sensor *s) {
  if (idx < this->planes_.size()) {
    this->planes_[idx].power_sensor = s;
    this->planes_[idx].has_sensor = true;
  }
}
void SolarForecastHub::add_plane_forecast_sensor(const std::string &plane, sensor::Sensor *s) {
  for (size_t i = 0; i < this->specs_.size(); i++)
    if (this->specs_[i].name == plane) {
      this->planes_[i].forecast_sensor = s;
      return;
    }
  ESP_LOGW(TAG, "plane_power: unknown plane '%s'", plane.c_str());
}
#endif

void SolarForecastHub::setup() {
  this->pref_ = global_preferences->make_preference<Persist>(0x534F4C46u);  // "SOLF"
  Persist p{};
  if (this->pref_.load(&p)) {
    for (size_t i = 0; i < this->planes_.size() && i < MAX_PLANES; i++)
      if (p.k[i] >= 0.5f && p.k[i] <= 1.5f)
        this->planes_[i].k = p.k[i];
    if (p.k[MAX_PLANES] >= 0.5f && p.k[MAX_PLANES] <= 1.5f)
      this->k_common_ = p.k[MAX_PLANES];
  }
  this->set_interval("calibrate", 60000, [this]() { this->calibrate_(); });
  this->set_interval("publish", 30000, [this]() { this->publish_(); });
  this->set_interval("save", 600000, [this]() { this->save_(); });
}

void SolarForecastHub::save_() {
  Persist p{};
  for (size_t i = 0; i < MAX_PLANES; i++)
    p.k[i] = i < this->planes_.size() ? this->planes_[i].k : 1.0f;
  p.k[MAX_PLANES] = this->k_common_;
  this->pref_.save(&p);
}

void SolarForecastHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Solar forecast hub:\n"
                "  Efficiency: %.2f, auto-calibrate: %s, max age: %" PRIu32 " s",
                this->efficiency_, YESNO(this->auto_calibrate_), this->max_age_s_);
  if (this->max_power_ > 0)
    ESP_LOGCONFIG(TAG, "  Total max power: %.0f W", this->max_power_);
  for (auto &s : this->slots_)
    ESP_LOGCONFIG(TAG, "  Provider: %s", s.provider->get_provider_name());
  for (size_t i = 0; i < this->specs_.size(); i++) {
    const auto &p = this->specs_[i];
    ESP_LOGCONFIG(TAG, "  Plane '%s': %.2f kWp, tilt %.0f, azimuth %.0f (compass), eff %.2f, cap %.0f W, sensor: %s",
                  p.name.c_str(), p.kwp, p.tilt, p.azimuth, p.efficiency, p.max_power,
                  YESNO(this->planes_[i].has_sensor));
  }
}

void SolarForecastHub::set_efficiency(float v) {
  this->efficiency_ = v;
  if (!this->forecast_.empty())
    this->rebuild();
}

void SolarForecastHub::set_status_(const std::string &s) {
  if (s == this->status_)
    return;
  this->status_ = s;
  ESP_LOGI(TAG, "Status: %s", s.c_str());
#ifdef USE_TEXT_SENSOR
  if (this->status_sensor_ != nullptr)
    this->status_sensor_->publish_state(s);
#endif
}

int SolarForecastHub::active_index_() const {
  for (size_t i = 0; i < this->slots_.size(); i++) {
    const auto &s = this->slots_[i];
    if (s.has_good && (millis() - s.good_ms) / 1000u <= this->max_age_s_)
      return static_cast<int>(i);
  }
  return -1;
}

bool SolarForecastHub::is_forecast_valid() const {
  return this->active_ >= 0 && !this->forecast_.empty() && this->get_age_seconds() <= this->max_age_s_;
}

uint32_t SolarForecastHub::get_age_seconds() const {
  if (this->active_ < 0)
    return UINT32_MAX;
  return (millis() - this->slots_[this->active_].good_ms) / 1000u;
}

void SolarForecastHub::submit(SolarProvider *p, ProviderResult &&r) {
  for (auto &s : this->slots_) {
    if (s.provider != p)
      continue;
    if (r.ok && r.raw.size() == this->planes_.size() && r.first.size() == this->planes_.size()) {
      s.good = std::move(r);
      s.has_good = true;
      s.good_ms = millis();
      s.last_error.clear();
    } else {
      s.last_error = r.ok ? "plane count mismatch" : r.error;
      ESP_LOGW(TAG, "Provider %s failed: %s", p->get_provider_name(), s.last_error.c_str());
    }
    break;
  }
  this->rebuild();
  this->publish_();
}

void SolarForecastHub::rebuild() {
  const int a = this->active_index_();
  if (a != this->active_) {
    this->active_ = a;
    this->active_name_ = a >= 0 ? this->slots_[a].provider->get_provider_name() : "none";
#ifdef USE_TEXT_SENSOR
    if (this->active_sensor_ != nullptr)
      this->active_sensor_->publish_state(this->active_name_);
#endif
  }
  if (a < 0) {
    std::string why = "no valid forecast";
    for (auto &s : this->slots_)
      if (!s.last_error.empty())
        why += "; " + std::string(s.provider->get_provider_name()) + ": " + s.last_error;
    this->set_status_(why);
    return;
  }
  const Slot &slot = this->slots_[a];
  time_t min_first = 0;
  for (size_t i = 0; i < this->planes_.size(); i++) {
    this->planes_[i].raw = slot.good.raw[i];
    this->planes_[i].first = slot.good.first[i];
    if (i == 0 || this->planes_[i].first < min_first)
      min_first = this->planes_[i].first;
  }
  this->step_s_ = slot.good.step ? slot.good.step : 900;
  size_t length = 0;
  std::vector<std::vector<float>> raw;
  std::vector<int> offset;
  std::vector<float> factor, cap;
  for (size_t i = 0; i < this->planes_.size(); i++) {
    auto &p = this->planes_[i];
    p.offset = static_cast<int>((p.first - min_first) / this->step_s_);
    const float k = p.has_sensor ? p.k : this->k_common_;
    raw.push_back(p.raw);
    offset.push_back(p.offset);
    factor.push_back(this->efficiency_ * this->specs_[i].efficiency * (this->auto_calibrate_ ? k : 1.0f));
    cap.push_back(this->specs_[i].max_power);
    length = std::max(length, p.raw.size() + static_cast<size_t>(p.offset));
  }
  this->forecast_ = forecast_math::combine(raw, offset, factor, cap, length, this->max_power_);
  this->start_epoch_ = min_first;
  this->set_status_(std::string("ok (") + this->active_name_ + ")");
}

void SolarForecastHub::calibrate_() {
#ifdef USE_SENSOR
  if (!this->auto_calibrate_ || !this->is_forecast_valid() || !time_valid_())
    return;
  const time_t now = ::time(nullptr);
  if (now < this->start_epoch_)
    return;
  const long g = static_cast<long>((now - this->start_epoch_) / this->step_s_);
  float meas_sum = 0, model_unmeasured = 0;
  bool meas_ok = true;
  for (size_t i = 0; i < this->planes_.size(); i++) {
    auto &p = this->planes_[i];
    const long j = g - p.offset;
    if (j < 0 || j >= static_cast<long>(p.raw.size()))
      return;
    const float model = p.raw[j] * this->efficiency_ * this->specs_[i].efficiency;
    if (p.has_sensor && p.power_sensor != nullptr) {
      const float m = p.power_sensor->state;
      if (std::isnan(m)) {
        meas_ok = false;
        continue;
      }
      meas_sum += m;
      p.k = forecast_math::calibrate_step(p.k, m, model);
    } else {
      model_unmeasured += model;
    }
  }
  if (this->total_sensor_ != nullptr && meas_ok && model_unmeasured > 0) {
    const float total = this->total_sensor_->state;
    if (!std::isnan(total))
      this->k_common_ =
          forecast_math::calibrate_step(this->k_common_, std::max(total - meas_sum, 0.0f), model_unmeasured);
  }
  this->rebuild();
#endif
}

void SolarForecastHub::publish_() {
  if (this->active_index_() != this->active_)
    this->rebuild();  // a provider's data aged out: fall back to the next one
  const bool valid = this->is_forecast_valid();
#ifdef USE_BINARY_SENSOR
  if (this->valid_sensor_ != nullptr)
    this->valid_sensor_->publish_state(valid);
#endif
#ifdef USE_SENSOR
  if (this->age_sensor_ != nullptr && this->active_ >= 0)
    this->age_sensor_->publish_state(this->get_age_seconds() / 60.0f);
  if (this->calibration_sensor_ != nullptr)
    this->calibration_sensor_->publish_state(this->k_common_);
  if (!valid || !time_valid_())
    return;
  const time_t now = ::time(nullptr);
  if (now < this->start_epoch_)
    return;
  const size_t g = static_cast<size_t>((now - this->start_epoch_) / this->step_s_);
  if (this->forecast_power_sensor_ != nullptr && g < this->forecast_.size())
    this->forecast_power_sensor_->publish_state(this->forecast_[g]);
  for (size_t i = 0; i < this->planes_.size(); i++) {
    auto &p = this->planes_[i];
    if (p.forecast_sensor == nullptr)
      continue;
    const long j = static_cast<long>(g) - p.offset;
    if (j >= 0 && j < static_cast<long>(p.raw.size())) {
      const float k = p.has_sensor ? p.k : this->k_common_;
      float v = p.raw[j] * this->efficiency_ * this->specs_[i].efficiency * k;
      if (this->specs_[i].max_power > 0)
        v = std::min(v, this->specs_[i].max_power);
      p.forecast_sensor->publish_state(v);
    }
  }
  if (this->energy_today_sensor_ != nullptr || this->energy_tomorrow_sensor_ != nullptr) {
    struct tm lt;
    localtime_r(&now, &lt);
    const int today = lt.tm_yday + lt.tm_year * 400;
    double rem = 0, tom = 0;
    for (size_t i = g; i < this->forecast_.size(); i++) {
      const time_t ts = this->start_epoch_ + static_cast<time_t>(i * this->step_s_);
      struct tm st;
      localtime_r(&ts, &st);
      const int d = st.tm_yday + st.tm_year * 400;
      const double kwh = this->forecast_[i] * this->step_s_ / 3.6e6;
      if (d == today)
        rem += kwh;
      else if (d == today + 1 || (st.tm_yday == 0 && st.tm_year * 400 == lt.tm_year * 400 + 400))
        tom += kwh;
    }
    if (this->energy_today_sensor_ != nullptr)
      this->energy_today_sensor_->publish_state(rem);
    if (this->energy_tomorrow_sensor_ != nullptr)
      this->energy_tomorrow_sensor_->publish_state(tom);
  }
#endif
}

}  // namespace solar_forecast
}  // namespace esphome
