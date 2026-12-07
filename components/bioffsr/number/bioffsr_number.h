#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/number/number.h"
#include "../bioffsr.h"

namespace esphome::bioffsr {

/// Every number of the component (setpoints, battery voltages, PID gains, output limits, weight). `kind` selects the
/// value of the hub the number reads and writes. The value is restored from flash on boot.
class BioffsrNumber : public number::Number, public Component, public Parented<BIOFFSRComponent> {
 public:
  void setup() override;
  void dump_config() override;
  void set_kind(NumberKind kind) { this->kind_ = kind; }

 protected:
  void control(float value) override;

  NumberKind kind_{NumberKind::KP};
  ESPPreferenceObject pref_;
};

}  // namespace esphome::bioffsr
