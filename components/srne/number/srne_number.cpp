#include "srne_number.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <cmath>

namespace esphome::srne {

static const char *const TAG = "srne.number";

void SrneNumber::dump_config() {
  LOG_NUMBER("", "SRNE Number", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X  scale: %g%s", this->reg_, this->scale_,
                this->voltage_param_ ? "  (x battery coefficient)" : "");
}

void SrneNumber::on_registers(const uint16_t *regs) {
  float scale = this->scale_;
  if (this->voltage_param_)
    scale *= static_cast<float>(this->parent_->battery_coefficient());
  this->publish_state(static_cast<float>(static_cast<double>(this->decode_(regs)) * static_cast<double>(scale)));
}

void SrneNumber::on_coefficient(uint8_t coefficient) {
  if (!this->voltage_param_)
    return;
  const float c = static_cast<float>(coefficient);
  this->traits.set_min_value(this->min_12v_ * c);
  this->traits.set_max_value(this->max_12v_ * c);
  this->traits.set_step(0.1f * c);
}

void SrneNumber::control(float value) {
  if (this->voltage_param_) {
    if (this->parent_->write_battery_voltage(this->reg_, value))
      this->publish_state(value);
    return;
  }
  const double raw = std::round(static_cast<double>(value) / static_cast<double>(this->scale_));
  const uint16_t reg_value = static_cast<uint16_t>(std::min(std::max(raw, 0.0), 65535.0));
  if (this->parent_->write_register(this->reg_, reg_value))
    this->publish_state(value);
}

}  // namespace esphome::srne
