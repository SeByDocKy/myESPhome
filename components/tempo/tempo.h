#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_TEMPO_PLANNER
#include "esphome/components/battery_planner/battery_planner.h"
#endif

#include <atomic>
#include <ctime>
#include <mutex>
#include <string>
#ifdef USE_ESP32
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "tempo_parse.h"

namespace esphome {
namespace tempo {

/// Result of one HTTP request for one day.
struct DayResult {
  bool attempted{false};
  bool ok{false};         // valid record received
  bool not_found{false};  // HTTP 404: the day is not published yet
  TempoDay day;
  std::string error;
};

/// EDF Tempo colour of today and tomorrow from api-couleur-tempo.fr, fetched in a background FreeRTOS task.
/// With a battery_planner it also selects the price profiles that match the colours.
class TempoComponent : public PollingComponent {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void set_base_url(const std::string &u) { this->base_url_ = u; }
#ifdef USE_TEMPO_PLANNER
  void set_planner(battery_planner::BatteryPlanner *p) { this->planner_ = p; }
  void set_profile(Color c, const std::string &id) { this->profile_ids_[static_cast<uint8_t>(c)] = id; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_today_text_sensor(text_sensor::TextSensor *t) { this->today_sensor_ = t; }
  void set_tomorrow_text_sensor(text_sensor::TextSensor *t) { this->tomorrow_sensor_ = t; }
  void set_status_text_sensor(text_sensor::TextSensor *t) { this->status_sensor_ = t; }
#endif

  /// When false the colours are still read and published but the planner's profiles are not touched.
  void set_follow(bool v);
  bool get_follow() const { return this->follow_; }

  Color get_today() const { return this->today_color_; }
  Color get_tomorrow() const { return this->tomorrow_color_; }

 protected:
  struct Job {
    std::string base_url;
    bool need_today{false}, need_tomorrow{false};
  };
  struct Result {
    DayResult today, tomorrow;
  };

  static void task_main_(void *arg);
  void run_job_();
  bool fetch_day_(const std::string &url, DayResult &out);
  void apply_result_(const Result &r, const std::string &today_date, const std::string &tomorrow_date);
  void apply_to_planner_(time_t now);
  void publish_();
  void set_status_(const std::string &s);

  bool follow_{true};
  std::string base_url_;
  std::string today_date_, tomorrow_date_;  // dates the cached colours belong to
  Color today_color_{Color::UNKNOWN}, tomorrow_color_{Color::UNKNOWN};
  std::string status_;
  // dates expected by the request in flight
  std::string req_today_, req_tomorrow_;

  std::atomic<bool> busy_{false}, done_{false};
  std::mutex mtx_;
  Job job_;
  Result result_;
#ifdef USE_ESP32
  TaskHandle_t task_{nullptr};
#endif
#ifdef USE_TEMPO_PLANNER
  battery_planner::BatteryPlanner *planner_{nullptr};
  std::string profile_ids_[4];  // indexed by Color
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *today_sensor_{nullptr}, *tomorrow_sensor_{nullptr}, *status_sensor_{nullptr};
#endif
};

}  // namespace tempo
}  // namespace esphome
