#include "ohmpilot_switch.h"

namespace esphome::ohmpilot {

static const char *const TAG = "ohmpilot.switch";

void ControlSwitch::setup() {
  const bool state = this->get_initial_state_with_restore_mode().value_or(true);
  this->parent_->set_control_enabled(state);
  this->publish_state(state);
}

void ControlSwitch::dump_config() { LOG_SWITCH("", "Ohmpilot Control", this); }

void ControlSwitch::write_state(bool state) {
  this->parent_->set_control_enabled(state);
  this->publish_state(state);
}

}  // namespace esphome::ohmpilot
