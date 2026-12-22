#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/solar_forecast/solar_forecast.h"
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif

#include <atomic>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#ifdef USE_ESP32
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "planner_core.h"
#include "price_schedule.h"

namespace esphome {
namespace battery_planner {

enum class ControlMode : uint8_t { FOLLOW_LOAD = 0, PLAN = 1, SELF_CONSUMPTION = 2 };

/// Brand-independent battery planner: dynamic programming over a 24 h horizon (15 min steps),
/// driving two outputs (charge, discharge) expressed as a fraction of the maximum power.
/// Sign convention for every power sensor: battery > 0 = charge, grid > 0 = import.
class BatteryPlanner : public PollingComponent {
 public:
  void setup() override;
  void loop() override;
  void update() override;  // control tick (update_interval)
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  // --- configuration (from YAML) ---
  void set_charge_output(output::FloatOutput *o) { this->charge_out_ = o; }
  void set_discharge_output(output::FloatOutput *o) { this->discharge_out_ = o; }
  void set_soc_sensor(sensor::Sensor *s) { this->soc_sensor_ = s; }
  void set_battery_power_sensor(sensor::Sensor *s) { this->batt_sensor_ = s; }
  void set_pv_power_sensor(sensor::Sensor *s) { this->pv_sensor_ = s; }
  void set_grid_power_sensor(sensor::Sensor *s) { this->grid_sensor_ = s; }
  void set_pv_forecast(solar_forecast::SolarForecastSource *f) { this->pv_forecast_ = f; }
  void set_capacity(float kwh) { this->params_.capacity_kwh = kwh; }
  void set_max_charge_power(float w) { this->params_.p_max_c_kw = w / 1000.0f; }
  void set_max_discharge_power(float w) { this->params_.p_max_d_kw = w / 1000.0f; }
  void set_standby_power(float w) { this->params_.standby_w = w; }
  void set_efficiency_charge(float eta_min, float span) {
    this->params_.eta_c_min = eta_min;
    this->params_.eta_c_span = span;
  }
  void set_efficiency_discharge(float eta_min, float span) {
    this->params_.eta_d_min = eta_min;
    this->params_.eta_d_span = span;
  }
  void set_efficiency_exponent(float e) { this->params_.eta_exp = e; }
  void set_export_price_ratio(float r) { this->params_.export_price_factor = r; }
  void set_horizon_steps(int n) { this->params_.horizon = n; }
  void set_step_seconds(uint32_t s) { this->step_s_ = s; this->params_.dt_h = s / 3600.0f; }
  void set_soc_levels(int n) { this->params_.n_soc = n; }
  void set_power_levels(int n) { this->params_.n_levels = n; }
  void set_default_price(float p) { this->default_price_ = p; }
  void set_grid_charge_margin(float w) { this->grid_margin_kw_ = w / 1000.0f; }
  /// Named daily price profile: segments as flat triples {start_min, end_min, price, ...}.
  void add_price_profile(const std::string &id, const std::vector<float> &triples);
  void set_tariff_day_start(uint16_t minutes) { this->schedule_.set_day_start_minutes(minutes); }

  // --- runtime parameters (entities) ---
  void set_terminal_value(float v);
  float get_terminal_value() const { return this->params_.terminal_value; }
  void set_wear_cost(float v);
  float get_wear_cost() const { return this->params_.wear_cost; }
  void set_soc_min_percent(float v);
  float get_soc_min_percent() const { return this->params_.soc_min * 100.0f; }
  void set_soc_max_percent(float v);
  float get_soc_max_percent() const { return this->params_.soc_max * 100.0f; }
  void set_enabled(bool v) { this->enabled_ = v; }
  bool get_enabled() const { return this->enabled_; }
  void set_allow_grid_charge(bool v) { this->allow_grid_charge_ = v; }
  bool get_allow_grid_charge() const { return this->allow_grid_charge_; }
  void set_control_mode(ControlMode m) {
    if (m != this->mode_) {
      this->forecast_dirty_ = true;  // replan at once: no plan is computed in self_consumption
      if (m == ControlMode::SELF_CONSUMPTION)
        this->plan_valid_ = false;  // the plan is going to age: after the return, wait for a fresh one
    }
    this->mode_ = m;
  }
  ControlMode get_control_mode() const { return this->mode_; }

  // --- price profiles (price_schedule) ---
  bool has_price_schedule() const { return !this->schedule_.empty(); }
  uint16_t get_tariff_day_start() const { return this->schedule_.day_start_minutes(); }
  /// Profile of the current tariff day / of the following days; false if the id is unknown.
  bool set_profile_now(const std::string &id);
  bool set_profile_next(const std::string &id);
  bool set_profile_now_index(size_t idx);
  bool set_profile_next_index(size_t idx);
  std::string get_profile_now_id() const;
  std::string get_profile_next_id() const;
  /// Price (EUR/kWh) applied now, as used by the planner.
  float get_current_price() const { return this->price_at_(::time(nullptr)); }

