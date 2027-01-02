#include "dualpidplug.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::dualpidplug {

static const char *const TAG = "dualpidplug";

// SOC hysteresis: a blocked direction is allowed again this far from the limit
static const float SOC_HYSTERESIS = 2.0f;
// Below this distance (W) from the minimum power, the command is "at its minimum"
static const float AT_MINIMUM_W = 1.0f;

void DualPidPlug::set_power_limits(float charging, float discharging) {
  this->hub_max_charging_ = charging;
  this->hub_max_discharging_ = discharging;
  this->params_[PARAM_MAX_CHARGING_POWER] = charging;
  this->params_[PARAM_MAX_DISCHARGING_POWER] = discharging;
}

void DualPidPlug::setup() {
  this->gains_pref_ = global_preferences->make_preference<Gains[2]>(fnv1_hash("dualpidplug_" + this->preference_key_));
  Gains stored[2];
  if (this->gains_pref_.load(&stored)) {
    this->incremental_ = stored[0];
    this->standard_ = stored[1];
  }

  this->input_sensor_->add_on_state_callback([this](float value) { this->on_meter_sample_(value); });
  this->last_sample_ms_ = millis();
}

void DualPidPlug::dump_config() {
  ESP_LOGCONFIG(TAG,
                "dualpidplug:\n"
                "  Max charging power: %.0f W\n"
                "  Max discharging power: %.0f W\n"
                "  Meter timeout: %u ms\n"
                "  Idle confirm: %u ms",
                this->hub_max_charging_, this->hub_max_discharging_, (unsigned) this->meter_timeout_ms_,
                (unsigned) this->idle_confirm_ms_);
  LOG_SENSOR("  ", "Grid power", this->input_sensor_);
  LOG_SENSOR("  ", "Battery SOC", this->soc_sensor_);
}

void DualPidPlug::loop() {
  if (!this->options_[OPTION_ACTIVATION] || this->options_[OPTION_MANUAL_OVERRIDE] || this->meter_lost_)
    return;
  if (millis() - this->last_sample_ms_ < this->meter_timeout_ms_)
    return;
  ESP_LOGW(TAG, "No grid power for %u s: stopping and releasing the battery",
           (unsigned) (this->meter_timeout_ms_ / 1000));
  this->meter_lost_ = true;
  this->release_();
  this->publish_state_();
}

// ---------------------------------------------------------------------------
// Parameters and options
// ---------------------------------------------------------------------------
float DualPidPlug::get_param(Param param) const {
  switch (param) {
    case PARAM_KP:
      return this->gains_().kp;
    case PARAM_KI:
      return this->gains_().ki;
    case PARAM_KD:
      return this->gains_().kd;
    default:
      return this->params_[param];
  }
}

void DualPidPlug::set_param(Param param, float value) {
  switch (param) {
    case PARAM_KP:
      this->gains_().kp = value;
      this->save_gains_();
      break;
    case PARAM_KI:
      this->gains_().ki = value;
      this->integral_ = 0.0f;
      this->save_gains_();
      break;
    case PARAM_KD:
      this->gains_().kd = value;
      this->save_gains_();
      break;
    default:
      this->params_[param] = value;
      break;
  }
}

void DualPidPlug::save_gains_() {
  Gains stored[2] = {this->incremental_, this->standard_};
  this->gains_pref_.save(&stored);
}

void DualPidPlug::publish_gains_() {
#ifdef USE_NUMBER
  for (Param p : {PARAM_KP, PARAM_KI, PARAM_KD}) {
    if (this->numbers_[p] != nullptr)
      this->numbers_[p]->publish_state(this->get_param(p));
  }
#endif
}

