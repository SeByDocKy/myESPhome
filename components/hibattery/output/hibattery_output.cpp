#include "hibattery_output.h"

#include "esphome/core/log.h"

namespace esphome::hibattery {

static const char *const TAG = "hibattery.output";

void HiBatteryOutput::dump_config() {
  ESP_LOGCONFIG(TAG, "Hoymiles HiBattery Output");
  LOG_FLOAT_OUTPUT(this);
}

}  // namespace esphome::hibattery
