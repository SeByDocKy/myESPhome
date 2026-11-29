#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/component.h"
#include "../hibattery.h"

namespace esphome::hibattery {

/// ems_mode: general / mqtt_ctrl / tou_plan. tou_plan: plans of the hub, sent to the battery when selected.
class HiBatterySelect : public select::Select, public Component, public Parented<HiBatteryHub> {
 public:
  void dump_config() override;
  void set_kind(SelectKind kind) { this->kind_ = kind; }

 protected:
  void control(size_t index) override;

  SelectKind kind_{SelectKind::EMS_MODE};
};

}  // namespace esphome::hibattery
