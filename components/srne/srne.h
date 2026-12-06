#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/components/modbus_controller/modbus_controller.h"

#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace esphome::srne {

using modbus::EntityType;
using modbus::helpers::SensorValueType;
using modbus_controller::ModbusController;
using modbus_controller::RangeReuse;
using modbus_controller::SensorItem;
using modbus_controller::WriterEntity;

enum class SrneValueType : uint8_t {
  U_WORD = 0,   // unsigned 16 bit (optionally masked)
  S_WORD = 1,   // signed 16 bit
  U_DWORD = 2,  // unsigned 32 bit, high word first
};

static constexpr uint16_t REG_BATTERY_SOC = 0x0100;       // read by the hub to know that the controller answers
static constexpr uint16_t REG_LOAD_SWITCH = 0x010A;       // load on / off command (bit 0)
static constexpr uint16_t REG_BATTERY_SETTING = 0xE003;   // high byte: system voltage, low byte: recognized voltage
static constexpr uint16_t REG_VOLTAGE_FIRST = 0xE005;     // first of the ten battery voltage parameters
static constexpr uint16_t REG_VOLTAGE_LAST = 0xE00E;      // last of the ten battery voltage parameters
static constexpr uint16_t REG_LOAD_MODE = 0xE01D;         // load working mode
static constexpr uint16_t LOAD_MODE_MANUAL = 15;
static constexpr size_t VOLTAGE_PARAM_COUNT = REG_VOLTAGE_LAST - REG_VOLTAGE_FIRST + 1;
// Largest number of registers of one item (the PV / battery ratio reads 0x0101-0x0109)
static constexpr size_t MAX_ITEM_REGISTERS = 10;

class SrneHub;

/** An entity bound to one or several holding registers, polled by a `modbus_controller`.
 *
 *  The controller resolves where the item sits in the read range it builds (`offset`, a byte offset into the
 *  response). `parse_and_publish()` extracts the item's registers and hands them to `on_registers()`.
 */
class SrneItem : public SensorItem {
 public:
  void configure(uint16_t reg, uint8_t count, SrneValueType vtype, uint16_t mask = 0xFFFF, uint16_t sign_mask = 0) {
    this->reg_ = reg;
    this->count_ = count;
    this->vtype_ = vtype;
    this->mask_ = mask == 0 ? 0xFFFF : mask;
    this->sign_mask_ = sign_mask;
    this->register_type = EntityType::HOLDING;
    this->set_address(reg);
    this->set_offset_from_start_address(0);
    // The registers are decoded here (masks, sign + magnitude, high word first): the controller only slices them
    this->sensor_value_type = SensorValueType::RAW;
    this->bitmask = 0xFFFFFFFF;
    this->set_register_size(static_cast<uint8_t>(count * 2u));
  }
  /// Join the read range of the previous item even across unused registers (see BRIDGE_REGISTERS in registers.py)
  void set_bridge(bool bridge) { this->reuse_previous_range = bridge ? RangeReuse::ALWAYS : RangeReuse::AUTO; }
  uint16_t reg() const { return this->reg_; }
  uint8_t register_count() const { return this->count_; }

  void parse_and_publish(std::span<const uint8_t> data) override;

  /// regs[0] is the register `reg()`, there are `register_count()` registers
  virtual void on_registers(const uint16_t *regs) {}
  /// The battery coefficient (system voltage / 12 V) has changed
  virtual void on_coefficient(uint8_t coefficient) {}
  /// The controller answers (true) or does not (false) on the Modbus bus
  virtual void on_status(bool online) {}

 protected:
  /// Value of the register(s) after mask, shift and sign handling
  int64_t decode_(const uint16_t *regs) const;

  uint16_t reg_{0};
  uint8_t count_{1};
  SrneValueType vtype_{SrneValueType::U_WORD};
  uint16_t mask_{0xFFFF};
  uint16_t sign_mask_{0};
};

/// Reads registers on behalf of the hub (battery coefficient, voltage parameters, load mode, heartbeat), so that the
/// matching entities do not have to be declared in the YAML.
class SrneReader : public SrneItem {
 public:
  void set_callback(std::function<void(const uint16_t *)> &&callback) { this->callback_ = std::move(callback); }
  void on_registers(const uint16_t *regs) override {
    if (this->callback_)
      this->callback_(regs);
  }

 protected:
  std::function<void(const uint16_t *)> callback_{};
};

/// Write access through the ESPHome Modbus controller
class SrneWriter : public WriterEntity {
 public:
  void init(ModbusController *controller) { this->set_controller_(controller); }
  using WriterEntity::write_multiple_registers;
  using WriterEntity::write_single_register;
};

/** One-shot read of 0xE003 at boot, outside the polling of the controllers: the battery coefficient is known (and the
 *  limits of the voltage numbers are right) before Home Assistant lists the entities, without waiting for the first
 *  poll of the slow controller. */
