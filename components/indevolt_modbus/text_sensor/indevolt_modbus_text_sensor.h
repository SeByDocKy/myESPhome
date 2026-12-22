#pragma once

#include "esphome/core/component.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "../indevolt_modbus.h"

#include <utility>

namespace esphome::indevolt_modbus {

enum class TextKind : uint8_t {
  CHAR,      // ASCII string (serial number), cut at the first NUL
  STATES,    // numeric state -> label
  BITS,      // bit field -> comma separated list of the active bits (fault status)
  VERSION3,  // 14501 -> V1.45.01
  VERSION2,  // 108 -> V1.08
  VERSION1,  // 15 -> V1.5
};

class IndevoltModbusTextSensor : public text_sensor::TextSensor, public Component, public IndevoltModbusRegisterItem {
 public:
  void dump_config() override;
  void set_kind(TextKind kind) { this->kind_ = kind; }
  void add_state(uint16_t value, const char *label) { this->states_.emplace_back(value, label); }
  /// Bit `bit` of the field: the value is big-endian (highest register first), so bit 0 is in the last register
  void add_bit(uint8_t bit, const char *name) { this->bits_.emplace_back(bit, name); }
  void parse_and_publish(std::span<const uint8_t> data) override;

 protected:
  void publish_if_changed_(const std::string &value);
  std::string decode_bytes_(std::span<const uint8_t> data, bool stop_at_nul) const;

  TextKind kind_{TextKind::CHAR};
  std::vector<std::pair<uint16_t, std::string>> states_;
  std::vector<std::pair<uint8_t, std::string>> bits_;
  std::string last_;
  bool published_{false};
};

}  // namespace esphome::indevolt_modbus
