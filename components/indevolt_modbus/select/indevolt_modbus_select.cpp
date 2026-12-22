#include "indevolt_modbus_select.h"

namespace esphome::indevolt_modbus {

static const char *const TAG = "indevolt_modbus.select";

// After a write the battery needs a moment to apply the command: the values read back meanwhile may be old
static constexpr uint32_t WRITE_HOLD_MS = 5000;

void IndevoltModbusSelect::dump_config() {
  LOG_SELECT("", "IndevoltModbus Select", this);
  ESP_LOGCONFIG(TAG, "  Register: %u", this->reg_);
}

void IndevoltModbusSelect::parse_and_publish(std::span<const uint8_t> data) {
  if (!this->has_data_(data) || this->held_())
    return;
  const uint16_t value = this->word_(data, 0);
  for (size_t i = 0; i < this->values_.size(); i++) {
    if (this->values_[i] == value) {
      this->publish_state(i);
      return;
    }
  }
  ESP_LOGD(TAG, "Register %u holds %u, which is not one of the options of '%s'", this->reg_, value,
           LOG_STR_ARG(this->get_log_name()));
}

void IndevoltModbusSelect::control(size_t index) {
  if (index >= this->values_.size())
    return;
  this->parent_->write_register(this->reg_, this->values_[index]);
  this->hold_for(WRITE_HOLD_MS);
  this->publish_state(index);
}

}  // namespace esphome::indevolt_modbus
