#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/components/modbus_controller/modbus_controller.h"

#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace esphome::indevolt_modbus {

using modbus::EntityType;
using modbus::helpers::SensorValueType;
using modbus_controller::ModbusController;
using modbus_controller::RangeReuse;
using modbus_controller::SensorItem;
using modbus_controller::WriterEntity;

// BatteryState: exists on every firmware, read by the hub to know that the battery answers (connection sensor)
static constexpr uint16_t REG_HEARTBEAT = 6563;
// Grid meter registers (read / write): MeterState (0 = disconnected, 1 = connected) and MeterPu (signed 32-bit, W)
static constexpr uint16_t REG_METER_STATE = 1246;
static constexpr uint16_t REG_METER_POWER = 1247;
// Real-time control, driven by the `output` platform
static constexpr uint16_t REG_SYSTEM_MODE = 1144;
static constexpr uint16_t REG_REALTIME_ORDER = 1150;
static constexpr uint16_t REG_REALTIME_POWER = 1151;
static constexpr uint16_t REG_REALTIME_END_SOC = 1152;
static constexpr uint16_t SYSTEM_MODE_REALTIME = 4;

class IndevoltModbusHub;

/** Base of every entity that reads a holding register (the IndevoltModbus registers are all read with FC03).
 *
 *  The controller resolves where the item sits in the read range it builds (`offset`, a byte offset into the
 *  response); the register the entity was declared with is kept apart in `reg_` (it is the one used for writes).
 *  `parse_and_publish()` is called with the whole range payload; the entity reads its value at `offset`.
 */
class IndevoltModbusRegisterItem : public SensorItem {
 public:
  void configure(uint16_t reg, uint8_t count, SensorValueType vtype, EntityType rtype) {
    this->reg_ = reg;
    this->register_type = rtype;
    this->set_address(reg);
    this->set_offset_from_start_address(0);
    this->sensor_value_type = vtype;
    this->bitmask = 0xFFFFFFFF;
    // A string or a bit field (RAW) spans `count` registers
    if (vtype == SensorValueType::RAW)
      this->set_register_size(static_cast<uint8_t>(count * 2u));
    this->count_ = count;
  }
  uint16_t reg() const { return this->reg_; }

  /// Write protection: the values read back are ignored for `ms` after a write, so that the entity does not jump
  /// back to its old value while the battery is still applying the command.
  void hold_for(uint32_t ms) {
    this->hold_until_ = millis() + ms;
    this->hold_active_ = true;
  }

 protected:
  /// True while the values read are to be ignored (see hold_for())
  bool held_() {
    if (!this->hold_active_)
      return false;
    if (static_cast<int32_t>(millis() - this->hold_until_) >= 0) {
      this->hold_active_ = false;
      return false;
    }
    return true;
  }
  /// True when the payload holds all the registers of this item
  bool has_data_(std::span<const uint8_t> data) const {
    return data.size() >= static_cast<size_t>(this->offset) + static_cast<size_t>(this->count_) * 2u;
  }
  /// Numeric value (16/32 bit, signed or not, high register first, according to `sensor_value_type`)
  int64_t raw_(std::span<const uint8_t> data) const {
    return modbus::helpers::payload_to_number(data, this->sensor_value_type, this->offset, this->bitmask).value_or(0);
  }
  /// Register `index` of this item (host order)
  uint16_t word_(std::span<const uint8_t> data, size_t index) const {
    const size_t pos = static_cast<size_t>(this->offset) + index * 2u;
    return static_cast<uint16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
  }

  uint16_t reg_{0};
  uint8_t count_{1};
  uint32_t hold_until_{0};
  bool hold_active_{false};
};

/** Reads a register on behalf of a calculated entity (efficiency, stored energy, firmware version...) or of the
 *  hub, so that those do not require the source sensors to be declared in the YAML. Neighbouring registers are
 *  still merged into the same read range as the declared entities. */
class IndevoltModbusDepReader : public IndevoltModbusRegisterItem {
 public:
  void set_scale(float scale) { this->scale_ = scale; }
  void set_callback(std::function<void()> &&callback) { this->callback_ = std::move(callback); }
  bool valid() const { return this->valid_; }
  float value() const { return this->value_; }
  void parse_and_publish(std::span<const uint8_t> data) override {
    if (!this->has_data_(data))
      return;
    this->value_ = static_cast<float>(static_cast<double>(this->raw_(data)) * static_cast<double>(this->scale_));
    this->valid_ = true;
    if (this->callback_)
      this->callback_();
  }

 protected:
  float scale_{1.0f};
  float value_{0.0f};
  bool valid_{false};
  std::function<void()> callback_{};
};

/// Write access to the battery through the ESPHome Modbus controller
class IndevoltModbusWriter : public WriterEntity {
 public:
  void init(ModbusController *controller) { this->set_controller_(controller); }
  using WriterEntity::write_multiple_registers;
  using WriterEntity::write_single_register;
};

