#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "../tempo.h"

namespace esphome {
namespace tempo {

/// "Follow Tempo": when on, the colours of the day select the price profiles of battery_planner; when off,
/// the profiles are left alone (fixed profile chosen with the planner's selects). The colours keep being read.
class TempoFollowSwitch : public switch_::Switch, public Component, public Parented<TempoComponent> {
 public:
  void setup() override {
    const bool v = this->get_initial_state_with_restore_mode().value_or(true);
    this->parent_->set_follow(v);
    this->publish_state(v);
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void write_state(bool state) override {
    this->parent_->set_follow(state);
    this->publish_state(state);
  }
};

}  // namespace tempo
}  // namespace esphome
