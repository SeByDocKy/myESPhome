#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/number/number.h"
#include "../srne.h"

namespace esphome::srne {

/// Writable register. The value shown is `register x scale`; a write sends `value / scale` rounded to the register.
/// The ten battery voltage parameters are `register x 0.1 V x battery coefficient`, their limits follow the
/// coefficient, and they are written together by the hub.
class SrneNumber : public number::Number, public Component, public SrneItem, public Parented<SrneHub> {
 public:
  void dump_config() override;
  void set_scale(float scale) { this->scale_ = scale != 0.0f ? scale : 1.0f; }
  /// Mark the number as a battery voltage parameter; min / max are the limits for a 12 V battery
  void set_voltage_param(float min_12v, float max_12v) {
    this->voltage_param_ = true;
    this->min_12v_ = min_12v;
    this->max_12v_ = max_12v;
  }
  void on_registers(const uint16_t *regs) override;
  void on_coefficient(uint8_t coefficient) override;

 protected:
  void control(float value) override;

  float scale_{1.0f};
  bool voltage_param_{false};
  float min_12v_{0.0f};
  float max_12v_{0.0f};
};

}  // namespace esphome::srne
