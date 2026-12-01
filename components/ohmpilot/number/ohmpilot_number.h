#pragma once

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/components/number/number.h"
#include "../ohmpilot.h"

namespace esphome::ohmpilot {

/// Requested heating power. Always starts at 0 W after a reboot.
class PowerSetpointNumber : public number::Number, public Component, public Parented<OhmpilotHub> {
 public:
  void setup() override { this->publish_state(0); }
  void dump_config() override;

 protected:
  void control(float value) override;
};

/// Temperature above which 0 W is sent (0: no limit). Saved in flash.
class MaxTemperatureNumber : public number::Number, public Component, public Parented<OhmpilotHub> {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(float value) override;
  ESPPreferenceObject pref_;
};

}  // namespace esphome::ohmpilot
