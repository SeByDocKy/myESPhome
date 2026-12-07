#include "bioffsr.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <cmath>

namespace esphome::bioffsr {

static const char *const TAG = "bioffsr";
static const float COEFF_P = 0.001f;
static const float COEFF_I = 0.0001f;
static const float COEFF_D = 0.001f;
static const float POWER_MINI = 2.0f;

void BIOFFSRComponent::setup() {
  ESP_LOGCONFIG(TAG, "Setting up BIOFFSR component...");

  this->last_time_ = millis();
  this->integral_ = 0.0f;
  this->previous_output_ = 0.0f;
  this->previous_error_ = 0.0f;

  if (this->battery_current_sensor_ != nullptr) {
    this->battery_current_sensor_->add_on_state_callback([this](float state) {
      this->current_battery_current_ = state;
      this->pid_update();
    });
    this->current_battery_current_ = this->battery_current_sensor_->state;
  }
  if (this->battery_voltage_sensor_ != nullptr) {
    this->battery_voltage_sensor_->add_on_state_callback([this](float state) { this->current_battery_voltage_ = state; });
    this->current_battery_voltage_ = this->battery_voltage_sensor_->state;
  }
  if (this->power_sensor_ != nullptr) {
    this->power_sensor_->add_on_state_callback([this](float state) { this->current_power_ = state; });
    this->current_power_ = this->power_sensor_->state;
  }

  // Both outputs start idle: the entities restore their state afterwards, the first current reading starts the loop
  this->final_output_ = 0.0f;
  this->write_outputs_(0.0f, true);
  this->pid_computed_callback_.call();

  ESP_LOGVV(TAG, "setup: battery_current=%3.2f, battery_voltage=%3.2f, power=%3.2f", this->current_battery_current_,
            this->current_battery_voltage_, this->current_power_);
}

void BIOFFSRComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "BIOFFSR:");
  ESP_LOGCONFIG(TAG, "  Power sensor: %s", this->power_sensor_ != nullptr ? "yes (thermostat restart)" : "no");
  this->pid_computed_callback_.call();
}

float BIOFFSRComponent::stage_target_() const {
  const float v = this->current_battery_voltage_;
  if (v < this->get_number(NumberKind::DISCHARGED_BATTERY_VOLTAGE))
    return this->get_number(NumberKind::CHARGING_SETPOINT);
  if (v < this->get_number(NumberKind::CHARGED_BATTERY_VOLTAGE))
    return this->get_number(NumberKind::ABSORBING_SETPOINT);
  return this->get_number(NumberKind::FLOATING_SETPOINT);
}

float BIOFFSRComponent::compute_pid_(uint32_t now) {
  this->dt_ = static_cast<float>(now - this->last_time_) / 1000.0f;

  this->error_ = -(this->target_ - this->current_battery_current_);
  if (this->get_switch(SwitchKind::REVERSE))
    this->error_ = -this->error_;

  const float step = this->error_ * this->dt_;
  if (!std::isnan(step))
    this->integral_ += step;
  this->derivative_ = this->dt_ > 0.0f ? (this->error_ - this->previous_error_) / this->dt_ : 0.0f;

  // Incremental form (start from the previous demand) unless pid_mode asks for the absolute PID form
  float base = 0.0f;
  if (!std::isnan(this->previous_output_) && !this->get_switch(SwitchKind::PID_MODE))
    base = this->previous_output_;

  const float k = this->coeff_multiplier_;
  const float alpha_p = COEFF_P * k * this->get_number(NumberKind::KP) * this->error_;
  const float alpha_i = COEFF_I * k * this->get_number(NumberKind::KI) * this->integral_;
  const float alpha_d = COEFF_D * k * this->get_number(NumberKind::KD) * this->derivative_;

  ESP_LOGVV(TAG, "target=%3.2f E=%3.2f I=%3.2f D=%3.2f base=%1.4f P=%1.6f I=%1.6f D=%1.6f", this->target_, this->error_,
            this->integral_, this->derivative_, base, alpha_p, alpha_i, alpha_d);

  return std::min(std::max(base + alpha_p + alpha_i + alpha_d, this->get_number(NumberKind::OUTPUT_MIN)),
                  this->get_number(NumberKind::OUTPUT_MAX));
}

