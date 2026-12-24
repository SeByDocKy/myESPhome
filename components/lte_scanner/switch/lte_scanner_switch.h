#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "../lte_scanner.h"

namespace esphome::lte_scanner {

class ScanningSwitch : public switch_::Switch, public Component, public Parented<LteScanner> {
 public:
  void setup() override {
    const auto state = this->get_initial_state_with_restore_mode();
    this->write_state(state.value_or(true));
  }

 protected:
  void write_state(bool state) override {
    this->parent_->set_scanning(state);
    this->publish_state(state);
  }
};

}  // namespace esphome::lte_scanner
