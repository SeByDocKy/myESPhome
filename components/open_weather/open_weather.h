#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/components/solar_forecast/solar_forecast.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#ifdef USE_ESP32
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "open_weather_parse.h"
#include "pv_model.h"

namespace esphome {
namespace open_weather {

/// Forecast provider: fetches the tilted-plane irradiance of every plane of the hub from Open-Meteo
/// in a background FreeRTOS task and converts it to raw DC power.
class OpenWeatherComponent : public PollingComponent, public solar_forecast::SolarProvider {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }
  const char *get_provider_name() const override { return "open_weather"; }

  void set_latitude(float v) { this->latitude_ = v; }
  void set_longitude(float v) { this->longitude_ = v; }
  void set_forecast_steps(uint16_t n) { this->steps_ = n; }
  void set_interval_end_timestamps(bool v) { this->interval_end_ = v; }
#ifdef USE_SENSOR
  void set_request_time_sensor(sensor::Sensor *s) { this->request_time_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_status_text_sensor(text_sensor::TextSensor *t) { this->status_sensor_ = t; }
#endif

 protected:
  static void task_main_(void *arg);
  void run_cycle_(std::vector<solar_forecast::PlaneSpec> planes);
  bool fetch_plane_(const solar_forecast::PlaneSpec &pl, ParsedPlane &out, std::string &error);
  void set_status_(const std::string &s);

  float latitude_{0}, longitude_{0};
  uint16_t steps_{192};
  bool interval_end_{true};

  // Background fetch (ESP-IDF task); the result is handed over to the main loop under result_mutex_
  std::atomic<bool> busy_{false};
  std::atomic<bool> done_{false};
  std::mutex result_mutex_;
  solar_forecast::ProviderResult result_;
  std::vector<solar_forecast::PlaneSpec> job_planes_;
  std::string status_;
#ifdef USE_ESP32
  TaskHandle_t task_{nullptr};
#endif
#ifdef USE_SENSOR
  sensor::Sensor *request_time_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_sensor_{nullptr};
#endif
};

}  // namespace open_weather
}  // namespace esphome
