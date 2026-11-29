#include "hibattery_number.h"

#include "esphome/core/log.h"

namespace esphome::hibattery {

static const char *const TAG = "hibattery.number";

void HiBatteryNumber::dump_config() { LOG_NUMBER("", "Hoymiles HiBattery Number", this); }

void HiBatteryNumber::control(float value) {
  if (this->kind_ == NumberKind::POWER_SETPOINT) {
    this->parent_->set_power_setpoint(value);
  } else {
    this->parent_->set_max_output_power(value);
  }
}

}  // namespace esphome::hibattery
