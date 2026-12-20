#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"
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

#include "solcast_parse.h"
#include "solcast_schedule.h"

namespace esphome {
namespace solcast {

/// One Solcast rooftop site and the plane of the solar_forecast hub it feeds.
struct SiteSpec {
  std::string plane;
  std::string resource_id;
};

/// Forecast provider: fetches the PV power forecast of the Solcast rooftop sites of a (hobbyist) account in a
/// background FreeRTOS task and hands it to the solar_forecast hub. One site = one plane = one API request.
/// The requests are spread over a window of the day so that the daily quota is never exceeded.
class SolcastComponent : public Component, public solar_forecast::SolarProvider {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }
  const char *get_provider_name() const override { return "solcast"; }

  void set_api_key(const std::string &k) { this->api_key_ = k; }
  void add_site(const std::string &plane, const std::string &resource_id) {
    this->sites_.push_back(SiteSpec{plane, resource_id});
  }
  void set_api_limit(uint16_t n) { this->api_limit_ = n; }
  void set_reserved_calls(uint16_t n) { this->reserved_ = n; }
  void set_update_window(uint8_t first_hour, uint8_t last_hour) {
    this->first_hour_ = first_hour;
    this->last_hour_ = last_hour;
  }
  /// "estimate" (central), "estimate10" (cloudier than expected) or "estimate90" (clearer than expected)
  void set_estimate(const std::string &e) {
    this->estimate_ = e == "estimate10" ? ESTIMATE_P10 : (e == "estimate90" ? ESTIMATE_P90 : ESTIMATE_MEDIAN);
  }
  /// Runtime choice (select entity): the stored forecast is sent again to the hub at once, without any request.
  void set_estimate_index(uint8_t i);
  uint8_t get_estimate_index() const { return this->estimate_; }
  void set_forecast_hours(uint16_t h) { this->forecast_hours_ = h; }
#ifdef USE_SENSOR
  void set_request_time_sensor(sensor::Sensor *s) { this->request_time_sensor_ = s; }
  void set_calls_used_sensor(sensor::Sensor *s) { this->used_sensor_ = s; }
  void set_calls_remaining_sensor(sensor::Sensor *s) { this->remaining_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_status_text_sensor(text_sensor::TextSensor *t) { this->status_sensor_ = t; }
  void set_last_update_text_sensor(text_sensor::TextSensor *t) { this->last_update_sensor_ = t; }
  void set_next_update_text_sensor(text_sensor::TextSensor *t) { this->next_update_sensor_ = t; }
#endif

  /// "Update now" button: fetches outside of the schedule, but never beyond the daily quota.
  void force_update();

 protected:
  struct JobSite {
    std::string plane;
    std::string resource_id;
  };
  struct Persist {
    uint32_t day;         // UTC day of the counter
    uint16_t used;        // API requests made that day
    uint16_t reserved16;  // padding
    uint32_t last_fetch;  // epoch of the last successful update
  };
  // Last forecast kept in flash (W as uint16, the three estimates of up to 4 sites, the first 48 h): a reboot
  // then costs no API request. About 2.3 kB, written once per successful update.
  static constexpr size_t PERSIST_SITES = 4;
  static constexpr size_t PERSIST_ENTRIES = 96;
  struct PersistForecast {
    uint32_t magic;
    uint32_t sites_hash;  // plane names and resource ids: a changed configuration discards the data
    uint32_t fetched;     // epoch of the update that produced the data
    uint16_t n;           // entries per site and estimate
    uint16_t step;        // seconds
    uint32_t sites;
    uint32_t first[PERSIST_SITES];
    uint16_t w[PERSIST_SITES][3][PERSIST_ENTRIES];
  };

  static void task_main_(void *arg);
  void check_schedule_();
  bool build_job_(std::vector<JobSite> &job, std::string &missing) const;
  void run_cycle_(std::vector<JobSite> job);
  int fetch_site_(const std::string &resource_id, uint32_t span_s, SolcastSeries &out, std::string &error);
  void roll_day_(time_t now);
  void save_();
  void save_forecast_();
  bool restore_forecast_(time_t now, size_t n_planes);
  uint32_t sites_hash_() const;
  void publish_forecast_(uint32_t duration_ms);
  void set_status_(const std::string &s);
  void publish_quota_();
  void publish_times_(time_t next);
  uint32_t interval_s_() const;
  time_t next_due_() const;
  static int32_t local_offset_(time_t t);

  std::string api_key_;
  std::vector<SiteSpec> sites_;
  uint16_t api_limit_{10};
  uint16_t reserved_{0};
  uint8_t first_hour_{6}, last_hour_{20};
  uint8_t estimate_{ESTIMATE_MEDIAN};
  uint16_t forecast_hours_{48};

  // State owned by the main loop
  Persist state_{};
  ESPPreferenceObject pref_;
  ESPPreferenceObject fc_pref_;
  std::vector<SolcastSeries> series_;  // last forecast of each plane, the three estimates
  bool restore_tried_{false};
  bool has_data_{false};
  bool force_{false};
  bool warned_sites_{false};
  uint8_t fails_{0};
  time_t retry_at_{0};
  time_t last_fetch_{0};
  time_t pub_last_{0}, pub_next_{0};
  std::string status_;

  // Background fetch (ESP-IDF task); the result is handed over to the main loop under result_mutex_
  std::atomic<bool> busy_{false};
  std::atomic<bool> done_{false};
  std::mutex result_mutex_;
  bool result_ok_{false};
  std::string result_error_;
  uint32_t result_duration_ms_{0};
  std::vector<SolcastSeries> result_series_;
  uint16_t result_calls_{0};
  bool result_quota_hit_{false};
  std::vector<JobSite> job_;
  std::string job_key_;
  uint32_t job_span_s_{48 * 3600};
#ifdef USE_ESP32
  TaskHandle_t task_{nullptr};
#endif
#ifdef USE_SENSOR
  sensor::Sensor *request_time_sensor_{nullptr};
  sensor::Sensor *used_sensor_{nullptr};
  sensor::Sensor *remaining_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_sensor_{nullptr};
  text_sensor::TextSensor *last_update_sensor_{nullptr};
  text_sensor::TextSensor *next_update_sensor_{nullptr};
#endif
};

}  // namespace solcast
}  // namespace esphome
