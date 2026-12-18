#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "../battery_planner.h"

namespace esphome {
namespace battery_planner {

enum class SwitchKind : uint8_t { ENABLED = 0, ALLOW_GRID_CHARGE };

class PlannerSwitch : public switch_::Switch, public Component, public Parented<BatteryPlanner> {
 public:
  void set_kind(SwitchKind k) { this->kind_ = k; }
  void setup() override {
    const bool def = this->kind_ == SwitchKind::ENABLED;
    const bool v = this->get_initial_state_with_restore_mode().value_or(def);
    this->apply_(v);
    this->publish_state(v);
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void apply_(bool v) {
    if (this->kind_ == SwitchKind::ENABLED)
      this->parent_->set_enabled(v);
    else
      this->parent_->set_allow_grid_charge(v);
  }
  void write_state(bool state) override {
    this->apply_(state);
    this->publish_state(state);
  }
  SwitchKind kind_{SwitchKind::ENABLED};
};

}  // namespace battery_planner
}  // namespace esphome
