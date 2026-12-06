#include "srne_select.h"
#include "esphome/core/log.h"

namespace esphome::srne {

static const char *const TAG = "srne.select";

void SrneSelect::dump_config() {
  LOG_SELECT("", "SRNE Select", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X  mask: 0x%04X", this->reg_, this->mask_);
}

void SrneSelect::on_registers(const uint16_t *regs) {
  const int64_t value = this->decode_(regs);
  for (size_t i = 0; i < this->values_.size(); i++) {
    if (this->values_[i] == value) {
      this->publish_state(i);
      return;
    }
  }
  ESP_LOGW(TAG, "Register 0x%04X holds %d, which is not one of the options", this->reg_, static_cast<int>(value));
}

void SrneSelect::control(size_t index) {
  if (index >= this->values_.size())
    return;
  uint16_t reg_value = this->values_[index];
  if (this->voltage_setting_) {
    // High byte: system voltage. The low byte (recognized voltage) is written back unchanged.
    uint8_t recognized;
    if (!this->parent_->battery_recognized_voltage(recognized)) {
      ESP_LOGW(TAG, "0xE003 not read yet: the system voltage cannot be changed now");
      return;
    }
    reg_value = static_cast<uint16_t>((reg_value << 8) | recognized);
  }
  if (this->parent_->write_register(this->reg_, reg_value))
    this->publish_state(index);
}

}  // namespace esphome::srne
