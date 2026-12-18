#pragma once

#include "esphome/components/number/number.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "../open_meteo.h"

namespace esphome {
namespace open_meteo {

/// Overall system efficiency (performance ratio) applied on top of the irradiance-based PV model.
class EfficiencyNumber : public number::Number, public Component, public Parented<OpenMeteoComponent> {
 public:
  void setup() override {
    this->pref_ = this->make_entity_preference<float>();
    float v;
    if (!this->pref_.load(&v) || v < 0.5f || v > 1.2f)
      v = this->parent_->get_efficiency();
    this->parent_->set_efficiency(v);
    this->publish_state(v);
  }
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void control(float value) override {
    this->parent_->set_efficiency(value);
    this->pref_.save(&value);
    this->publish_state(value);
  }
  ESPPreferenceObject pref_;
};

}  // namespace open_meteo
}  // namespace esphome
