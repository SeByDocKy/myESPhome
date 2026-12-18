#pragma once

#include <cmath>
#include <cstdint>
#include <ctime>
#include <vector>

namespace esphome {
namespace solar_forecast {

/// Provider-agnostic PV power forecast.
///
/// The forecast is a vector of mean AC power values (W), one per step of
/// get_step_seconds() seconds. Element 0 covers [get_start_epoch(),
/// get_start_epoch() + step). The vector may start before "now" (e.g. at local
/// midnight), so consumers should use get_forecast_from().
class SolarForecastProvider {
 public:
  virtual ~SolarForecastProvider() = default;

  /// True when a forecast is available and not older than the provider's max age.
  virtual bool is_forecast_valid() const = 0;
  /// Epoch (UTC seconds) of the start of step 0.
  virtual time_t get_start_epoch() const = 0;
  /// Step duration in seconds (900 for 15 min).
  virtual uint32_t get_step_seconds() const = 0;
  /// Seconds since the forecast was last refreshed successfully (UINT32_MAX if never).
  virtual uint32_t get_age_seconds() const = 0;
  /// Mean power (W) per step.
  virtual const std::vector<float> &get_power_forecast() const = 0;

  /// Forecast from the step containing `now`, up to `steps` values. Missing values
  /// at the end (forecast shorter than requested) are filled with 0 W.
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
