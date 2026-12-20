#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "../solcast.h"

namespace esphome {
namespace solcast {

/// Which Solcast estimate feeds the forecast: estimate (central), estimate10 (cloudier than expected) or
/// estimate90 (clearer than expected). Kept in flash. A change is applied at once from the data of the last
/// update (the three estimates are stored), without any API request.
class SolcastEstimateSelect : public select::Select, public Component, public Parented<SolcastComponent> {
 public:
  void setup() override {
    this->pref_ = this->make_entity_preference<uint8_t>();
    uint8_t idx = this->parent_->get_estimate_index();  // the `estimate` option of the hub is the default
    uint8_t saved;
    if (this->pref_.load(&saved) && saved <= 2)
      idx = saved;
    this->parent_->set_estimate_index(idx);
    this->publish_state(this->option_at(idx));
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(const std::string &value) override {
    const auto idx = this->index_of(value);
    if (!idx.has_value())
      return;
    const uint8_t i = static_cast<uint8_t>(*idx);
    this->parent_->set_estimate_index(i);
    this->pref_.save(&i);
    this->publish_state(value);
  }
  ESPPreferenceObject pref_;
};

}  // namespace solcast
}  // namespace esphome
