#include "marstek_button.h"

namespace esphome::marstek {

static const char *const TAG = "marstek.button";

void MarstekButton::press_action() {
  ESP_LOGI(TAG, "'%s': writing %u to register %u", LOG_STR_ARG(this->get_log_name()), this->command_, this->reg_);
  this->parent_->write_register(this->reg_, this->command_);
}

}  // namespace esphome::marstek
