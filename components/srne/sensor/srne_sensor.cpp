#include "srne_sensor.h"
#include "esphome/core/log.h"

namespace esphome::srne {

static const char *const TAG = "srne.sensor";

void SrneSensor::dump_config() {
  LOG_SENSOR("", "SRNE Sensor", this);
  if (this->calc_mode_ != CalcMode::NONE)
    ESP_LOGCONFIG(TAG, "  Computed from registers 0x%04X-0x%04X", this->reg_, this->reg_ + this->count_ - 1);
  else
    ESP_LOGCONFIG(TAG, "  Register: 0x%04X  count: %u  scale: %g", this->reg_, this->count_, this->scale_);
}

void SrneSensor::on_registers(const uint16_t *regs) {
  switch (this->calc_mode_) {
    case CalcMode::CHARGING_POWER: {
      // 0x0101: battery voltage (0.1 V), 0x0102: charging current (0.01 A)
      const float voltage = static_cast<float>(regs[0]) * 0.1f;
      const float current = static_cast<float>(regs[1]) * 0.01f;
      this->publish_state(voltage * current);
      return;
    }
    case CalcMode::PV_BATTERY_RATIO: {
      // 0x0101..0x0109: charging power / PV power (0x0109, W)
      const float charging_power = static_cast<float>(regs[0]) * 0.1f * static_cast<float>(regs[1]) * 0.01f;
      const float pv_power = static_cast<float>(regs[8]);
      this->publish_state(pv_power != 0.0f ? charging_power / pv_power * 100.0f : 0.0f);
      return;
    }
    case CalcMode::BATTERY_COEFFICIENT:
      // 0xE003 high byte: system voltage = 12 V x coefficient
      this->publish_state(static_cast<float>((regs[0] >> 8) / 12));
      return;
    case CalcMode::NONE:
      break;
  }

  float scale = this->scale_;
  if (this->voltage_param_)
    scale *= static_cast<float>(this->parent_->battery_coefficient());
  this->publish_state(static_cast<float>(static_cast<double>(this->decode_(regs)) * static_cast<double>(scale)));
}

}  // namespace esphome::srne