void DualPidPlug::set_option(Option option, bool value) {
  if (this->options_[option] == value)
    return;
  this->options_[option] = value;
  switch (option) {
    case OPTION_ACTIVATION:
      this->reset_loop_();
      if (value) {
        this->last_sample_ms_ = millis();
        this->meter_lost_ = false;
      } else if (!this->options_[OPTION_MANUAL_OVERRIDE]) {
        this->release_();
      }
      break;
    case OPTION_MANUAL_OVERRIDE:
      this->reset_loop_();
      if (!value) {
        // The outputs may have been driven by someone else: start again from 0 W
        this->last_sample_ms_ = millis();
        this->meter_lost_ = false;
        this->written_charging_ = this->written_discharging_ = NAN;
        this->write_power_(0.0f);
        this->engaged_ = true;
        if (!this->options_[OPTION_ACTIVATION])
          this->release_();
      }
      break;
    case OPTION_PID_MODE:
      this->integral_ = 0.0f;
      // Bumpless transfer: preload the integral so that the standard mode starts from the current command
      if (value && this->mode_ != Mode::IDLE && this->standard_.ki > 0.0f)
        this->integral_ = -this->command_ / this->standard_.ki;
      this->publish_gains_();
      break;
    default:
      break;
  }
  this->publish_state_();
}

// ---------------------------------------------------------------------------
// Limits
// ---------------------------------------------------------------------------
float DualPidPlug::max_charging_() const {
  return std::min(this->params_[PARAM_MAX_CHARGING_POWER], this->hub_max_charging_);
}
float DualPidPlug::max_discharging_() const {
  return std::min(this->params_[PARAM_MAX_DISCHARGING_POWER], this->hub_max_discharging_);
}
float DualPidPlug::min_charging_() const {
  return std::min(this->params_[PARAM_MIN_CHARGING_POWER], this->max_charging_());
}
float DualPidPlug::min_discharging_() const {
  return std::min(this->params_[PARAM_MIN_DISCHARGING_POWER], this->max_discharging_());
}
bool DualPidPlug::charging_possible_() const {
  return this->options_[OPTION_ALLOW_CHARGING] && !this->soc_blocks_charging_ && this->max_charging_() > 0.0f;
}
bool DualPidPlug::discharging_possible_() const {
  return this->options_[OPTION_ALLOW_DISCHARGING] && !this->soc_blocks_discharging_ &&
         this->max_discharging_() > 0.0f;
}

void DualPidPlug::update_soc_gates_() {
  if (this->soc_sensor_ == nullptr || std::isnan(this->soc_sensor_->state)) {
    this->soc_blocks_charging_ = this->soc_blocks_discharging_ = false;
    return;
  }
  const float soc = this->soc_sensor_->state;
  if (soc <= this->params_[PARAM_MIN_SOC]) {
    this->soc_blocks_discharging_ = true;
  } else if (soc >= this->params_[PARAM_MIN_SOC] + SOC_HYSTERESIS) {
    this->soc_blocks_discharging_ = false;
  }
  if (soc >= this->params_[PARAM_MAX_SOC]) {
    this->soc_blocks_charging_ = true;
  } else if (soc <= this->params_[PARAM_MAX_SOC] - SOC_HYSTERESIS) {
    this->soc_blocks_charging_ = false;
  }
}

// ---------------------------------------------------------------------------
// Regulation: one step per meter sample
// ---------------------------------------------------------------------------
void DualPidPlug::reset_loop_() {
  this->mode_ = Mode::IDLE;
  this->command_ = 0.0f;
  this->integral_ = 0.0f;
  this->derivative_ = this->previous_derivative_ = 0.0f;
  this->previous_input_ = NAN;
  this->idle_since_ms_ = 0;
}