float BIOFFSRComponent::apply_thermostat_(float demand) {
  const float restart = this->get_number(NumberKind::OUTPUT_RESTART);
  if (this->power_sensor_ != nullptr && this->current_power_ < POWER_MINI && this->previous_output_ >= restart) {
    this->thermostat_cut_ = true;
    ESP_LOGVV(TAG, "thermostat cut: restart level %1.2f", restart);
    return restart;
  }
  this->thermostat_cut_ = false;
  return demand;
}

void BIOFFSRComponent::apply_cuts_(bool &idle) const {
  if (!this->get_switch(SwitchKind::ACTIVATION))
    idle = true;
  if (!std::isnan(this->current_battery_voltage_) &&
      this->current_battery_voltage_ < this->get_number(NumberKind::STARTING_BATTERY_VOLTAGE))
    idle = true;
}

float BIOFFSRComponent::idle_level_() const {
  return this->get_switch(SwitchKind::OUTPUT_NEVER_ZERO) ? this->get_number(NumberKind::OUTPUT_MIN) : 0.0f;
}

void BIOFFSRComponent::write_outputs_(float demand, bool idle) {
  const float weight = std::min(std::max(this->get_number(NumberKind::WEIGHT), 0.0f), 1.0f);

  float out1, out2;
  if (idle) {
    // A channel the weight does not exclude stays on the idle level
    out1 = weight < 1.0f ? this->idle_level_() : 0.0f;
    out2 = weight > 0.0f ? this->idle_level_() : 0.0f;
  } else {
    // Each channel follows the demand with its own share (1 at most); a channel that takes part is kept in
    // [output_min, output_max], a channel excluded by the weight (share 0) stays at 0
    const float min = this->get_number(NumberKind::OUTPUT_MIN);
    const float max = this->get_number(NumberKind::OUTPUT_MAX);
    const float share1 = std::min(1.0f, 2.0f * (1.0f - weight));
    const float share2 = std::min(1.0f, 2.0f * weight);
    out1 = share1 > 0.0f ? std::min(std::max(share1 * demand, min), max) : 0.0f;
    out2 = share2 > 0.0f ? std::min(std::max(share2 * demand, min), max) : 0.0f;
  }
  if (!this->get_switch(SwitchKind::OUTPUT1_ENABLE))
    out1 = 0.0f;
  if (!this->get_switch(SwitchKind::OUTPUT2_ENABLE))
    out2 = 0.0f;

  this->output1_ = out1;
  this->output2_ = out2;
  this->device_output1_->set_level(out1);
  this->device_output2_->set_level(out2);
  ESP_LOGVV(TAG, "weight=%1.2f -> output1=%1.4f output2=%1.4f", weight, out1, out2);
}

void BIOFFSRComponent::pid_update() {
  if (this->get_switch(SwitchKind::MANUAL_OVERRIDE))
    return;
  if (std::isnan(this->current_battery_current_))
    return;

  const uint32_t now = millis();
  this->target_ = this->stage_target_();

  float demand = this->apply_thermostat_(this->compute_pid_(now));

  // Loop memory is the demand before the cuts below, so that the loop resumes where it was
  this->last_time_ = now;
  this->previous_error_ = this->error_;
  this->previous_output_ = demand;

  bool idle = false;
  this->apply_cuts_(idle);
  this->final_output_ = idle ? this->idle_level_() : demand;
  this->write_outputs_(demand, idle);

  ESP_LOGVV(TAG, "final demand=%1.4f (idle=%d), thermostat_cut=%d", this->final_output_, idle, this->thermostat_cut_);
  this->pid_computed_callback_.call();
}

}  // namespace esphome::bioffsr
