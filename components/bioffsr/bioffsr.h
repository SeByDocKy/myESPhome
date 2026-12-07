#pragma once

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/output/float_output.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/time/real_time_clock.h"

namespace esphome::bioffsr {

/// Numbers exposed by the `number` platform. The order is the index in the hub table of values.
enum class NumberKind : uint8_t {
  CHARGING_SETPOINT,
  ABSORBING_SETPOINT,
  FLOATING_SETPOINT,
  STARTING_BATTERY_VOLTAGE,
  CHARGED_BATTERY_VOLTAGE,
  DISCHARGED_BATTERY_VOLTAGE,
  KP,
  KI,
  KD,
  OUTPUT_MIN,
  OUTPUT_MAX,
  OUTPUT_RESTART,
  WEIGHT,
  COUNT,
};

/// Switches exposed by the `switch` platform. The order is the index in the hub table of flags.
enum class SwitchKind : uint8_t {
  ACTIVATION,
  MANUAL_OVERRIDE,
  PID_MODE,
  REVERSE,
  OUTPUT_NEVER_ZERO,
  OUTPUT1_ENABLE,
  OUTPUT2_ENABLE,
  COUNT,
};

/// Selects exposed by the `select` platform.
enum class SelectKind : uint8_t {
  COEFF_MULTIPLIER,  // multiplier applied to the P, I and D coefficients
};

/// Two-channel battery-current regulator (extension of `offsr`).
///
/// One PID loop computes a single demand `u` in [output_min, output_max] that drives the battery current to the
/// target of the current charge stage. The `weight` number then tilts it between the two float outputs:
/// output1 = min(1, 2 (1 - weight)) * u and output2 = min(1, 2 weight) * u, each kept in [output_min, output_max]
/// while it takes part. weight = 0 regulates the first channel only, 0.5 both channels at the same level and 1 the
/// second channel only.
class BIOFFSRComponent : public Component {
 public:
  void setup() override;
  void dump_config() override;

  void set_battery_current_sensor(sensor::Sensor *sensor) { this->battery_current_sensor_ = sensor; }
  void set_battery_voltage_sensor(sensor::Sensor *sensor) { this->battery_voltage_sensor_ = sensor; }
  void set_power_sensor(sensor::Sensor *sensor) { this->power_sensor_ = sensor; }
  void set_device_output1(output::FloatOutput *output) { this->device_output1_ = output; }
  void set_device_output2(output::FloatOutput *output) { this->device_output2_ = output; }

  void pid_update();

  void add_on_pid_computed_callback(std::function<void()> &&callback) {
    this->pid_computed_callback_.add(std::move(callback));
  }

  // ---- Values written by the number / switch / select entities (restored from flash by the entities)
  void set_number(NumberKind kind, float value) { this->numbers_[static_cast<size_t>(kind)] = value; }
  float get_number(NumberKind kind) const { return this->numbers_[static_cast<size_t>(kind)]; }
  void set_switch(SwitchKind kind, bool state) { this->switches_[static_cast<size_t>(kind)] = state; }
  bool get_switch(SwitchKind kind) const { return this->switches_[static_cast<size_t>(kind)]; }
  void set_coeff_multiplier(float value) { this->coeff_multiplier_ = value; }
  float get_coeff_multiplier() const { return this->coeff_multiplier_; }

  // ---- Values published by the sensor / binary_sensor platforms
  float get_error() const { return this->error_; }
  float get_target() const { return this->target_; }
  /// Final demand of the loop, before the split between the two outputs
  float get_output() const { return this->final_output_; }
  float get_output1() const { return this->output1_; }
  float get_output2() const { return this->output2_; }
  bool get_thermostat_cut() const { return this->thermostat_cut_; }

 protected:
  /// Target battery current of the charge stage given by the battery voltage
  float stage_target_() const;
  /// One PID step: updates error_, integral_, derivative_ and returns the demand clamped to [output_min, output_max]
  float compute_pid_(uint32_t now);
  /// Thermostat restart: when the load draws (almost) nothing while the demand is high, hold the restart level
  float apply_thermostat_(float demand);
  /// Activation switch and starting voltage: sets `idle` when the regulator must not drive the outputs
  void apply_cuts_(bool &idle) const;
  /// Level kept on an idle channel: output_min with output_never_zero, 0 otherwise
  float idle_level_() const;
  /// Share the demand between the two channels (weight) and write the enabled outputs
  void write_outputs_(float demand, bool idle);

  uint32_t last_time_{0};
  float dt_{0.0f};
  float error_{0.0f};
  float previous_error_{0.0f};
  float output_{0.0f};
  float previous_output_{0.0f};
  float integral_{0.0f};
  float derivative_{0.0f};

  float target_{0.0f};
  float final_output_{0.0f};
  float output1_{0.0f};
  float output2_{0.0f};
  bool thermostat_cut_{false};

  float current_battery_current_{0.0f};
  float current_battery_voltage_{53.5f};
  float current_power_{0.0f};
  float coeff_multiplier_{1.0f};

  // Defaults of the entities (used until an entity restores or changes them)
  float numbers_[static_cast<size_t>(NumberKind::COUNT)] = {
      20.0f,  // CHARGING_SETPOINT
      5.0f,   // ABSORBING_SETPOINT
      0.0f,   // FLOATING_SETPOINT
      53.0f,  // STARTING_BATTERY_VOLTAGE
      55.8f,  // CHARGED_BATTERY_VOLTAGE
      55.6f,  // DISCHARGED_BATTERY_VOLTAGE
      4.0f,   // KP
      0.0f,   // KI
      0.0f,   // KD
      0.18f,  // OUTPUT_MIN
      0.85f,  // OUTPUT_MAX
      0.4f,   // OUTPUT_RESTART
      0.5f,   // WEIGHT
  };
  bool switches_[static_cast<size_t>(SwitchKind::COUNT)] = {
      false,  // ACTIVATION
      false,  // MANUAL_OVERRIDE
      false,  // PID_MODE
      false,  // REVERSE
      false,  // OUTPUT_NEVER_ZERO
      true,   // OUTPUT1_ENABLE
      true,   // OUTPUT2_ENABLE
  };

  sensor::Sensor *battery_voltage_sensor_{nullptr};
  sensor::Sensor *battery_current_sensor_{nullptr};
  sensor::Sensor *power_sensor_{nullptr};
  output::FloatOutput *device_output1_{nullptr};
  output::FloatOutput *device_output2_{nullptr};

  CallbackManager<void()> pid_computed_callback_;
};

}  // namespace esphome::bioffsr
