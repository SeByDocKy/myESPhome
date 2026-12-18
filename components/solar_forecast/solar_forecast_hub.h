#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#include <string>
#include <vector>

#include "forecast_math.h"
#include "solar_forecast.h"

namespace esphome {
namespace solar_forecast {

/// Hub: owns the PV planes, merges the forecasts of its providers (priority order, automatic fallback),
/// calibrates the model against measured production and publishes the entities.
class SolarForecastHub : public Component, public SolarForecastSource {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // Configuration
  void add_provider(SolarProvider *p);
  void add_plane(const std::string &name, float kwp, float tilt, float azimuth, float eff, float max_power);
  void set_efficiency(float v);
  float get_efficiency() const { return this->efficiency_; }
  void set_auto_calibrate(bool v) { this->auto_calibrate_ = v; }
  bool get_auto_calibrate() const { return this->auto_calibrate_; }
  void set_max_power(float w) { this->max_power_ = w; }
  void set_forecast_max_age(uint32_t s) { this->max_age_s_ = s; }
  const std::vector<PlaneSpec> &get_planes() const { return this->specs_; }
#ifdef USE_SENSOR
  void set_plane_power_sensor(size_t idx, sensor::Sensor *s);
  void set_total_power_sensor(sensor::Sensor *s) { this->total_sensor_ = s; }
  void set_forecast_power_sensor(sensor::Sensor *s) { this->forecast_power_sensor_ = s; }
  void set_energy_remaining_today_sensor(sensor::Sensor *s) { this->energy_today_sensor_ = s; }
  void set_energy_tomorrow_sensor(sensor::Sensor *s) { this->energy_tomorrow_sensor_ = s; }
  void set_calibration_factor_sensor(sensor::Sensor *s) { this->calibration_sensor_ = s; }
  void set_age_sensor(sensor::Sensor *s) { this->age_sensor_ = s; }
  void add_plane_forecast_sensor(const std::string &plane, sensor::Sensor *s);
#endif
#ifdef USE_TEXT_SENSOR
  void set_status_text_sensor(text_sensor::TextSensor *t) { this->status_sensor_ = t; }
  void set_active_provider_text_sensor(text_sensor::TextSensor *t) { this->active_sensor_ = t; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_valid_binary_sensor(binary_sensor::BinarySensor *b) { this->valid_sensor_ = b; }
#endif

  /// Called by providers (main loop only).
  void submit(SolarProvider *p, ProviderResult &&r);
  /// Recompute the combined forecast from the stored raw vectors (after efficiency/calibration changes).
  void rebuild();

  // SolarForecastSource
  bool is_forecast_valid() const override;
  time_t get_start_epoch() const override { return this->start_epoch_; }
  uint32_t get_step_seconds() const override { return this->step_s_; }
  uint32_t get_age_seconds() const override;
  const std::vector<float> &get_power_forecast() const override { return this->forecast_; }

 protected:
  struct Persist {
    float k[MAX_PLANES + 1];
  };
  struct Plane {
    bool has_sensor{false};
    float k{1.0f};
    std::vector<float> raw;
    time_t first{0};
    int offset{0};
#ifdef USE_SENSOR
    sensor::Sensor *power_sensor{nullptr};
    sensor::Sensor *forecast_sensor{nullptr};
#endif
  };
  struct Slot {
    SolarProvider *provider{nullptr};
    bool has_good{false};
    ProviderResult good;
    uint32_t good_ms{0};
    std::string last_error;
  };

  int active_index_() const;
  void calibrate_();
  void publish_();
  void set_status_(const std::string &s);
  void save_();

  std::vector<PlaneSpec> specs_;
  std::vector<Plane> planes_;
  std::vector<Slot> slots_;
  int active_{-1};
  float efficiency_{0.93f};
  bool auto_calibrate_{true};
  float max_power_{0};
  uint32_t max_age_s_{6 * 3600};
  float k_common_{1.0f};

  std::vector<float> forecast_;
  time_t start_epoch_{0};
  uint32_t step_s_{900};
  std::string status_{"init"};
  std::string active_name_;
  ESPPreferenceObject pref_;

#ifdef USE_SENSOR
  sensor::Sensor *total_sensor_{nullptr};
  sensor::Sensor *forecast_power_sensor_{nullptr};
  sensor::Sensor *energy_today_sensor_{nullptr};
  sensor::Sensor *energy_tomorrow_sensor_{nullptr};
  sensor::Sensor *calibration_sensor_{nullptr};
  sensor::Sensor *age_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_sensor_{nullptr};
  text_sensor::TextSensor *active_sensor_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *valid_sensor_{nullptr};
#endif
};

}  // namespace solar_forecast
}  // namespace esphome
