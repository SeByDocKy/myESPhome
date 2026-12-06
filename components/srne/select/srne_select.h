#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/select/select.h"
#include "../srne.h"

#include <vector>

namespace esphome::srne {

/// Choice stored in a register: the n-th option maps to the n-th value (added in the same order).
/// The `battery_voltage_setting` select only changes the high byte (system voltage) of 0xE003.
class SrneSelect : public select::Select, public Component, public SrneItem, public Parented<SrneHub> {
 public:
  void dump_config() override;
  void add_value(uint16_t value) { this->values_.push_back(value); }
  void set_voltage_setting(bool voltage_setting) { this->voltage_setting_ = voltage_setting; }
  void on_registers(const uint16_t *regs) override;

 protected:
  void control(size_t index) override;

  std::vector<uint16_t> values_;
  bool voltage_setting_{false};
};

}  // namespace esphome::srne
