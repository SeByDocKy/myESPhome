#pragma once

#include "esphome/components/button/button.h"
#include "esphome/core/component.h"
#include "../hibattery.h"

namespace esphome::hibattery {

enum class ButtonKind : uint8_t { REBOOT, RELEASE_CONTROL, SEND_TOU_PLAN, READ_TOU_PLAN };

class HiBatteryButton : public button::Button, public Component, public Parented<HiBatteryHub> {
 public:
  void dump_config() override;
  void set_kind(ButtonKind kind) { this->kind_ = kind; }

 protected:
  void press_action() override;

  ButtonKind kind_{ButtonKind::REBOOT};
};

}  // namespace esphome::hibattery
