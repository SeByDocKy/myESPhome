#pragma once

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "../indevolt_modbus.h"

namespace esphome::indevolt_modbus {

/// Numeric register (16/32 bit, signed or not) scaled to its unit.
class IndevoltModbusSensor : public sensor::Sensor, public Component, public IndevoltModbusRegisterItem {
 public:
  void dump_config() override;
  void set_scale(float scale) { this->scale_ = scale; }
  void parse_and_publish(std::span<const uint8_t> data) override;

 protected:
  float scale_{1.0f};
};

}  // namespace esphome::indevolt_modbus
