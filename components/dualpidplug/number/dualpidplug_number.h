#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/number/number.h"
#include "../dualpidplug.h"

namespace esphome::dualpidplug {

class DualPidPlugNumber : public number::Number, public Component, public Parented<DualPidPlug> {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }
  void set_param(Param param) { this->param_ = param; }

 protected:
  void control(float value) override;
  // The gains are stored by the hub, one set per pid_mode
  bool is_gain_() const { return this->param_ == PARAM_KP || this->param_ == PARAM_KI || this->param_ == PARAM_KD; }

  Param param_{PARAM_SETPOINT};
  ESPPreferenceObject pref_;
};

}  // namespace esphome::dualpidplug
