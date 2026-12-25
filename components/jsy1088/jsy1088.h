#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/components/modbus_controller/modbus_controller.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif

#include <cstdint>
#include <span>

namespace esphome::jsy1088 {

using modbus_controller::ModbusController;
using modbus_controller::SensorItem;
using modbus_controller::WriterEntity;

static constexpr uint8_t CHANNEL_COUNT = 2;

// System registers (model, versions, address / baud rate)
static constexpr uint16_t REG_INFO_FIRST = 0x0000;
static constexpr uint8_t INFO_COUNT = 5;
static constexpr uint16_t REG_COMM = 0x0004;
// Settings
static constexpr uint16_t REG_SETTINGS_FIRST = 0x0021;
static constexpr uint8_t SETTINGS_COUNT = 20;  // 0x0021-0x0034
static constexpr uint16_t REG_BUZZER = 0x0022;
static constexpr uint16_t REG_RELAY_CONTROL[CHANNEL_COUNT] = {0x002B, 0x0034};
// Measurements
static constexpr uint16_t REG_DATA_FIRST = 0x0040;
static constexpr uint8_t CHANNEL_STRIDE = 12;
static constexpr uint8_t DATA_COUNT = CHANNEL_STRIDE * CHANNEL_COUNT;  // 0x0040-0x0057
static constexpr uint16_t REG_ENERGY[CHANNEL_COUNT] = {0x0045, 0x0051};

static constexpr uint16_t MODEL_ID = 0x1088;
// Values of the relay control register
static constexpr uint16_t RELAY_FORCE_ON = 0xFF00;
static constexpr uint16_t RELAY_FORCE_OFF = 0xF000;

/// Measurements of one channel, in the order of the sensor keys
enum class SensorType : uint8_t { VOLTAGE, CURRENT, POWER, ENERGY, POWER_FACTOR, FREQUENCY, TEMPERATURE, COUNT };
enum class TextType : uint8_t { MODEL, HARDWARE_VERSION, SOFTWARE_VERSION, PROTOCOL_VERSION, COUNT };
enum class AlarmType : uint8_t { VOLTAGE, CURRENT, TEMPERATURE, COUNT };
enum class CommSelect : uint8_t { BAUD_RATE, DATA_FORMAT, COUNT };

static constexpr size_t SENSOR_TYPES = static_cast<size_t>(SensorType::COUNT);
static constexpr size_t TEXT_TYPES = static_cast<size_t>(TextType::COUNT);
static constexpr size_t ALARM_TYPES = static_cast<size_t>(AlarmType::COUNT);
static constexpr size_t COMM_SELECTS = static_cast<size_t>(CommSelect::COUNT);

class Jsy1088Hub;

/// A block of consecutive holding registers, polled by a `modbus_controller`
class BlockReader : public SensorItem {
 public:
  using Handler = void (Jsy1088Hub::*)(const uint16_t *regs);
  void configure(Jsy1088Hub *hub, Handler handler, uint16_t first, uint8_t count) {
    this->hub_ = hub;
    this->handler_ = handler;
    this->count_ = count;
    this->register_type = modbus::EntityType::HOLDING;
    this->sensor_value_type = modbus::helpers::SensorValueType::RAW;
    this->bitmask = 0xFFFFFFFF;
    this->set_address(first);
    this->set_offset_from_start_address(0);
    this->set_register_size(count * 2);
  }
  void parse_and_publish(std::span<const uint8_t> data) override;

 protected:
  Jsy1088Hub *hub_{nullptr};
  Handler handler_{nullptr};
  uint8_t count_{0};
};

/// Write access. The meter only documents function 0x10, also for a single register.
class Jsy1088Writer : public WriterEntity {
 public:
  void init(ModbusController *controller) { this->set_controller_(controller); }
};

#ifdef USE_NUMBER
class Jsy1088Number : public number::Number, public Parented<Jsy1088Hub> {
 public:
  void set_register(uint16_t reg) { this->reg_ = reg; }
  void set_scale(float scale) { this->scale_ = scale; }
  void set_signed(bool is_signed) { this->signed_ = is_signed; }
  uint16_t reg() const { return this->reg_; }
  void publish_raw(uint16_t raw) {
    this->publish_state((this->signed_ ? static_cast<float>(static_cast<int16_t>(raw)) : static_cast<float>(raw)) *
                        this->scale_);
  }

 protected:
  void control(float value) override;

