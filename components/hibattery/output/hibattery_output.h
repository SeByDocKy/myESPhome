#pragma once

#include "esphome/components/output/float_output.h"
#include "esphome/core/component.h"
#include "../hibattery.h"

namespace esphome::hibattery {

/// 0..1 share of the maximum discharge power, charge power or output ceiling.
class HiBatteryOutput : public output::FloatOutput, public Component, public Parented<HiBatteryHub> {
 public:
  void dump_config() override;
  void set_kind(OutputKind kind) { this->kind_ = kind; }

 protected:
  void write_state(float state) override { this->parent_->set_output_level(this->kind_, state); }

  OutputKind kind_{OutputKind::DISCHARGE_POWER};
};

}  // namespace esphome::hibattery
