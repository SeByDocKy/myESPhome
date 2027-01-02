#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/components/modbus_controller/modbus_controller.h"

#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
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

namespace esphome::marstek {

using modbus::EntityType;
using modbus::helpers::SensorValueType;
using modbus_controller::ModbusController;
using modbus_controller::RangeReuse;
using modbus_controller::SensorItem;
using modbus_controller::WriterEntity;

// RS485 control mode: the battery only accepts the force / power / SOC commands (registers 42010..42999) once
// this register holds RS485_CONTROL_ENABLE (0x55AA); RS485_CONTROL_DISABLE (0x55BB) gives control back.
static constexpr uint16_t REG_RS485_CONTROL_MODE = 42000;
static constexpr uint16_t RS485_CONTROL_ENABLE = 21930;
static constexpr uint16_t RS485_CONTROL_DISABLE = 21947;
static constexpr uint16_t REG_CONTROLLED_LAST = 42999;
// Registers driven by the `output` platform
static constexpr uint16_t REG_FORCE_MODE = 42010;
static constexpr uint16_t REG_SET_CHARGE_POWER = 42020;
static constexpr uint16_t REG_SET_DISCHARGE_POWER = 42021;
// Battery SOC: exists on every model, read by the hub to know that the battery answers (connection sensor)
static constexpr uint16_t REG_BATTERY_SOC = 32104;

class MarstekHub;

/** Base of every entity that reads a holding register (the Marstek registers are all read with FC03).
 *
 *  The controller resolves where the item sits in the read range it builds (`offset`, a byte offset into the
 *  response); the register the entity was declared with is kept apart in `reg_` (it is the one used for writes).
 *  `parse_and_publish()` is called with the whole range payload; the entity reads its value at `offset`.
 */
class MarstekRegisterItem : public SensorItem {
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
class MarstekDepReader : public MarstekRegisterItem {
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

/// Write access to the battery through the ESPHome Modbus controller (one instance per kind of write, so that the
/// requests of one kind never share a queue slot with another).
class MarstekWriter : public WriterEntity {
 public:
  void init(ModbusController *controller) { this->set_controller_(controller); }
  using WriterEntity::write_multiple_registers;
  using WriterEntity::write_single_register;
};

/** Marstek Venus battery (A, D, E v1/v2, E v3), Modbus.
 *
 *  Sits on top of the ESPHome `modbus` bus and `modbus_controller` (declared in the YAML), whatever the transport
 *  under the bus: a UART wired to the RS485 port of the battery (Modbus RTU), or `tcp_uart` + `modbus_tcp_uart` to
 *  the RS485 / Ethernet gateway of the battery (Modbus TCP). The controller builds the read ranges, sends them and
 *  handles the retries and the offline detection. The entities (sensor, number, ...) register themselves with
 *  add_item(); their registers, types and scales come from the register table of the selected model (registers.py).
 *  The slow entities (energy totals, versions, schedules...) go to a second controller with a slower
 *  `update_interval` when one is given (`slow_modbus_controller_id`).
 *
 *  With `auto_rs485_control` the hub switches the RS485 control mode (register 42000) on before it writes a
 *  command register (42001..42999), as the battery ignores those commands otherwise.
 */
class MarstekHub : public Component {
 public:
  void setup() override;
  void dump_config() override;
  /// Runs before the controllers' setup(), which builds their read ranges from the items registered so far
  float get_setup_priority() const override { return setup_priority::DATA + 1.0f; }
  void loop() override;

  // ---- Configuration (called by the generated code)
  void set_controller(ModbusController *controller) { this->controller_ = controller; }
  void set_slow_controller(ModbusController *controller) { this->slow_controller_ = controller; }
  void set_model(const char *model) { this->model_ = model; }
  void set_auto_rs485_control(bool enable) { this->auto_rs485_control_ = enable; }
  /// Called by the rs485_control_mode switch when it reads the register back
  void set_rs485_enabled(bool enabled);
  void set_max_charge_power(uint16_t watts) { this->max_charge_power_ = watts; }
  void set_max_discharge_power(uint16_t watts) { this->max_discharge_power_ = watts; }
  void set_power_step(uint16_t watts) { this->power_step_ = watts; }

  // ---- Power control (`output` platform)
  void enable_power_control() { this->power_control_ = true; }
  /// `fraction` (0..1) of the maximum charge or discharge power. Applied in loop(), so that the two outputs
  /// written one after the other give a single request.
  void set_power_fraction(bool charging, float fraction);

  /// Register an entity with the controller that polls it (`slow`: the slower one, when there is one)
  void add_item(SensorItem *item, bool slow);

#ifdef USE_BINARY_SENSOR
  void set_connection_sensor(binary_sensor::BinarySensor *sensor) { this->connection_sensor_ = sensor; }
#endif

  /// Queue a "write single register" (FC 0x06). With `auto_rs485_control` the RS485 control mode is enabled first
  /// when a command register (42001..42999) is written and the mode is not known to be active.
  void write_register(uint16_t reg, uint16_t value);

 protected:
  void set_connected_(bool connected);
  /// Write the registers that differ from what the battery was last told
  void apply_power_();
  /// Forget what the battery was told: everything is written again
  void resend_power_();

  ModbusController *controller_{nullptr};
  ModbusController *slow_controller_{nullptr};
  const char *model_{""};
  bool auto_rs485_control_{false};
  bool rs485_enabled_{false};

  bool power_control_{false};
  bool power_dirty_{false};
  bool power_ignored_warned_{false};
  uint16_t max_charge_power_{0};
  uint16_t max_discharge_power_{0};
  uint16_t power_step_{1};
  float charge_fraction_{0.0f};
  float discharge_fraction_{0.0f};
  // Last values written; -1: unknown
  int32_t sent_force_mode_{-1};
  int32_t sent_charge_power_{-1};
  int32_t sent_discharge_power_{-1};
  uint32_t rs485_write_time_{0};
  bool rs485_written_{false};
  MarstekDepReader rs485_reader_;

  MarstekDepReader heartbeat_reader_;  // battery SOC: its first reply tells that the battery answers
  MarstekWriter rs485_writer_;
  MarstekWriter writer_;

  bool connected_{false};
  bool connected_known_{false};
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *connection_sensor_{nullptr};
#endif
};

}  // namespace esphome::marstek
