#pragma once

#include "esphome/core/component.h"
#include "esphome/components/output/float_output.h"
#include "../ohmpilot.h"

namespace esphome::ohmpilot {

/// Float output 0..1 mapped to 0..max_power, to be driven by a regulator (PID, ...)
class OhmpilotOutput : public output::FloatOutput, public Component, public Parented<OhmpilotHub> {
 public:
  void dump_config() override;

 protected:
  void write_state(float state) override;
};

}  // namespace esphome::ohmpilot
