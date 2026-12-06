#include "srne_text_sensor.h"
#include "esphome/core/log.h"

#include <string>

namespace esphome::srne {

static const char *const TAG = "srne.text_sensor";

static const char *const CHARGING_MODES[] = {
    "Charging deactivated", "Charging activated", "MPPT charge mode", "Equalizing charge mode",
    "Boost charge mode",    "Float charge mode",  "Current limiting",
};

static const char *const BATTERY_TYPES[] = {"User defined", "Open (FLD)", "Sealed (SLD)", "Gel", "Lithium"};

// Register 0x0121. Entry i is bit i of the register.
static const char *const FAULTS_HI[16] = {
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Main power supply",
    "No battery detected",
    "Battery high temperature protection => prohibit charging",
    "Battery low temperature protection => prohibit charging",
    "Overcharge protection => no charging",
    "Battery low temperature protection > stopping charging",
    "Battery reversed",
    "Capacitor overvoltage",
    "Induction probe damaged (street light)",
    "Load open circuit (street light)",
};

// Register 0x0122. Entry i is bit i of the register.
static const char *const FAULTS_LOW[16] = {
    "Battery overdischarge",
    "Battery overvoltage",
    "Battery undervoltage",
    "Load short-circuit",
    "Load overpower",
    "Controller temperature too high",
    "Battery high temperature protection => prohibit charging",
    "Photovoltaic input overpower",
    "Reserved",
    "Photovoltaic input overvoltage",
    "Reserved",
    "Photovoltaic working point overvoltage",
    "Solar panel reversed",
    "Reserved",
    "Reserved",
    "Reserved",
};

void SrneTextSensor::dump_config() {
  LOG_TEXT_SENSOR("", "SRNE Text Sensor", this);
  ESP_LOGCONFIG(TAG, "  Register: 0x%04X  count: %u", this->reg_, this->count_);
}

static std::string fault_list(uint16_t mask, const char *const *names) {
  std::string list;
  for (uint8_t i = 0; i < 16; i++) {
    if ((mask & (1u << i)) == 0)
      continue;
    if (!list.empty())
      list.append(";");
    list.append(names[i]);
  }
  return list;
}

void SrneTextSensor::on_registers(const uint16_t *regs) {
  switch (this->kind_) {
    case TextKind::PRODUCT_MODEL: {
      std::string model;
      for (uint8_t i = 0; i < this->count_; i++) {
        model.push_back(static_cast<char>(regs[i] >> 8));
        model.push_back(static_cast<char>(regs[i] & 0xFF));
      }
      // Padded with spaces or NUL characters
      const size_t end = model.find_last_not_of(std::string(" \0", 2));
      model.erase(end == std::string::npos ? 0 : end + 1);
      this->publish_state(model);
      break;
    }
    case TextKind::PRODUCT_TYPE: {
      const uint16_t value = regs[0] & this->mask_;
      this->publish_state(value == 0 ? "Controller" : value == 1 ? "Inverter" : "Unknown");
      break;
    }
    case TextKind::CHARGING_MODE: {
      const uint16_t value = regs[0] & this->mask_;
      this->publish_state(value < std::size(CHARGING_MODES) ? CHARGING_MODES[value] : "Unknown");
      break;
    }
    case TextKind::BATTERY_TYPE: {
      const uint16_t value = regs[0];
      this->publish_state(value < std::size(BATTERY_TYPES) ? BATTERY_TYPES[value] : "Unknown");
      break;
    }
    case TextKind::FAULTS_HI:
      this->publish_state(fault_list(regs[0], FAULTS_HI));
      break;
    case TextKind::FAULTS_LOW:
      this->publish_state(fault_list(regs[0], FAULTS_LOW));
      break;
  }
}

}  // namespace esphome::srne
