#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/select/select.h"
#include "../bioffsr.h"

namespace esphome::bioffsr {

/// Every select of the component. `coeff_multiplier` chooses the multiplier applied to the P, I and D coefficients
/// ("10", "1", "0.1" or "0.01"; default "1"). The chosen option is restored from flash on boot.
class BioffsrSelect : public select::Select, public Component, public Parented<BIOFFSRComponent> {
 public:
  void setup() override;
  void dump_config() override;
  void set_kind(SelectKind kind) { this->kind_ = kind; }
  void set_initial_index(uint8_t index) { this->initial_index_ = index; }

 protected:
  void control(size_t index) override;
  void apply_(size_t index);

  SelectKind kind_{SelectKind::COEFF_MULTIPLIER};
  uint8_t initial_index_{0};
  ESPPreferenceObject pref_;
};

}  // namespace esphome::bioffsr
