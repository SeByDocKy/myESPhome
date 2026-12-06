#include "srne_binary_sensor.h"
#include "esphome/core/log.h"

namespace esphome::srne {

static const char *const TAG = "srne.binary_sensor";

void SrneBinarySensor::dump_config() {
  LOG_BINARY_SENSOR("", "SRNE Binary Sensor", this);
  if (this->status_)
    ESP_LOGCONFIG(TAG, "  Controller connectivity");
  else
    ESP_LOGCONFIG(TAG, "  Register: 0x%04X  mask: 0x%04X", this->reg_, this->mask_);
}

void SrneBinarySensor::on_registers(const uint16_t *regs) {
  if (this->status_)
    return;
  this->publish_state(this->decode_(regs) != 0);
}

void SrneBinarySensor::on_status(bool online) {
  if (this->status_)
    this->publish_state(online);
}

}  // namespace esphome::srne