void DualPidPlug::on_meter_sample_(float value) {
  if (std::isnan(value))
    return;  // counts as silence
  const uint32_t now = millis();
  const float dt = clamp((now - this->last_sample_ms_) * 0.001f, 0.05f, 10.0f);
  this->last_sample_ms_ = now;
  this->input_ = value;

  if (this->meter_lost_) {
    ESP_LOGI(TAG, "Grid power is back");
    this->meter_lost_ = false;
    this->previous_input_ = NAN;
  }

  const float error = value - this->params_[PARAM_SETPOINT];

  // Derivative of the measurement (not of the error): no kick when the setpoint changes
  const float raw = std::isnan(this->previous_input_) ? 0.0f : (value - this->previous_input_) / dt;
  this->previous_input_ = value;
  this->previous_derivative_ = this->derivative_;
  this->derivative_ += (raw - this->derivative_) * dt / (this->derivative_filter_s_ + dt);

  if (this->options_[OPTION_ACTIVATION] && !this->options_[OPTION_MANUAL_OVERRIDE]) {
    this->update_soc_gates_();
    if (this->mode_ != Mode::IDLE)
      this->regulate_(error, dt);
    this->update_state_machine_(error);
    if (this->mode_ != Mode::IDLE) {
      this->engage_();
      this->write_power_(this->command_);
    }
  }

#ifdef USE_SENSOR
  if (this->error_sensor_ != nullptr)
    this->error_sensor_->publish_state(error);
  if (this->input_echo_sensor_ != nullptr)
    this->input_echo_sensor_->publish_state(value);
#endif
  this->publish_state_();
}

void DualPidPlug::regulate_(float error, float dt) {
  const Gains &g = this->gains_();
  const bool charging = this->mode_ == Mode::CHARGE;
  // Command range of the active direction (> 0 charge, < 0 discharge)
  const float low = charging ? this->min_charging_() : -this->max_discharging_();
  const float high = charging ? this->max_charging_() : -this->min_discharging_();

  const float step = error * dt;
  this->integral_ += step;

  float command;
  if (this->options_[OPTION_PID_MODE]) {
    // Standard: the command is recomputed from zero at every sample
    command = -(g.kp * error + g.ki * this->integral_ + g.kd * this->derivative_);
  } else {
    // Incremental: the previous command is corrected
    command = this->command_ -
              (g.kp * error + g.ki * this->integral_ + g.kd * (this->derivative_ - this->previous_derivative_));
  }

  // Anti windup: do not keep integrating in the direction of a saturated command
  if ((command > high && step < 0.0f) || (command < low && step > 0.0f))
    this->integral_ -= step;

  this->command_ = clamp(command, low, high);
}

void DualPidPlug::update_state_machine_(float error) {
  // Restart thresholds (hysteresis above the stop thresholds)
  const float start_charging = -(this->min_charging_() + this->params_[PARAM_DELTA_IDLE_CHARGING]);
  const float start_discharging = this->min_discharging_() + this->params_[PARAM_SELF_CONSUMPTION] +
                                  this->params_[PARAM_DELTA_IDLE_DISCHARGING];
  const float stop_charging = -this->min_charging_();
  const float stop_discharging = this->min_discharging_() + this->params_[PARAM_SELF_CONSUMPTION];

  switch (this->mode_) {
    case Mode::IDLE:
      if (error < start_charging && this->charging_possible_()) {
        this->enter_mode_(Mode::CHARGE, error);
      } else if (error > start_discharging && this->discharging_possible_()) {
        this->enter_mode_(Mode::DISCHARGE, error);
      }
      return;

    case Mode::CHARGE: {
      if (!this->charging_possible_()) {
        this->go_idle_();
        return;
      }
      const bool at_minimum = this->command_ <= this->min_charging_() + AT_MINIMUM_W;
      if (at_minimum && error > start_discharging && this->discharging_possible_()) {
        this->enter_mode_(Mode::DISCHARGE, error);  // direct switch, no idle in between
        return;
      }
      if (!at_minimum || error <= stop_charging) {
        this->idle_since_ms_ = 0;
        return;
      }
      break;
    }

    case Mode::DISCHARGE: {
      if (!this->discharging_possible_()) {
        this->go_idle_();
        return;
      }
      const bool at_minimum = -this->command_ <= this->min_discharging_() + AT_MINIMUM_W;
      if (at_minimum && error < start_charging && this->charging_possible_()) {
        this->enter_mode_(Mode::CHARGE, error);
        return;
      }
      if (!at_minimum || error >= stop_discharging) {
        this->idle_since_ms_ = 0;
        return;
      }
      break;
    }
  }

  // The stop condition holds: go idle once it has lasted long enough
  const uint32_t now = millis();
  if (this->idle_since_ms_ == 0) {
    this->idle_since_ms_ = now != 0 ? now : 1;
  } else if (now - this->idle_since_ms_ >= this->idle_confirm_ms_) {
    this->go_idle_();
  }
}

