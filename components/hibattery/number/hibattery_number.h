#pragma once

#include "esphome/components/number/number.h"
#include "esphome/core/component.h"
#include "../hibattery.h"

namespace esphome::hibattery {

/// power_setpoint: positive = charge, negative = discharge; NAN while the hub does not drive the battery.
/// max_output_power: ceiling of the grid-tied output (not reported back by the battery).
class HiBatteryNumber : public number::Number, public Component, public Parented<HiBatteryHub> {
 public:
  void dump_config() override;
  void set_kind(NumberKind kind) { this->kind_ = kind; }

 protected:
  void control(float value) override;

  NumberKind kind_{NumberKind::POWER_SETPOINT};
};

}  // namespace esphome::hibattery
