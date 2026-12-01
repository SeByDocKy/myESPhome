#pragma once

#include "esphome/core/defines.h"

#ifdef USE_SELECT

#include "esphome/components/select/select.h"
#include "esphome/core/helpers.h"
#include "../smartsolar.h"

#include <vector>

namespace esphome {
namespace smartsolar {

/// A writable choice of the MPPT (see SelectKind). The option names and their register values come from the YAML
/// (`types`): the predefined battery types are charger specific. The state is only published once the charger has
/// confirmed the change.
class SmartSolarSelect : public select::Select, public Parented<SmartSolar> {
 public:
  // int on purpose: cv.enum() emits integer literals in the generated code
  void set_kind(int kind) { this->kind_ = static_cast<SelectKind>(kind); }
  SelectKind get_kind() const { return this->kind_; }
  void add_value(int value) { this->values_.push_back(static_cast<uint8_t>(value)); }

  /// Register value of the option at `index`.
  bool value_at(size_t index, uint32_t &value) const {
    if (index >= this->values_.size())
      return false;
    value = this->values_[index];
    return true;
  }
  /// Publish the option that has this register value. False when no option has it.
  bool publish_value(uint32_t value) {
    for (size_t i = 0; i < this->values_.size(); i++) {
      if (this->values_[i] == value) {
        this->publish_state(i);
        return true;
      }
    }
    return false;
  }

 protected:
  void control(size_t index) override { this->parent_->write_select(this->kind_, index); }

  SelectKind kind_{SELECT_BATTERY_TYPE};
  std::vector<uint8_t> values_;
};

}  // namespace smartsolar
}  // namespace esphome

#endif  // USE_SELECT
