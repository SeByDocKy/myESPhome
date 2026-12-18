#pragma once

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/core/defines.h"
#include "esphome/components/solar_forecast/solar_forecast.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#ifdef USE_ESP32
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "pv_model.h"
#include "open_meteo_parse.h"

namespace esphome {
namespace open_meteo {

static const size_t MAX_PLANES = 8;

struct Plane {
  std::string name;
  float kwp{0};
  float tilt{0};
  float azimuth{180};  // compass convention
  float efficiency{1.0f};
  float max_power{0};  // W, 0 = no cap
  bool has_sensor{false};
  float sensor_w{NAN};  // last measured production (W)
#ifdef USE_SENSOR
  sensor::Sensor *power_sensor{nullptr};   // optional measured production input
  sensor::Sensor *forecast_sensor{nullptr};  // optional published forecast of this plane
#endif
  std::vector<float> raw;  // W per step, efficiency = 1, calibration = 1
  time_t first{0};         // epoch of raw[0] as reported by the API
  int offset{0};           // index of raw[0] on the common grid
  float k{1.0f};           // per-plane calibration factor (only used if has_sensor)
};

class OpenMeteoComponent : public PollingComponent, public solar_forecast::SolarForecastProvider {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  // Configuration
  void set_latitude(float v) { this->latitude_ = v; }
  void set_longitude(float v) { this->longitude_ = v; }
  void set_efficiency(float v);
  float get_efficiency() const { return this->efficiency_; }
  void set_auto_calibrate(bool v) { this->auto_calibrate_ = v; }
  bool get_auto_calibrate() const { return this->auto_calibrate_; }
  void set_max_power(float w) { this->max_power_ = w; }
  void set_forecast_max_age(uint32_t s) { this->max_age_s_ = s; }
  void set_forecast_steps(uint16_t n) { this->steps_ = n; }
  void set_interval_end_timestamps(bool v) { this->interval_end_ = v; }
  void add_plane(const std::string &name, float kwp, float tilt, float azimuth, float eff, float max_power);
#ifdef USE_SENSOR
  void set_request_time_sensor(sensor::Sensor *s) { this->request_time_sensor_ = s; }
  void set_plane_power_sensor(size_t idx, sensor::Sensor *s) {
    if (idx < this->planes_.size()) {
      this->planes_[idx].power_sensor = s;
      this->planes_[idx].has_sensor = true;
    }
  }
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
#endif
#ifdef USE_BINARY_SENSOR
  void set_valid_binary_sensor(binary_sensor::BinarySensor *b) { this->valid_sensor_ = b; }
#endif

  // SolarForecastProvider
  bool is_forecast_valid() const override;
  time_t get_start_epoch() const override { return this->start_epoch_; }
  uint32_t get_step_seconds() const override { return this->step_s_; }
  uint32_t get_age_seconds() const override;
  const std::vector<float> &get_power_forecast() const override { return this->forecast_; }

  /// Recompute the combined forecast from stored raw vectors (after efficiency/calibration changes).
  void rebuild();

 protected:
  struct Persist {
    float k[MAX_PLANES + 1];
  };

  /// Body of the background task: waits for a notification, then fetches all planes.
  static void task_main_(void *arg);
  void run_cycle_();
  bool fetch_plane_(const Plane &pl, ParsedPlane &out, std::string &error);
  void apply_results_();
  void calibrate_();
  void publish_();
  void set_status_(const std::string &s);
  void save_();

  float latitude_{0}, longitude_{0};
  float efficiency_{0.93f};
  bool auto_calibrate_{true};
  float max_power_{0};
  uint32_t max_age_s_{6 * 3600};
  uint16_t steps_{192};
  bool interval_end_{true};

  std::vector<Plane> planes_;
  float k_common_{1.0f};
  // Background fetch (ESP-IDF task); results are handed over to the main loop under result_mutex_
  std::atomic<bool> busy_{false};
  std::atomic<bool> done_{false};
  std::mutex result_mutex_;
  std::vector<ParsedPlane> results_;
  std::vector<bool> results_ok_;
  std::string result_error_;
  uint32_t result_duration_ms_{0};
#ifdef USE_ESP32
  TaskHandle_t task_{nullptr};
#endif

  std::vector<float> forecast_;
  time_t start_epoch_{0};
  uint32_t step_s_{900};
  uint32_t last_ok_ms_{0};
  bool ever_ok_{false};
  std::string status_{"init"};
  ESPPreferenceObject pref_;

#ifdef USE_SENSOR
  sensor::Sensor *total_sensor_{nullptr};
  sensor::Sensor *forecast_power_sensor_{nullptr};
  sensor::Sensor *energy_today_sensor_{nullptr};
  sensor::Sensor *energy_tomorrow_sensor_{nullptr};
  sensor::Sensor *calibration_sensor_{nullptr};
  sensor::Sensor *age_sensor_{nullptr};
  sensor::Sensor *request_time_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_sensor_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *valid_sensor_{nullptr};
#endif
};

}  // namespace open_meteo
}  // namespace esphome
