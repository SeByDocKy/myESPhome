#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "../battery_planner.h"

namespace esphome {
namespace battery_planner {

/// control_mode: follow_load (index 0, default), plan (1) or self_consumption (2), restored from flash.
class ControlModeSelect : public select::Select, public Component, public Parented<BatteryPlanner> {
 public:
  void setup() override {
    this->pref_ = this->make_entity_preference<uint8_t>();
    uint8_t idx = 0;
    if (!this->pref_.load(&idx) || idx > 2)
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

/// price_profile / price_profile_next: choose among the profiles of price_schedule. The values are
/// stored by the hub (they also change at each tariff day boundary), the select only mirrors them.
enum class ProfileKind : uint8_t { NOW = 0, NEXT = 1 };

class PriceProfileSelect : public select::Select, public Component, public Parented<BatteryPlanner> {
 public:
  void set_kind(ProfileKind k) { this->kind_ = k; }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(const std::string &value) override {
    const auto idx = this->index_of(value);
    if (!idx.has_value())
      return;
    if (this->kind_ == ProfileKind::NOW)
      this->parent_->set_profile_now_index(*idx);
    else
      this->parent_->set_profile_next_index(*idx);
  }
  ProfileKind kind_{ProfileKind::NOW};
};

}  // namespace battery_planner
}  // namespace esphome
