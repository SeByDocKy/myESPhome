#pragma once

#include "esphome/components/number/number.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "../battery_planner.h"

namespace esphome {
namespace battery_planner {

enum class NumberKind : uint8_t { TERMINAL_VALUE = 0, WEAR_COST, SOC_MIN, SOC_MAX };

/// Runtime-adjustable planner parameter, restored from flash (the YAML value is the default).
class PlannerNumber : public number::Number, public Component, public Parented<BatteryPlanner> {
 public:
  void set_kind(NumberKind k) { this->kind_ = k; }
  void setup() override {
    this->pref_ = this->make_entity_preference<float>();
    float v;
    if (!this->pref_.load(&v) || std::isnan(v))
      v = this->current_();
    this->apply_(v);
    this->publish_state(this->current_());
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  float current_() const {
    switch (this->kind_) {
      case NumberKind::TERMINAL_VALUE: return this->parent_->get_terminal_value();
      case NumberKind::WEAR_COST: return this->parent_->get_wear_cost();
      case NumberKind::SOC_MIN: return this->parent_->get_soc_min_percent();
      default: return this->parent_->get_soc_max_percent();
    }
  }
  void apply_(float v) {
    switch (this->kind_) {
      case NumberKind::TERMINAL_VALUE: this->parent_->set_terminal_value(v); break;
      case NumberKind::WEAR_COST: this->parent_->set_wear_cost(v); break;
      case NumberKind::SOC_MIN: this->parent_->set_soc_min_percent(v); break;
      default: this->parent_->set_soc_max_percent(v); break;
    }
  }
  void control(float value) override {
    this->apply_(value);
    const float v = this->current_();  // the hub may have clamped it
    this->pref_.save(&v);
    this->publish_state(v);
  }
  NumberKind kind_{NumberKind::TERMINAL_VALUE};
  ESPPreferenceObject pref_;
};

}  // namespace battery_planner
}  // namespace esphome