/** Indevolt battery (SolidFlex / PowerFlex 2000, 3000, SolidFlex 1200), Modbus TCP.
 *
 *  Sits on top of the ESPHome `modbus` bus and `modbus_controller` (declared in the YAML): `tcp_uart` +
 *  `modbus_tcp_uart` to the Modbus TCP server of the battery (port 8899, slave address 1 by default; it has to be
 *  enabled in the INDEVOLT app). The controller builds the read ranges, sends them and handles the retries and the
 *  offline detection. The entities (sensor, number, ...) register themselves with add_item(); their registers,
 *  types and scales come from the register table (registers.py). The slow entities (energy totals, versions,
 *  settings...) go to a second controller with a slower `update_interval` when one is given
 *  (`slow_modbus_controller_id`).
 */
class IndevoltModbusHub : public Component {
 public:
  void setup() override;
  void dump_config() override;
  /// Runs before the controllers' setup(), which builds their read ranges from the items registered so far
  float get_setup_priority() const override { return setup_priority::DATA + 1.0f; }

  // ---- Configuration (called by the generated code)
  void set_controller(ModbusController *controller) { this->controller_ = controller; }
  void set_slow_controller(ModbusController *controller) { this->slow_controller_ = controller; }

  /// Register an entity with the controller that polls it (`slow`: the slower one, when there is one)
  void add_item(SensorItem *item, bool slow);

#ifdef USE_BINARY_SENSOR
  void set_connection_sensor(binary_sensor::BinarySensor *sensor) { this->connection_sensor_ = sensor; }
#endif

#ifdef USE_SENSOR
  /// Grid power measured by another component of this ESP32 (W, positive = import): written to the meter register
  void set_power_grid_sensor(sensor::Sensor *sensor) { this->power_grid_sensor_ = sensor; }
  void set_power_grid_invert(bool invert) { this->power_grid_invert_ = invert; }
  void set_power_grid_enable_meter(bool enable) { this->power_grid_enable_meter_ = enable; }
#endif

  // ---- Power control (`output` platform)
  void set_auto_realtime_control(bool enable) { this->auto_realtime_control_ = enable; }
  void set_max_charge_power(uint16_t watts) { this->max_charge_power_ = watts; }
  void set_max_discharge_power(uint16_t watts) { this->max_discharge_power_ = watts; }
  void set_charge_end_soc(uint16_t soc) { this->charge_end_soc_ = soc; }
  void set_discharge_end_soc(uint16_t soc) { this->discharge_end_soc_ = soc; }
  void enable_power_control() { this->power_control_ = true; }
  /// `fraction` (0..1) of the maximum charge or discharge power. Applied in loop(), one register at a time.
  void set_power_fraction(bool charging, float fraction);
  void loop() override;

  /// Queue a "write single register" (FC 0x06)
  void write_register(uint16_t reg, uint16_t value);
  /// Queue a "write multiple registers" (FC 0x10), used for the 32-bit values
  void write_registers(uint16_t reg, std::span<const uint16_t> values);

 protected:
  void set_connected_(bool connected);
  /// Write the next register that differs from what the battery was last told
  void apply_power_();
  /// Forget what the battery was told: everything is written again
  void resend_power_();
  /// Send a register of the power control and wait for its frame to leave before the next one
  void send_power_register_(uint16_t reg, uint16_t value);
#ifdef USE_SENSOR
  void on_power_grid_(float value);
  void flush_power_grid_();
#endif

  ModbusController *controller_{nullptr};
  ModbusController *slow_controller_{nullptr};

  IndevoltModbusDepReader heartbeat_reader_;  // BatteryState: its first reply tells that the battery answers
  IndevoltModbusWriter writer_;

  bool power_control_{false};
  bool auto_realtime_control_{false};
  bool power_dirty_{false};
  bool power_ignored_warned_{false};
  uint16_t max_charge_power_{800};
  uint16_t max_discharge_power_{800};
  uint16_t charge_end_soc_{100};
  uint16_t discharge_end_soc_{10};
  float charge_fraction_{0.0f};
  float discharge_fraction_{0.0f};
  // Last values written (or read, for the system mode); -1: unknown
  int32_t system_mode_{-1};
  int32_t sent_order_{-1};
  int32_t sent_power_{-1};
  int32_t sent_end_soc_{-1};
  int32_t power_in_flight_{-1};  // register whose frame has not left yet
  uint32_t mode_write_time_{0};
  bool mode_written_{false};
  IndevoltModbusDepReader mode_reader_;

  bool connected_{false};
  bool connected_known_{false};
#ifdef USE_SENSOR
  sensor::Sensor *power_grid_sensor_{nullptr};
  bool power_grid_invert_{false};
  bool power_grid_enable_meter_{true};
  bool meter_enabled_{false};   // MeterState written since the battery last answered
  float power_grid_latest_{0.0f};
  bool power_grid_dirty_{false};      // a value received and not written yet
  bool power_grid_in_flight_{false};  // a write is queued and its frame has not reached the wire yet
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *connection_sensor_{nullptr};
#endif
};

}  // namespace esphome::indevolt_modbus
