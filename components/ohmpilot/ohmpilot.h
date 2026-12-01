#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/components/modbus_controller/modbus_controller.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif

#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace esphome::ohmpilot {

// Wire (0-based) holding register addresses, as seen in the GEN24 <-> Ohmpilot captures
static constexpr uint16_t REG_INFO = 40004;      // 39 registers: manufacturer, model, serial, version
static constexpr uint16_t REG_TIME = 40399;      // 5 registers: 0, 0, epoch high, epoch low, UTC offset (min)
static constexpr uint16_t REG_DESCRIPTION = 40434;   // 10 registers: user given name
static constexpr uint16_t REG_CONNECTED_TO = 40451;  // 16 registers: paired inverter, "FRO:..."
static constexpr uint16_t REG_SETPOINT = 40599;  // 2 registers: int32, W
static constexpr uint16_t REG_STATUS = 40799;    // 10 registers: status, power, current, energy, temperature
static constexpr uint8_t INFO_COUNT = 39;
static constexpr uint8_t STATUS_COUNT = 10;
static constexpr uint8_t DESCRIPTION_COUNT = 10;
static constexpr uint8_t CONNECTED_TO_COUNT = 16;

/// Configuration of the Ohmpilot (read only). Each one is polled only when its entity is declared.
enum ConfigItem : uint8_t {
  CFG_LANGUAGE = 0,
  CFG_DEVICE_MAX_POWER,
  CFG_HEATER_MAX_POWER,
  CFG_ADAPT_DAY_CURVE,
  CFG_MIN_TEMPERATURE_1,
  CFG_HEATER_MODE,
  CFG_MAX_TEMPERATURE_ENABLED,
  CFG_MAX_TEMPERATURE_SETTING,
  CFG_COUNT,
};

/// A block of holding registers polled by the modbus_controller and handed to the hub
class OhmpilotBlock : public modbus_controller::SensorItem {
 public:
  void configure(uint16_t reg, uint8_t count) {
    this->register_type = modbus::EntityType::HOLDING;
    this->sensor_value_type = modbus::helpers::SensorValueType::RAW;
    this->set_address(reg);
    this->set_offset_from_start_address(0);
    this->set_register_size(static_cast<uint8_t>(count * 2u));
    this->bitmask = 0xFFFFFFFF;
    this->size_ = static_cast<size_t>(count) * 2u;
  }
  void set_callback(std::function<void(const uint8_t *)> &&callback) { this->callback_ = std::move(callback); }
  void parse_and_publish(std::span<const uint8_t> data) override {
    if (data.size() < static_cast<size_t>(this->offset) + this->size_ || !this->callback_)
      return;
    this->callback_(data.data() + this->offset);
  }

 protected:
  size_t size_{0};
  std::function<void(const uint8_t *)> callback_{};
};

class OhmpilotWriter : public modbus_controller::WriterEntity {
 public:
  void init(modbus_controller::ModbusController *controller) { this->set_controller_(controller); }
};

class OhmpilotHub : public Component {
 public:
  void setup() override;
  void dump_config() override;
  /// Must run before the controllers' setup(), which builds their read ranges
  float get_setup_priority() const override { return setup_priority::DATA + 1.0f; }

