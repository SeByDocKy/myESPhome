#include "hibattery_button.h"

#include "esphome/core/log.h"

namespace esphome::hibattery {

static const char *const TAG = "hibattery.button";

void HiBatteryButton::dump_config() { LOG_BUTTON("", "Hoymiles HiBattery Button", this); }

void HiBatteryButton::press_action() {
  switch (this->kind_) {
    case ButtonKind::REBOOT:
      this->parent_->reboot();
      break;
    case ButtonKind::RELEASE_CONTROL:
      this->parent_->release_control();
      break;
    case ButtonKind::SEND_TOU_PLAN:
      this->parent_->send_selected_tou_plan();
      break;
    case ButtonKind::READ_TOU_PLAN:
      this->parent_->read_tou_plan();
      break;
  }
}

}  // namespace esphome::hibattery
