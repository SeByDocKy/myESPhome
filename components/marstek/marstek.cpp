#include "marstek.h"

namespace esphome::marstek {

static const char *const TAG = "marstek";

void MarstekHub::setup() {
  if (this->controller_ == nullptr) {
    ESP_LOGE(TAG, "No modbus_controller: nothing to talk to the battery with");
    this->mark_failed();
    return;
  }
  if (this->slow_controller_ == nullptr)
    this->slow_controller_ = this->controller_;

  this->rs485_writer_.init(this->controller_);
  this->writer_.init(this->controller_);

  // The hub adds its own reader here, before the controllers build their read ranges from the registered items
  // (this hub's setup priority is higher than theirs). Everything else registered at code generation time.
  // The controller only reports the offline -> online transitions, not its very first reply: when the connection
  // sensor is used, the first reply of the battery SOC register tells that the battery answers.
#ifdef USE_BINARY_SENSOR
  if (this->connection_sensor_ != nullptr) {
    this->heartbeat_reader_.configure(REG_BATTERY_SOC, 1, SensorValueType::U_WORD, EntityType::HOLDING);
    this->heartbeat_reader_.set_callback([this]() { this->set_connected_(true); });
    this->add_item(&this->heartbeat_reader_, false);
  }
#endif

  this->controller_->add_on_online_callback([this](int, int) { this->set_connected_(true); });
  this->controller_->add_on_offline_callback([this](int, int) { this->set_connected_(false); });
  this->set_connected_(false);
}

void MarstekHub::add_item(SensorItem *item, bool slow) {
  ModbusController *controller = slow && this->slow_controller_ != nullptr ? this->slow_controller_ : this->controller_;
  if (controller != nullptr)
    controller->add_sensor_item(item);
}

void MarstekHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Marstek:\n"
                "  Model: %s\n"
                "  Auto RS485 control mode: %s\n"
                "  Slow controller: %s",
                this->model_, YESNO(this->auto_rs485_control_),
                YESNO(this->slow_controller_ != nullptr && this->slow_controller_ != this->controller_));
}

void MarstekHub::set_connected_(bool connected) {
  if (this->connected_known_ && this->connected_ == connected)
    return;
  this->connected_known_ = true;
  this->connected_ = connected;
  if (connected) {
    ESP_LOGI(TAG, "Battery answers (%s)", this->model_);
  }
#ifdef USE_BINARY_SENSOR
  if (this->connection_sensor_ != nullptr)
    this->connection_sensor_->publish_state(connected);
#endif
}

void MarstekHub::write_register(uint16_t reg, uint16_t value) {
  if (this->auto_rs485_control_ && reg > REG_RS485_CONTROL_MODE && reg <= REG_CONTROLLED_LAST &&
      !this->rs485_enabled_) {
    ESP_LOGD(TAG, "Enabling RS485 control mode before writing register %u", reg);
    if (this->rs485_writer_.write_single_register(REG_RS485_CONTROL_MODE, RS485_CONTROL_ENABLE))
      this->rs485_enabled_ = true;
    else
      ESP_LOGW(TAG, "Write of the RS485 control mode refused by the Modbus bus (queue full?)");
  }
  if (reg == REG_RS485_CONTROL_MODE)
    this->rs485_enabled_ = (value == RS485_CONTROL_ENABLE);

  ESP_LOGD(TAG, "Write register %u = %u (0x%04X)", reg, value, value);
  if (!this->writer_.write_single_register(reg, value))
    ESP_LOGW(TAG, "Write of register %u refused by the Modbus bus (queue full?)", reg);
}

}  // namespace esphome::marstek
