#pragma once

#include "esphome/core/component.h"
#include "esphome/components/number/number.h"
#include "../indevolt_modbus.h"

namespace esphome::indevolt_modbus {

/// Writable numeric register (power limits, SOC targets, meter power...). The value shown is `register x scale`; a
/// write sends `value / scale` rounded to the register (two registers, high first, for a 32-bit value).
class IndevoltModbusNumber : public number::Number,
                             public Component,
                             public IndevoltModbusRegisterItem,
                             public Parented<IndevoltModbusHub> {
 public:
  void dump_config() override;
  void set_scale(float scale) { this->scale_ = scale != 0.0f ? scale : 1.0f; }
  void parse_and_publish(std::span<const uint8_t> data) override;

 protected:
  void control(float value) override;

  float scale_{1.0f};
};

}  // namespace esphome::indevolt_modbus
