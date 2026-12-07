#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/switch/switch.h"
#include "../bioffsr.h"

namespace esphome::bioffsr {

/// Every switch of the component (activation, manual override, pid mode, reverse, output never zero, output enables).
/// `kind` selects the flag of the hub the switch reads and writes. The state is restored from flash on boot.
class BioffsrSwitch : public switch_::Switch, public Component, public Parented<BIOFFSRComponent> {
 public:
  void setup() override;
  void dump_config() override;
  void set_kind(SwitchKind kind) { this->kind_ = kind; }

 protected:
  void write_state(bool state) override;

  SwitchKind kind_{SwitchKind::ACTIVATION};
  ESPPreferenceObject pref_;
};

}  // namespace esphome::bioffsr