  // ---- Configuration
  void set_controller(modbus_controller::ModbusController *c) { this->controller_ = c; }
  void set_info_controller(modbus_controller::ModbusController *c) { this->info_controller_ = c; }
#ifdef USE_TIME
  void set_time(time::RealTimeClock *clock) { this->time_ = clock; }
#endif
  void set_max_power(uint16_t watts) { this->max_power_ = watts; }
  void set_setpoint_interval(uint32_t ms) { this->setpoint_interval_ = ms; }
  void set_time_sync_interval(uint32_t ms) { this->time_sync_interval_ = ms; }
  void set_command_timeout(uint32_t ms) { this->command_timeout_ = ms; }
  void set_temperature_hysteresis(float k) { this->hysteresis_ = k; }
  uint16_t max_power() const { return this->max_power_; }

#ifdef USE_SENSOR
  void set_device_max_power_sensor(sensor::Sensor *s) { this->device_max_power_sensor_ = s; }
  void set_heater_max_power_sensor(sensor::Sensor *s) { this->heater_max_power_sensor_ = s; }
  void set_min_temperature_1_sensor(sensor::Sensor *s) { this->min_temperature_sensor_ = s; }
  void set_max_temperature_setting_sensor(sensor::Sensor *s) { this->max_temperature_setting_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_language_text_sensor(text_sensor::TextSensor *s) { this->language_text_sensor_ = s; }
  void set_heater_mode_text_sensor(text_sensor::TextSensor *s) { this->heater_mode_text_sensor_ = s; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_adapt_day_curve_binary_sensor(binary_sensor::BinarySensor *s) { this->day_curve_binary_sensor_ = s; }
  void set_max_temperature_enabled_binary_sensor(binary_sensor::BinarySensor *s) {
    this->max_temperature_enabled_binary_sensor_ = s;
  }
#endif

  // ---- Commands
  /// Requested heating power in W, clamped to 0..max_power
  void set_power_setpoint(float watts);
  /// false: nothing is written to the set point register any more (a last 0 W is sent first)
  void set_control_enabled(bool enabled);
  /// 0 or NAN disables the limit
  void set_max_temperature(float celsius) { this->max_temperature_ = celsius; }

#ifdef USE_SENSOR
  void set_power_sensor(sensor::Sensor *s) { this->power_sensor_ = s; }
  void set_current_sensor(sensor::Sensor *s) { this->current_sensor_ = s; }
  void set_energy_sensor(sensor::Sensor *s) { this->energy_sensor_ = s; }
  void set_temperature_sensor(sensor::Sensor *s) { this->temperature_sensor_ = s; }
  void set_status_code_sensor(sensor::Sensor *s) { this->status_code_sensor_ = s; }
  void set_applied_setpoint_sensor(sensor::Sensor *s) { this->applied_setpoint_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_manufacturer_text_sensor(text_sensor::TextSensor *s) { this->manufacturer_text_sensor_ = s; }
  void set_model_text_sensor(text_sensor::TextSensor *s) { this->model_text_sensor_ = s; }
  void set_serial_number_text_sensor(text_sensor::TextSensor *s) { this->serial_text_sensor_ = s; }
  void set_firmware_version_text_sensor(text_sensor::TextSensor *s) { this->version_text_sensor_ = s; }
  void set_status_text_sensor(text_sensor::TextSensor *s) { this->status_text_sensor_ = s; }
  void set_description_text_sensor(text_sensor::TextSensor *s) { this->description_text_sensor_ = s; }
  void set_connected_to_text_sensor(text_sensor::TextSensor *s) { this->connected_to_text_sensor_ = s; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_connected_binary_sensor(binary_sensor::BinarySensor *s) { this->connected_binary_sensor_ = s; }
  void set_temperature_limit_binary_sensor(binary_sensor::BinarySensor *s) { this->limit_binary_sensor_ = s; }
  void set_command_timeout_binary_sensor(binary_sensor::BinarySensor *s) { this->timeout_binary_sensor_ = s; }
#endif

 protected:
  void parse_status_(const uint8_t *data);
  void parse_info_(const uint8_t *data);
  void send_setpoint_();
  void send_time_();
  void set_connected_(bool connected);
  bool write_setpoint_(int32_t watts);
  void add_config_blocks_();
  void add_config_block_(ConfigItem item, uint16_t reg, uint8_t count);
  void parse_config_(ConfigItem item, const uint8_t *data);

  modbus_controller::ModbusController *controller_{nullptr};
  modbus_controller::ModbusController *info_controller_{nullptr};
#ifdef USE_TIME
  time::RealTimeClock *time_{nullptr};
#endif

  OhmpilotBlock status_block_;
  OhmpilotBlock info_block_;
  OhmpilotBlock config_blocks_[CFG_COUNT];
#ifdef USE_TEXT_SENSOR
  OhmpilotBlock description_block_;
  OhmpilotBlock connected_to_block_;
#endif
  // One writer per kind of write, so that they never share a queue slot
  OhmpilotWriter setpoint_writer_;
  OhmpilotWriter time_writer_;

  uint16_t max_power_{0};
  uint32_t setpoint_interval_{2000};
  uint32_t time_sync_interval_{3600000};
  uint32_t command_timeout_{0};
  float hysteresis_{2.0f};

  uint16_t requested_power_{0};
  uint32_t last_command_{0};
  bool control_enabled_{true};
  float max_temperature_{0.0f};
  float temperature_{NAN};
  bool limit_active_{false};
  bool connected_{false};
  uint32_t last_time_sync_{0};
  bool time_synced_{false};

#ifdef USE_SENSOR
  sensor::Sensor *power_sensor_{nullptr};
  sensor::Sensor *current_sensor_{nullptr};
  sensor::Sensor *energy_sensor_{nullptr};
  sensor::Sensor *temperature_sensor_{nullptr};
  sensor::Sensor *status_code_sensor_{nullptr};
  sensor::Sensor *applied_setpoint_sensor_{nullptr};
  sensor::Sensor *device_max_power_sensor_{nullptr};
  sensor::Sensor *heater_max_power_sensor_{nullptr};
  sensor::Sensor *min_temperature_sensor_{nullptr};
  sensor::Sensor *max_temperature_setting_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *manufacturer_text_sensor_{nullptr};
  text_sensor::TextSensor *model_text_sensor_{nullptr};
  text_sensor::TextSensor *serial_text_sensor_{nullptr};
  text_sensor::TextSensor *version_text_sensor_{nullptr};
  text_sensor::TextSensor *status_text_sensor_{nullptr};
  text_sensor::TextSensor *description_text_sensor_{nullptr};
  text_sensor::TextSensor *connected_to_text_sensor_{nullptr};
  text_sensor::TextSensor *language_text_sensor_{nullptr};
  text_sensor::TextSensor *heater_mode_text_sensor_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *connected_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *limit_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *timeout_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *day_curve_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *max_temperature_enabled_binary_sensor_{nullptr};
#endif
};

}  // namespace esphome::ohmpilot
