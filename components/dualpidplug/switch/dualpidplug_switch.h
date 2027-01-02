#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/switch/switch.h"
#include "../dualpidplug.h"

namespace esphome::dualpidplug {

class DualPidPlugSwitch : public switch_::Switch, public Component, public Parented<DualPidPlug> {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }
  void set_option(Option option) { this->option_ = option; }

 protected:
  void write_state(bool state) override;

  Option option_{OPTION_ACTIVATION};
};

}  // namespace esphome::dualpidplug
