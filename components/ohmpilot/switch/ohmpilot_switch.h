#pragma once

#include "esphome/core/component.h"
#include "esphome/components/switch/switch.h"
#include "../ohmpilot.h"

namespace esphome::ohmpilot {

/// ON: the set point is written periodically. OFF: nothing is written to the set point register.
class ControlSwitch : public switch_::Switch, public Component, public Parented<OhmpilotHub> {
 public:
  void setup() override;
  void dump_config() override;

 protected:
  void write_state(bool state) override;
};

}  // namespace esphome::ohmpilot
