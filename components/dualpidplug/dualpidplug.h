#pragma once

#include <string>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/sensor/sensor.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

namespace esphome::dualpidplug {

// Tunable values, one per number entity
enum Param : uint8_t {
  PARAM_SETPOINT,
  PARAM_KP,
  PARAM_KI,
  PARAM_KD,
  PARAM_MIN_CHARGING_POWER,
  PARAM_MAX_CHARGING_POWER,
  PARAM_MIN_DISCHARGING_POWER,
  PARAM_MAX_DISCHARGING_POWER,
  PARAM_SELF_CONSUMPTION,
  PARAM_DELTA_IDLE_CHARGING,
  PARAM_DELTA_IDLE_DISCHARGING,
  PARAM_MIN_SOC,
  PARAM_MAX_SOC,
  PARAM_COUNT,
};

// On/off options, one per switch entity
enum Option : uint8_t {
  OPTION_ACTIVATION,
  OPTION_MANUAL_OVERRIDE,
  OPTION_PID_MODE,  // false: incremental, true: standard
  OPTION_ALLOW_CHARGING,
  OPTION_ALLOW_DISCHARGING,
  OPTION_COUNT,
};

enum class Mode : uint8_t { IDLE, CHARGE, DISCHARGE };

struct Gains {
  float kp;
  float ki;
  float kd;
};

class DualPidPlug : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_input_sensor(sensor::Sensor *s) { this->input_sensor_ = s; }
  void set_soc_sensor(sensor::Sensor *s) { this->soc_sensor_ = s; }
  void set_charging_output(output::FloatOutput *o) { this->charging_output_ = o; }
  void set_discharging_output(output::FloatOutput *o) { this->discharging_output_ = o; }
  void set_power_limits(float charging, float discharging);
  void set_meter_timeout(uint32_t ms) { this->meter_timeout_ms_ = ms; }
  void set_idle_confirm(uint32_t ms) { this->idle_confirm_ms_ = ms; }
  void set_derivative_filter(uint32_t ms) { this->derivative_filter_s_ = ms * 0.001f; }
  void set_preference_key(const std::string &key) { this->preference_key_ = key; }

  Trigger<> *get_engage_trigger() { return &this->engage_trigger_; }
  Trigger<> *get_release_trigger() { return &this->release_trigger_; }

  float get_param(Param param) const;
  float get_hub_limit(bool charging) const { return charging ? this->hub_max_charging_ : this->hub_max_discharging_; }
  void set_param(Param param, float value);
  bool get_option(Option option) const { return this->options_[option]; }
  void set_option(Option option, bool value);

#ifdef USE_NUMBER
  void set_number(Param param, number::Number *n) { this->numbers_[param] = n; }
#endif
#ifdef USE_SENSOR
  void set_error_sensor(sensor::Sensor *s) { this->error_sensor_ = s; }
  void set_input_echo_sensor(sensor::Sensor *s) { this->input_echo_sensor_ = s; }
  void set_target_sensor(sensor::Sensor *s) { this->target_sensor_ = s; }
  void set_charging_power_sensor(sensor::Sensor *s) { this->charging_power_sensor_ = s; }
  void set_discharging_power_sensor(sensor::Sensor *s) { this->discharging_power_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_mode_text_sensor(text_sensor::TextSensor *s) { this->mode_text_sensor_ = s; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_deadband_binary_sensor(binary_sensor::BinarySensor *s) { this->deadband_binary_sensor_ = s; }
  void set_meter_lost_binary_sensor(binary_sensor::BinarySensor *s) { this->meter_lost_binary_sensor_ = s; }
#endif

 protected:
  void on_meter_sample_(float value);
  void regulate_(float error, float dt);
  void update_state_machine_(float error);
  void enter_mode_(Mode mode, float error);
  void go_idle_();
  void release_();
  void engage_();
  void write_power_(float power);
  void reset_loop_();
  void update_soc_gates_();

  bool charging_possible_() const;
  bool discharging_possible_() const;
  float max_charging_() const;
  float max_discharging_() const;
  float min_charging_() const;
  float min_discharging_() const;

  Gains &gains_() { return this->options_[OPTION_PID_MODE] ? this->standard_ : this->incremental_; }
  const Gains &gains_() const { return this->options_[OPTION_PID_MODE] ? this->standard_ : this->incremental_; }
  void save_gains_();
  void publish_gains_();
  void publish_state_();

  sensor::Sensor *input_sensor_{nullptr};
  sensor::Sensor *soc_sensor_{nullptr};
  output::FloatOutput *charging_output_{nullptr};
  output::FloatOutput *discharging_output_{nullptr};
  Trigger<> engage_trigger_;
  Trigger<> release_trigger_;

  float hub_max_charging_{0.0f};
  float hub_max_discharging_{0.0f};
  uint32_t meter_timeout_ms_{30000};
  uint32_t idle_confirm_ms_{3000};
  float derivative_filter_s_{2.0f};
  std::string preference_key_;
  ESPPreferenceObject gains_pref_;

  // Default values, overridden by the number entities
  float params_[PARAM_COUNT] = {10.0f, 0.0f, 0.0f, 0.0f, 20.0f, 0.0f, 20.0f, 0.0f, 0.0f, 30.0f, 30.0f, 10.0f, 100.0f};
  bool options_[OPTION_COUNT] = {false, false, false, true, true};
  Gains incremental_{0.10f, 0.0f, 0.0f};
  Gains standard_{0.20f, 0.10f, 0.0f};

  Mode mode_{Mode::IDLE};
  float command_{0.0f};     // W, > 0 charge, < 0 discharge
  float integral_{0.0f};    // W.s
  float derivative_{0.0f};  // W/s, low pass filtered
  float previous_derivative_{0.0f};
  float previous_input_{NAN};
  float input_{NAN};
  uint32_t last_sample_ms_{0};
  uint32_t idle_since_ms_{0};  // 0: stop condition not met
  bool meter_lost_{false};
  bool engaged_{false};  // a non zero command was sent and not released since
  bool soc_blocks_charging_{false};
  bool soc_blocks_discharging_{false};
  float written_charging_{0.0f};
  float written_discharging_{0.0f};

#ifdef USE_NUMBER
  number::Number *numbers_[PARAM_COUNT] = {};
#endif
#ifdef USE_SENSOR
  sensor::Sensor *error_sensor_{nullptr};
  sensor::Sensor *input_echo_sensor_{nullptr};
  sensor::Sensor *target_sensor_{nullptr};
  sensor::Sensor *charging_power_sensor_{nullptr};
  sensor::Sensor *discharging_power_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *mode_text_sensor_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *deadband_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *meter_lost_binary_sensor_{nullptr};
#endif
};

}  // namespace esphome::dualpidplug
