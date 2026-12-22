#include "indevolt_modbus_number.h"

namespace esphome::indevolt_modbus {

static const char *const TAG = "indevolt_modbus.number";

// After a write the battery needs a moment to apply the command: the values read back meanwhile may be old
static constexpr uint32_t WRITE_HOLD_MS = 5000;

void IndevoltModbusNumber::dump_config() {
  LOG_NUMBER("", "Indevolt Modbus Number", this);
  ESP_LOGCONFIG(TAG, "  Register: %u  count: %u  scale: %g", this->reg_, this->count_, this->scale_);
}

void IndevoltModbusNumber::parse_and_publish(std::span<const uint8_t> data) {
  if (!this->has_data_(data) || this->held_())
    return;
  this->publish_state(static_cast<float>(static_cast<double>(this->raw_(data)) * static_cast<double>(this->scale_)));
}

void IndevoltModbusNumber::control(float value) {
  const double scaled = std::round(static_cast<double>(value) / static_cast<double>(this->scale_));
  if (this->count_ >= 2) {
    // 32-bit value: signed or not, high register first
    const bool is_signed = this->sensor_value_type == SensorValueType::S_DWORD;
    const double clamped = std::min(std::max(scaled, is_signed ? -2147483648.0 : 0.0),
                                    is_signed ? 2147483647.0 : 4294967295.0);
    const uint32_t raw = is_signed ? static_cast<uint32_t>(static_cast<int32_t>(clamped))
                                   : static_cast<uint32_t>(clamped);
    const uint16_t words[2] = {static_cast<uint16_t>(raw >> 16), static_cast<uint16_t>(raw & 0xFFFF)};
    this->parent_->write_registers(this->reg_, std::span<const uint16_t>(words, 2));
  } else {
    const bool is_signed = this->sensor_value_type == SensorValueType::S_WORD;
    const double clamped = std::min(std::max(scaled, is_signed ? -32768.0 : 0.0), is_signed ? 32767.0 : 65535.0);
    this->parent_->write_register(this->reg_, static_cast<uint16_t>(static_cast<int32_t>(clamped) & 0xFFFF));
  }
  this->hold_for(WRITE_HOLD_MS);
  this->publish_state(value);
}

}  // namespace esphome::indevolt_modbus
