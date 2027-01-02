#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/output/float_output.h"
#include "../indevolt_modbus.h"

namespace esphome::indevolt_modbus {

/// 0.0 .. 1.0 -> 0 .. max_charge_power of the hub. The request applied is (discharge - charge), so a control loop
/// can drive each output independently.
class IndevoltModbusChargeOutput : public output::FloatOutput, public Parented<IndevoltModbusHub> {
 protected:
  void write_state(float state) override { this->parent_->set_power_fraction(true, state); }
};

/// 0.0 .. 1.0 -> 0 .. max_discharge_power of the hub
class IndevoltModbusDischargeOutput : public output::FloatOutput, public Parented<IndevoltModbusHub> {
 protected:
  void write_state(float state) override { this->parent_->set_power_fraction(false, state); }
};

}  // namespace esphome::indevolt_modbus
