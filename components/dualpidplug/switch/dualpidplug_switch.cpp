#include "dualpidplug_switch.h"

#include "esphome/core/log.h"

namespace esphome::dualpidplug {

static const char *const TAG = "dualpidplug.switch";

void DualPidPlugSwitch::setup() {
  // restore_mode is handled by ESPHome; DISABLED keeps the default of the component
  const bool state = this->get_initial_state_with_restore_mode().value_or(this->parent_->get_option(this->option_));
  this->parent_->set_option(this->option_, state);
  this->publish_state(state);
}

void DualPidPlugSwitch::dump_config() { LOG_SWITCH("", "dualpidplug switch", this); }

void DualPidPlugSwitch::write_state(bool state) {
  this->parent_->set_option(this->option_, state);
  this->publish_state(state);
}

}  // namespace esphome::dualpidplug
