#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/sensor/sensor.h"
#include "../srne.h"

namespace esphome::srne {

enum class CalcMode : uint8_t {
  NONE,                 // plain register
  CHARGING_POWER,       // battery voltage x charging current   (registers 0x0101-0x0102)
  PV_BATTERY_RATIO,     // charging power / PV power in %       (registers 0x0101-0x0109)
  BATTERY_COEFFICIENT,  // system voltage / 12 V                (register 0xE003)
};

/// Numeric register (16 / 32 bit, masked, signed or not) scaled to its unit, or a value computed from registers.
class SrneSensor : public sensor::Sensor, public Component, public SrneItem, public Parented<SrneHub> {
 public:
  void dump_config() override;
  void set_scale(float scale) { this->scale_ = scale; }
  /// The register is a battery voltage parameter: its value is multiplied by the battery coefficient
  void set_voltage_param(bool voltage_param) { this->voltage_param_ = voltage_param; }
  void set_calc_mode(CalcMode mode) { this->calc_mode_ = mode; }
  void on_registers(const uint16_t *regs) override;

 protected:
  float scale_{1.0f};
  bool voltage_param_{false};
  CalcMode calc_mode_{CalcMode::NONE};
};

}  // namespace esphome::srne
