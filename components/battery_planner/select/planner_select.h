#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "../battery_planner.h"

namespace esphome {
namespace battery_planner {

/// control_mode: follow_load (index 0, default) or plan (index 1), restored from flash.
class ControlModeSelect : public select::Select, public Component, public Parented<BatteryPlanner> {
 public:
  void setup() override {
    this->pref_ = this->make_entity_preference<uint8_t>();
    uint8_t idx = 0;
    if (!this->pref_.load(&idx) || idx > 1)
      idx = 0;
    this->parent_->set_control_mode(static_cast<ControlMode>(idx));
    this->publish_state(this->option_at(idx));
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(const std::string &value) override {
    const auto idx = this->index_of(value);
    if (!idx.has_value())
      return;
    const uint8_t i = static_cast<uint8_t>(*idx);
    this->parent_->set_control_mode(static_cast<ControlMode>(i));
    this->pref_.save(&i);
    this->publish_state(value);
  }
  ESPPreferenceObject pref_;
};

}  // namespace battery_planner
}  // namespace esphome