void DualPidPlug::enter_mode_(Mode mode, float error) {
  this->mode_ = mode;
  this->idle_since_ms_ = 0;
  this->command_ = mode == Mode::CHARGE ? this->min_charging_() : -this->min_discharging_();
  this->integral_ = 0.0f;
  // Standard mode: preload the integral so that the loop starts at the minimum power
  if (this->options_[OPTION_PID_MODE] && this->standard_.ki > 0.0f)
    this->integral_ = -(this->command_ + this->standard_.kp * error) / this->standard_.ki;
}

void DualPidPlug::go_idle_() {
  this->mode_ = Mode::IDLE;
  this->command_ = 0.0f;
  this->integral_ = 0.0f;
  this->idle_since_ms_ = 0;
  this->write_power_(0.0f);
}

void DualPidPlug::engage_() {
  if (this->engaged_)
    return;
  this->engaged_ = true;
  this->engage_trigger_.trigger();
}

// Back to 0 W, then let the battery go (only if it was driven)
void DualPidPlug::release_() {
  this->reset_loop_();
  if (!this->engaged_)
    return;
  this->engaged_ = false;
  this->write_power_(0.0f);
  this->release_trigger_.trigger();
}

void DualPidPlug::write_power_(float power) {
  const float charging = power > 0.0f ? std::min(power / this->hub_max_charging_, 1.0f) : 0.0f;
  const float discharging = power < 0.0f ? std::min(-power / this->hub_max_discharging_, 1.0f) : 0.0f;
  // Only changes are written; the direction being left is cleared first
  auto write_charging = [this, charging]() {
    if (charging != this->written_charging_) {
      this->written_charging_ = charging;
      this->charging_output_->set_level(charging);
    }
  };
  auto write_discharging = [this, discharging]() {
    if (discharging != this->written_discharging_) {
      this->written_discharging_ = discharging;
      this->discharging_output_->set_level(discharging);
    }
  };
  if (charging > 0.0f) {
    write_discharging();
    write_charging();
  } else {
    write_charging();
    write_discharging();
  }
}

void DualPidPlug::publish_state_() {
  const bool driving = this->options_[OPTION_ACTIVATION] && !this->options_[OPTION_MANUAL_OVERRIDE];
  const float command = driving ? this->command_ : 0.0f;
#ifdef USE_SENSOR
  if (this->target_sensor_ != nullptr)
    this->target_sensor_->publish_state(command + 0.0f);
  if (this->charging_power_sensor_ != nullptr)
    this->charging_power_sensor_->publish_state(command > 0.0f ? command : 0.0f);
  if (this->discharging_power_sensor_ != nullptr)
    this->discharging_power_sensor_->publish_state(command < 0.0f ? -command : 0.0f);
#endif
#ifdef USE_TEXT_SENSOR
  if (this->mode_text_sensor_ != nullptr) {
    const char *text = "idle";
    if (this->options_[OPTION_MANUAL_OVERRIDE]) {
      text = "manual";
    } else if (!this->options_[OPTION_ACTIVATION]) {
      text = "off";
    } else if (this->meter_lost_) {
      text = "meter lost";
    } else if (this->mode_ == Mode::CHARGE) {
      text = "charge";
    } else if (this->mode_ == Mode::DISCHARGE) {
      text = "discharge";
    }
    if (!this->mode_text_sensor_->has_state() || this->mode_text_sensor_->state != text)
      this->mode_text_sensor_->publish_state(text);
  }
#endif
#ifdef USE_BINARY_SENSOR
  if (this->deadband_binary_sensor_ != nullptr)
    this->deadband_binary_sensor_->publish_state(driving && !this->meter_lost_ && this->mode_ == Mode::IDLE);
  if (this->meter_lost_binary_sensor_ != nullptr)
    this->meter_lost_binary_sensor_->publish_state(this->meter_lost_);
#endif
}

}  // namespace esphome::dualpidplug
