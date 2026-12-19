#pragma once

#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace esphome {
namespace solar_forecast {

static const size_t MAX_PLANES = 8;

/// Static description of one PV string (immutable after setup, safe to read from any task).
struct PlaneSpec {
  std::string name;
  float kwp{0};
  float tilt{0};
  float azimuth{180};  // compass convention: 0 = N, 90 = E, 180 = S, 270 = W
  float efficiency{1.0f};
  float max_power{0};  // W, 0 = no cap
};

/// What a provider hands to the hub after a fetch cycle.
struct ProviderResult {
  bool ok{false};
  std::string error;
  /// One vector per plane, same order as the hub's planes: mean DC power (W) per step,
  /// before efficiency, calibration and caps.
  std::vector<std::vector<float>> raw;
  /// Epoch (UTC s) of the start of raw[i][0] for each plane.
  std::vector<time_t> first;
  uint32_t step{900};  // seconds
  uint32_t duration_ms{0};
};

class SolarForecastHub;

/// Base class of the forecast fetchers (open_weather, forecast_solar, ...).
/// A provider is listed in the hub's `providers:` (priority order). It reads the plane list
/// with planes() and delivers its results with submit(), always from the main loop.
class SolarProvider {
 public:
  virtual ~SolarProvider() = default;
  virtual const char *get_provider_name() const = 0;
  void set_hub(SolarForecastHub *hub) { this->hub_ = hub; }

 protected:
  const std::vector<PlaneSpec> &planes() const;  // defined in solar_forecast_hub.cpp
  void submit(ProviderResult &&result);          // defined in solar_forecast_hub.cpp
  SolarForecastHub *hub_{nullptr};
};

/// What consumers (e.g. battery_planner) read: a provider-independent PV forecast.
/// Element 0 of the vector covers [get_start_epoch(), get_start_epoch() + step).
class SolarForecastSource {
 public:
  virtual ~SolarForecastSource() = default;
  virtual bool is_forecast_valid() const = 0;
  virtual time_t get_start_epoch() const = 0;
  virtual uint32_t get_step_seconds() const = 0;
  virtual uint32_t get_age_seconds() const = 0;
  virtual const std::vector<float> &get_power_forecast() const = 0;

  /// Forecast from the step containing `now`, `steps` values; missing values are 0 W.
  std::vector<float> get_forecast_from(time_t now, size_t steps) const {
    std::vector<float> out(steps, 0.0f);
    if (!this->is_forecast_valid())
      return out;
    const auto &f = this->get_power_forecast();
    const uint32_t step = this->get_step_seconds();
    if (step == 0 || now < this->get_start_epoch())
      return out;
    const size_t first = static_cast<size_t>((now - this->get_start_epoch()) / step);
    for (size_t i = 0; i < steps && first + i < f.size(); i++) {
      const float v = f[first + i];
      out[i] = std::isnan(v) ? 0.0f : v;
    }
    return out;
  }
};

}  // namespace solar_forecast
}  // namespace esphome
