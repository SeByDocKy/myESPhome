#include "ohmpilot_number.h"

namespace esphome::ohmpilot {

static const char *const TAG = "ohmpilot.number";

void PowerSetpointNumber::dump_config() { LOG_NUMBER("", "Ohmpilot Power Setpoint", this); }

void PowerSetpointNumber::control(float value) {
  this->parent_->set_power_setpoint(value);
  this->publish_state(value);
}

void MaxTemperatureNumber::setup() {
  float value = 0.0f;
  this->pref_ = this->make_entity_preference<float>();
  if (!this->pref_.load(&value))
    value = 0.0f;
  this->parent_->set_max_temperature(value);
  this->publish_state(value);
}

void MaxTemperatureNumber::dump_config() { LOG_NUMBER("", "Ohmpilot Max Temperature", this); }

void MaxTemperatureNumber::control(float value) {
  this->parent_->set_max_temperature(value);
  this->pref_.save(&value);
  this->publish_state(value);
}

}  // namespace esphome::ohmpilot
