#include "hibattery_select.h"

#include "esphome/core/log.h"

namespace esphome::hibattery {

static const char *const TAG = "hibattery.select";

void HiBatterySelect::dump_config() { LOG_SELECT("", "Hoymiles HiBattery Select", this); }

void HiBatterySelect::control(size_t index) {
  if (this->kind_ == SelectKind::TOU_PLAN) {
    this->parent_->send_tou_plan(index);
    return;
  }
  // the option strings are the wire values
  this->parent_->set_ems_mode(std::string(this->option_at(index)));
}

}  // namespace esphome::hibattery
