#pragma once

#include "esphome/components/number/number.h"
#include "esphome/core/helpers.h"

#include "../vebus.h"

#ifdef USE_ESP32

namespace esphome {
namespace vebus {

class VEBusEssSetpointNumber : public number::Number, public Parented<VEBusComponent> {
 protected:
  void control(float value) override {
    if (this->parent_->set_ess_setpoint(value))
      this->publish_state(value);
  }
};

// The state is published by the hub, once the unit has accepted the value
class VEBusAcInputLimitNumber : public number::Number, public Parented<VEBusComponent> {
 protected:
  void control(float value) override { this->parent_->set_ac_input_current_limit(value); }
};

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
