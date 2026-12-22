#include "indevolt_modbus.h"

namespace esphome::indevolt_modbus {

static const char *const TAG = "indevolt_modbus";

void IndevoltModbusHub::setup() {
  if (this->controller_ == nullptr) {
    ESP_LOGE(TAG, "No modbus_controller: nothing to talk to the battery with");
    this->mark_failed();
    return;
  }
  if (this->slow_controller_ == nullptr)
    this->slow_controller_ = this->controller_;

  this->writer_.init(this->controller_);

  // The hub adds its own reader here, before the controllers build their read ranges from the registered items
  // (this hub's setup priority is higher than theirs). Everything else registered at code generation time.
  // The controller only reports the offline -> online transitions, not its very first reply: when the connection
  // sensor is used, the first reply of the BatteryState register tells that the battery answers.
#ifdef USE_BINARY_SENSOR
  if (this->connection_sensor_ != nullptr) {
    this->heartbeat_reader_.configure(REG_HEARTBEAT, 1, SensorValueType::U_WORD, EntityType::HOLDING);
    this->heartbeat_reader_.set_callback([this]() { this->set_connected_(true); });
    this->add_item(&this->heartbeat_reader_, false);
  }
#endif

  this->controller_->add_on_online_callback([this](int, int) { this->set_connected_(true); });
  this->controller_->add_on_offline_callback([this](int, int) { this->set_connected_(false); });
  this->set_connected_(false);
}

void IndevoltModbusHub::add_item(SensorItem *item, bool slow) {
  ModbusController *controller = slow && this->slow_controller_ != nullptr ? this->slow_controller_ : this->controller_;
  if (controller != nullptr)
    controller->add_sensor_item(item);
}

void IndevoltModbusHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Indevolt Modbus:\n"
                "  Slow controller: %s",
                YESNO(this->slow_controller_ != nullptr && this->slow_controller_ != this->controller_));
}

void IndevoltModbusHub::set_connected_(bool connected) {
  if (this->connected_known_ && this->connected_ == connected)
    return;
  this->connected_known_ = true;
  this->connected_ = connected;
  if (connected) {
    ESP_LOGI(TAG, "Battery answers");
  }
#ifdef USE_BINARY_SENSOR
  if (this->connection_sensor_ != nullptr)
    this->connection_sensor_->publish_state(connected);
#endif
}

void IndevoltModbusHub::write_register(uint16_t reg, uint16_t value) {
  ESP_LOGD(TAG, "Write register %u = %u (0x%04X)", reg, value, value);
  if (!this->writer_.write_single_register(reg, value))
    ESP_LOGW(TAG, "Write of register %u refused by the Modbus bus (queue full?)", reg);
}

void IndevoltModbusHub::write_registers(uint16_t reg, std::span<const uint16_t> values) {
  ESP_LOGD(TAG, "Write %u registers from %u (first value %u)", static_cast<unsigned>(values.size()), reg,
           values.empty() ? 0u : static_cast<unsigned>(values[0]));
  if (!this->writer_.write_multiple_registers(reg, values))
    ESP_LOGW(TAG, "Write of registers %u.. refused by the Modbus bus (queue full?)", reg);
}

}  // namespace esphome::indevolt_modbus