  // --- forecasts pushed from Home Assistant (api actions) ---
  /// Prices in EUR/kWh, one per step; the first value belongs to the step containing start_epoch.
  void set_prices(const std::vector<float> &prices, int32_t start_epoch);
  /// Household load forecast in W, same convention. Without it a learned daily profile is used.
  void set_load_forecast(const std::vector<float> &load_w, int32_t start_epoch);

  // --- entities ---
#ifdef USE_SENSOR
  void set_planned_power_sensor(sensor::Sensor *s) { this->planned_power_sensor_ = s; }
  void set_expected_cost_sensor(sensor::Sensor *s) { this->expected_cost_sensor_ = s; }
  void set_compute_time_sensor(sensor::Sensor *s) { this->compute_time_sensor_ = s; }
  void set_load_power_sensor(sensor::Sensor *s) { this->load_sensor_ = s; }
  void set_charge_setpoint_sensor(sensor::Sensor *s) { this->charge_sp_sensor_ = s; }
  void set_discharge_setpoint_sensor(sensor::Sensor *s) { this->discharge_sp_sensor_ = s; }
  void set_current_price_sensor(sensor::Sensor *s) { this->current_price_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_status_text_sensor(text_sensor::TextSensor *t) { this->status_sensor_ = t; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_plan_valid_binary_sensor(binary_sensor::BinarySensor *b) { this->plan_valid_sensor_ = b; }
#endif
#ifdef USE_SELECT
  void set_profile_now_select(select::Select *s) { this->profile_now_select_ = s; }
  void set_profile_next_select(select::Select *s) { this->profile_next_select_ = s; }
#endif

  /// Planned battery power for the coming steps (W, > 0 = charge), valid after the first plan.
  const std::vector<float> &get_plan_w() const { return this->plan_w_; }
  const std::vector<float> &get_plan_soc() const { return this->plan_soc_; }

 protected:
  struct Job {
    PlannerParams params;
    float soc{0};
    std::vector<float> load_kw, pv_kw, price;
    time_t slot_start{0};
  };
  struct Result {
    bool ok{false};
    time_t slot_start{0};
    float charge_kw{0}, discharge_kw{0}, cost{0};
    float fc_net_kw{0};  // forecast net load of step 0 (load - pv)
    std::vector<float> plan_w, soc_traj;
    uint32_t duration_ms{0};
  };

  static void task_main_(void *arg);
  void run_job_();
  void launch_plan_(time_t now);
  void apply_outputs_(time_t now);
  void write_outputs_(float charge_kw, float discharge_kw);
  void set_status_(const std::string &s);
  void advance_schedule_(time_t now);
  void profiles_changed_();
  void save_profiles_();
  void publish_profile_selects_();
  void update_profile_(time_t now, float load_kw);
  float price_at_(time_t t) const;
  float load_at_(time_t t) const;
  float pv_at_(time_t t) const;
  bool sensors_ok_(float &soc, float &batt_w, float &pv_w, float &grid_w) const;

  // configuration
  output::FloatOutput *charge_out_{nullptr}, *discharge_out_{nullptr};
  sensor::Sensor *soc_sensor_{nullptr}, *batt_sensor_{nullptr}, *pv_sensor_{nullptr}, *grid_sensor_{nullptr};
  solar_forecast::SolarForecastSource *pv_forecast_{nullptr};
  PlannerParams params_;
  uint32_t step_s_{900};
  float default_price_{0.2001f};
  float grid_margin_kw_{0.1f};
  bool enabled_{true}, allow_grid_charge_{false};
  ControlMode mode_{ControlMode::FOLLOW_LOAD};
  bool params_dirty_{true};

  // forecasts and learned load profile
  PriceSchedule schedule_;
  ESPPreferenceObject schedule_pref_;
  std::vector<float> prices_, load_fc_w_;
  int32_t prices_start_{0}, load_fc_start_{0};
  bool forecast_dirty_{false};
  std::vector<float> profile_;       // W per slot of the day (UTC), learned
  float slot_sum_{0};
  uint32_t slot_n_{0};
  int32_t slot_idx_{-1};
  float last_load_kw_{0};

  // background planner
  Planner planner_;
  std::atomic<bool> busy_{false}, done_{false};
  std::mutex mtx_;
  Job job_;
  Result result_;
#ifdef USE_ESP32
  TaskHandle_t task_{nullptr};
#endif

  // current plan (main thread)
  bool plan_valid_{false};
  time_t plan_slot_{0};
  time_t last_plan_slot_requested_{0};
  float plan_c_kw_{0}, plan_d_kw_{0}, plan_fc_net_kw_{0}, plan_cost_{0};
  std::vector<float> plan_w_, plan_soc_;
  std::string status_;
  uint32_t last_ok_ms_{0};

#ifdef USE_SENSOR
  sensor::Sensor *planned_power_sensor_{nullptr}, *expected_cost_sensor_{nullptr}, *compute_time_sensor_{nullptr},
      *load_sensor_{nullptr}, *charge_sp_sensor_{nullptr}, *discharge_sp_sensor_{nullptr},
      *current_price_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_sensor_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *plan_valid_sensor_{nullptr};
#endif
#ifdef USE_SELECT
  select::Select *profile_now_select_{nullptr}, *profile_next_select_{nullptr};
#endif
};

}  // namespace battery_planner
}  // namespace esphome
