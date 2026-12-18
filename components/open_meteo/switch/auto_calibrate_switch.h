#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "../open_meteo.h"

namespace esphome {
namespace open_meteo {

/// Enables or disables the adaptive calibration of the PV model against measured production.
class AutoCalibrateSwitch : public switch_::Switch, public Component, public Parented<OpenMeteoComponent> {
 public:
  void setup() override {
    bool v = this->get_initial_state_with_restore_mode().value_or(true);
    this->parent_->set_auto_calibrate(v);
    this->publish_state(v);
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void write_state(bool state) override {
    this->parent_->set_auto_calibrate(state);
    this->parent_->rebuild();
    this->publish_state(state);
  }
};

}  // namespace open_meteo
}  // namespace esphome
