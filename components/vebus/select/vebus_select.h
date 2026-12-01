#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/helpers.h"

#include "../vebus.h"

#ifdef USE_ESP32

namespace esphome {
namespace vebus {

// The state is published by the hub from the switch register broadcast by the unit
class VEBusModeSelect : public select::Select, public Parented<VEBusComponent> {
 protected:
  void control(size_t index) override { this->parent_->set_mode(index); }
};

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
