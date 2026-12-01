#pragma once

#include "esphome/components/button/button.h"
#include "esphome/core/helpers.h"

#include "../vebus.h"

#ifdef USE_ESP32

namespace esphome {
namespace vebus {

class VEBusForceStateButton : public button::Button, public Parented<VEBusComponent> {
 public:
  void set_action(uint8_t action) { this->action_ = action; }

 protected:
  void press_action() override { this->parent_->force_charge_state(this->action_); }

  uint8_t action_{0};
};

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
