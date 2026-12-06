#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "../srne.h"

namespace esphome::srne {

enum class TextKind : uint8_t {
  PRODUCT_MODEL,  // 8 registers of ASCII (0x000C-0x0013)
  PRODUCT_TYPE,   // 0x000B low byte: controller / inverter
  CHARGING_MODE,  // 0x0120 low byte
  BATTERY_TYPE,   // 0xE004
  FAULTS_HI,      // 0x0121 bit field
  FAULTS_LOW,     // 0x0122 bit field
};

/// Text decoded from registers: model name, enumerations (product type, charging mode, battery type) and the lists
/// of warnings and faults.
class SrneTextSensor : public text_sensor::TextSensor, public Component, public SrneItem, public Parented<SrneHub> {
 public:
  void dump_config() override;
  void set_kind(TextKind kind) { this->kind_ = kind; }
  void on_registers(const uint16_t *regs) override;

 protected:
  TextKind kind_{TextKind::PRODUCT_MODEL};
};

}  // namespace esphome::srne
