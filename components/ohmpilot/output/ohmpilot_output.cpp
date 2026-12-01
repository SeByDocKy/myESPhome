#include "ohmpilot_output.h"

namespace esphome::ohmpilot {

static const char *const TAG = "ohmpilot.output";

void OhmpilotOutput::dump_config() {
  ESP_LOGCONFIG(TAG, "Ohmpilot Output");
  LOG_FLOAT_OUTPUT(this);
}

void OhmpilotOutput::write_state(float state) {
  this->parent_->set_power_setpoint(state * this->parent_->max_power());
}

}  // namespace esphome::ohmpilot
