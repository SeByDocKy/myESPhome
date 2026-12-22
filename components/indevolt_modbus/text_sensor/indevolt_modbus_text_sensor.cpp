#include "indevolt_modbus_text_sensor.h"

namespace esphome::indevolt_modbus {

static const char *const TAG = "indevolt_modbus.text_sensor";

void IndevoltModbusTextSensor::dump_config() {
  LOG_TEXT_SENSOR("", "IndevoltModbus Text Sensor", this);
  ESP_LOGCONFIG(TAG, "  Register: %u  count: %u", this->reg_, this->count_);
}

void IndevoltModbusTextSensor::publish_if_changed_(const std::string &value) {
  if (this->published_ && value == this->last_)
    return;
  this->last_ = value;
  this->published_ = true;
  this->publish_state(value);
}

// Raw bytes of the registers of this item; when `stop_at_nul` the string ends at the first NUL byte
std::string IndevoltModbusTextSensor::decode_bytes_(std::span<const uint8_t> data, bool stop_at_nul) const {
  std::string out;
  const size_t length = static_cast<size_t>(this->count_) * 2u;
  out.reserve(length);
  for (size_t i = 0; i < length; i++) {
    const char c = static_cast<char>(data[this->offset + i]);
    if (stop_at_nul && c == '\0')
      break;
    out.push_back(c);
  }
  return out;
}

void IndevoltModbusTextSensor::parse_and_publish(std::span<const uint8_t> data) {
  if (!this->has_data_(data))
    return;

  switch (this->kind_) {
    case TextKind::CHAR: {
      std::string raw = this->decode_bytes_(data, true);
      std::string text;
      for (char c : raw) {
        if (c >= 0x20 && c <= 0x7E)  // printable ASCII only
          text.push_back(c);
      }
      while (!text.empty() && text.back() == ' ')
        text.pop_back();
      this->publish_if_changed_(text);
      break;
    }
    case TextKind::VERSION3: {
      // 14501 -> V1.45.01
      const uint16_t v = this->word_(data, 0);
      char buf[24];
      snprintf(buf, sizeof(buf), "V%u.%02u.%02u", v / 10000u, (v / 100u) % 100u, v % 100u);
      this->publish_if_changed_(buf);
      break;
    }
    case TextKind::VERSION2: {
      // 108 -> V1.08
      const uint16_t v = this->word_(data, 0);
      char buf[24];
      snprintf(buf, sizeof(buf), "V%u.%02u", v / 100u, v % 100u);
      this->publish_if_changed_(buf);
      break;
    }
    case TextKind::VERSION1: {
      // 15 -> V1.5
      const uint16_t v = this->word_(data, 0);
      char buf[24];
      snprintf(buf, sizeof(buf), "V%u.%u", v / 10u, v % 10u);
      this->publish_if_changed_(buf);
      break;
    }
    case TextKind::STATES: {
      const uint16_t value = this->word_(data, 0);
      std::string label;
      for (const auto &state : this->states_) {
        if (state.first == value) {
          label = state.second;
          break;
        }
      }
      if (label.empty()) {
        char buf[24];
        snprintf(buf, sizeof(buf), "Unknown (%u)", value);
        label = buf;
      }
      this->publish_if_changed_(label);
      break;
    }
    case TextKind::BITS: {
      std::string active;
      const size_t bit_count = static_cast<size_t>(this->count_) * 16u;
      for (size_t bit = 0; bit < bit_count; bit++) {
        if (((this->word_(data, this->count_ - 1u - bit / 16) >> (bit % 16)) & 1u) == 0)
          continue;
        std::string name;
        for (const auto &entry : this->bits_) {
          if (entry.first == bit) {
            name = entry.second;
            break;
          }
        }
        if (name.empty()) {
          char buf[16];
          snprintf(buf, sizeof(buf), "Bit %u", static_cast<unsigned>(bit));
          name = buf;
        }
        if (!active.empty())
          active += ", ";
        active += name;
      }
      this->publish_if_changed_(active.empty() ? std::string("OK") : active);
      break;
    }
  }
}

}  // namespace esphome::indevolt_modbus
