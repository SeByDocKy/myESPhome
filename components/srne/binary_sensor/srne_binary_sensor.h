#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "../srne.h"

namespace esphome::srne {

/// ON when a bit of a register is set (load state, street light) or, for the `status` entity, while the controller
/// answers on the Modbus bus.
class SrneBinarySensor : public binary_sensor::BinarySensor, public Component, public SrneItem, public Parented<SrneHub> {
 public:
  void dump_config() override;
  void set_status(bool status) { this->status_ = status; }
  void on_registers(const uint16_t *regs) override;
  void on_status(bool online) override;

 protected:
  bool status_{false};
};

}  // namespace esphome::srne