  uint16_t reg_{0};
  float scale_{1.0f};
  bool signed_{false};
};
#endif

#ifdef USE_SELECT
class Jsy1088Select : public select::Select, public Parented<Jsy1088Hub> {
 public:
  void set_type(CommSelect type) { this->type_ = type; }

 protected:
  void control(size_t index) override;

  CommSelect type_{CommSelect::BAUD_RATE};
};
#endif

class Jsy1088Hub : public Component {
 public:
  void setup() override;
  void dump_config() override;
  /// Runs before the controllers' setup(), which builds their read ranges from the registered items
  float get_setup_priority() const override { return setup_priority::DATA + 1.0f; }

  void set_controller(ModbusController *controller) { this->controller_ = controller; }
  void set_slow_controller(ModbusController *controller) { this->slow_controller_ = controller; }
  void require_settings() { this->need_settings_ = true; }

#ifdef USE_SENSOR
  void set_sensor(uint8_t channel, SensorType type, sensor::Sensor *s) {
    this->sensors_[channel][static_cast<size_t>(type)] = s;
  }
#endif
#ifdef USE_TEXT_SENSOR
  void set_text_sensor(TextType type, text_sensor::TextSensor *s) { this->texts_[static_cast<size_t>(type)] = s; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_alarm(uint8_t channel, AlarmType type, binary_sensor::BinarySensor *s) {
    this->alarms_[channel][static_cast<size_t>(type)] = s;
  }
  void set_status(binary_sensor::BinarySensor *s) { this->status_ = s; }
#endif
#ifdef USE_NUMBER
  void set_number(Jsy1088Number *n) { this->numbers_[n->reg() - REG_SETTINGS_FIRST] = n; }
  void set_address_number(number::Number *n) { this->address_number_ = n; }
#endif
#ifdef USE_SELECT
  void set_select(CommSelect type, select::Select *s) { this->selects_[static_cast<size_t>(type)] = s; }
#endif
#ifdef USE_SWITCH
  void set_relay_switch(uint8_t channel, switch_::Switch *s) { this->relays_[channel] = s; }
  void set_trip_switch(uint8_t channel, AlarmType type, switch_::Switch *s) {
    this->trips_[channel][static_cast<size_t>(type)] = s;
  }
  void set_buzzer_switch(switch_::Switch *s) { this->buzzer_ = s; }
#endif

  // ---- Commands
  bool write_setting(uint16_t reg, uint16_t value);
  bool set_relay(uint8_t channel, bool state);
  /// Alarm(s) that open the protection of a channel. Writing the mask leaves the forced on / off mode.
  bool set_trip(uint8_t channel, AlarmType type, bool state);
  void reset_energy(uint8_t channel);
  bool set_address(uint8_t address);
  bool set_comm_select(CommSelect type, size_t index);
  void refresh();

 protected:
  friend class BlockReader;
  void on_info_(const uint16_t *regs);
  void on_settings_(const uint16_t *regs);
  void on_data_(const uint16_t *regs);
  bool write_(uint16_t reg, std::span<const uint16_t> values, ModbusController *read_back);
  bool write_comm_(uint16_t value);
  void set_connected_(bool connected);

  ModbusController *controller_{nullptr};
  ModbusController *slow_controller_{nullptr};
  BlockReader info_reader_;
  BlockReader settings_reader_;
  BlockReader data_reader_;
  Jsy1088Writer writer_;

  bool need_settings_{false};
  bool connected_{false};
  bool connected_known_{false};
  bool model_checked_{false};
  uint16_t comm_{0};
  bool comm_known_{false};
  uint8_t trip_mask_[CHANNEL_COUNT]{0, 0};

#ifdef USE_SENSOR
  sensor::Sensor *sensors_[CHANNEL_COUNT][SENSOR_TYPES]{};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *texts_[TEXT_TYPES]{};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *alarms_[CHANNEL_COUNT][ALARM_TYPES]{};
  binary_sensor::BinarySensor *status_{nullptr};
#endif
#ifdef USE_NUMBER
  Jsy1088Number *numbers_[SETTINGS_COUNT]{};
  number::Number *address_number_{nullptr};
#endif
#ifdef USE_SELECT
  select::Select *selects_[COMM_SELECTS]{};
#endif
#ifdef USE_SWITCH
  switch_::Switch *relays_[CHANNEL_COUNT]{};
  switch_::Switch *trips_[CHANNEL_COUNT][ALARM_TYPES]{};
  switch_::Switch *buzzer_{nullptr};
#endif
};

}  // namespace esphome::jsy1088