class SrneBootReader : public modbus::ModbusClientDevice {
 public:
  void set_callback(std::function<void(uint16_t)> &&callback) { this->callback_ = std::move(callback); }
  bool start(ModbusController *controller);
  void on_read_holding_registers(uint16_t start_address, std::span<const uint16_t> registers,
                                 modbus::ResponseStatus status) override;
  bool on_no_response(std::span<const uint8_t> request_pdu) override;

 protected:
  std::function<void(uint16_t)> callback_{};
  uint8_t retries_{0};
};

/** SRNE MPPT solar charge controller (ML24xx / ML48xx family).
 *
 *  Sits on top of the ESPHome `modbus` bus and two `modbus_controller`s declared in the YAML: a fast one for the main
 *  measurements and a slow one (optional) for the registers that hardly change (system information, battery
 *  parameters, statistics of the day, history). The controllers build the read ranges, send them and handle the
 *  retries and the offline detection; the entities register themselves with add_item().
 */
class SrneHub : public Component {
 public:
  void setup() override;
  void dump_config() override;
  /// Runs before the controllers' setup(), which builds their read ranges from the items registered so far
  float get_setup_priority() const override { return setup_priority::DATA + 1.0f; }

  // ---- Configuration (called by the generated code)
  void set_controller(ModbusController *controller) { this->controller_ = controller; }
  void set_slow_controller(ModbusController *controller) { this->slow_controller_ = controller; }

  /// Register an entity with the controller that polls it (`slow`: the slower one, when there is one)
  void add_item(SrneItem *item, bool slow);
  /// Entity notified of the connectivity and of the battery coefficient, without a register of its own
  void add_listener(SrneItem *item) { this->listeners_.push_back(item); }

  /// What the hub has to read for the entities that were configured (decided at code generation time)
  void require_coefficient() { this->need_coefficient_ = true; }
  void require_voltage_params() {
    this->need_coefficient_ = true;
    this->need_voltage_params_ = true;
  }
  void require_load_mode() { this->need_load_mode_ = true; }
  void require_heartbeat() { this->need_heartbeat_ = true; }

  /// Poll every register now (both controllers)
  void refresh();
  /// Write one holding register (function 0x06). It is read back shortly after.
  bool write_register(uint16_t reg, uint16_t value);
  /// Write one of the ten battery voltage parameters 0xE005..0xE00E: the controller checks the order of the ten
  /// values, so they are always written together in one frame, the nine others being the ones read last.
  bool write_battery_voltage(uint16_t reg, float value);
  /// Load on: put the load in manual mode, then switch it on (the previous mode is memorised)
  void load_dc_on();
  /// Load off: switch it off, then restore the memorised mode
  void load_dc_off();

  /// System voltage / 12 V of the battery (1 until 0xE003 has been read)
  uint8_t battery_coefficient() const { return this->coefficient_; }
  /// Low byte of 0xE003 (recognized voltage), false until the register has been read
  bool battery_recognized_voltage(uint8_t &value) const;

 protected:
  void on_battery_setting_(const uint16_t *regs, bool resync = true);
  /// Ask the connected API clients to reconnect, so that Home Assistant lists the entities again and picks up the new
  /// min / max / step of the voltage numbers. Debounced and rate limited; does nothing without API client.
  void request_api_resync_();
  void do_api_resync_();
  void set_connected_(bool connected);
  void schedule_read_back_(uint16_t reg);
  ModbusController *controller_for_(uint16_t reg) const;

  ModbusController *controller_{nullptr};
  ModbusController *slow_controller_{nullptr};

  std::vector<SrneItem *> listeners_;

  bool need_coefficient_{false};
  bool need_voltage_params_{false};
  bool need_load_mode_{false};
  bool need_heartbeat_{false};

  SrneReader heartbeat_reader_;      // battery SOC: its first reply tells that the controller answers
  SrneReader setting_reader_;        // 0xE003
  SrneReader voltage_reader_;        // 0xE005..0xE00E
  SrneReader load_mode_reader_;      // 0xE01D
  SrneBootReader boot_reader_;       // 0xE003, read once at boot
  SrneWriter writer_;
  SrneWriter batch_writer_;

  uint8_t coefficient_{1};
  bool coefficient_known_{false};
  uint16_t battery_setting_{0};
  bool battery_setting_known_{false};

  std::array<uint16_t, VOLTAGE_PARAM_COUNT> voltage_regs_{};
  bool voltage_regs_known_{false};

  uint16_t load_mode_{0};
  bool load_mode_known_{false};
  uint16_t previous_load_mode_{0};
  bool previous_load_mode_stored_{false};

  bool connected_{false};
  bool connected_known_{false};

  uint32_t last_resync_ms_{0};
  bool has_resynced_{false};
};

}  // namespace esphome::srne
