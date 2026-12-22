#include "indevolt_modbus_sensor.h"

namespace esphome::indevolt_modbus {

static const char *const TAG = "indevolt_modbus.sensor";

void IndevoltModbusSensor::dump_config() {
  LOG_SENSOR("", "Indevolt Modbus Sensor", this);
  ESP_LOGCONFIG(TAG, "  Register: %u  count: %u  scale: %g", this->reg_, this->count_, this->scale_);
}

void IndevoltModbusSensor::parse_and_publish(std::span<const uint8_t> data) {
  if (!this->has_data_(data))
    return;
  this->publish_state(static_cast<float>(static_cast<double>(this->raw_(data)) * static_cast<double>(this->scale_)));
}

}  // namespace esphome::indevolt_modbus
