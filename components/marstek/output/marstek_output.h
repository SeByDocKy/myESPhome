#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/output/float_output.h"
#include "../marstek.h"

namespace esphome::marstek {

/// 0.0 .. 1.0 -> 0 .. max_charge_power of the hub. The request applied is (discharge - charge), so a control loop
/// can drive each output independently.
class MarstekChargeOutput : public output::FloatOutput, public Parented<MarstekHub> {
 protected:
  void write_state(float state) override { this->parent_->set_power_fraction(true, state); }
};

/// 0.0 .. 1.0 -> 0 .. max_discharge_power of the hub
class MarstekDischargeOutput : public output::FloatOutput, public Parented<MarstekHub> {
 protected:
  void write_state(float state) override { this->parent_->set_power_fraction(false, state); }
};

}  // namespace esphome::marstek
