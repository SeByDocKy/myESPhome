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

#ifdef USE_SENSOR
  // Grid power given by a sensor of this ESP32: it is the input of the battery regulation, so every new value is
  // written at once (the sensor's own rate is the pace). While a previous write is still waiting in the bus queue,
  // only the latest value is kept and sent as soon as that frame has left, so the queue never grows.
  if (this->power_grid_sensor_ != nullptr) {
    this->power_grid_sensor_->add_on_state_callback([this](float value) { this->on_power_grid_(value); });
    this->controller_->add_on_command_sent_callback([this](int function_code, int address) {
      if (function_code == 0x10 && address == REG_METER_POWER && this->power_grid_in_flight_) {
        this->power_grid_in_flight_ = false;
        if (this->power_grid_dirty_)
          this->flush_power_grid_();
      }
    });
  }
#endif
}

#ifdef USE_SENSOR
void IndevoltModbusHub::on_power_grid_(float value) {
  if (std::isnan(value))
    return;
  this->power_grid_latest_ = value;
  this->power_grid_dirty_ = true;
  if (!this->power_grid_in_flight_)
    this->flush_power_grid_();
}

void IndevoltModbusHub::flush_power_grid_() {
  if (!this->connected_)
    return;  // nothing to write to: the next value after the battery answers again is sent
  this->power_grid_dirty_ = false;
  if (this->power_grid_enable_meter_ && !this->meter_enabled_) {
    this->write_register(REG_METER_STATE, 1);
    this->meter_enabled_ = true;
  }
  double watts = static_cast<double>(this->power_grid_latest_);
  if (this->power_grid_invert_)
    watts = -watts;
  const double clamped = std::min(std::max(std::round(watts), -2147483648.0), 2147483647.0);
  const uint32_t raw = static_cast<uint32_t>(static_cast<int32_t>(clamped));
  const uint16_t words[2] = {static_cast<uint16_t>(raw >> 16), static_cast<uint16_t>(raw & 0xFFFF)};
  this->power_grid_in_flight_ = true;
  this->write_registers(REG_METER_POWER, std::span<const uint16_t>(words, 2));
  // Safety: if the frame never leaves (bus refused it, retries...), do not block the next values for ever
  this->set_timeout("power_grid_unlock", 5000, [this]() {
    if (this->power_grid_in_flight_) {
      this->power_grid_in_flight_ = false;
      if (this->power_grid_dirty_)
        this->flush_power_grid_();
    }
  });
}
#endif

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
#ifdef USE_SENSOR
  if (this->power_grid_sensor_ != nullptr)
    ESP_LOGCONFIG(TAG,
                  "  Grid power sensor: '%s' -> register %u at every new value (invert: %s, meter state written: %s)",
                  this->power_grid_sensor_->get_name().c_str(), REG_METER_POWER, YESNO(this->power_grid_invert_),
                  YESNO(this->power_grid_enable_meter_));
#endif
}

void IndevoltModbusHub::set_connected_(bool connected) {
  if (this->connected_known_ && this->connected_ == connected)
    return;
  this->connected_known_ = true;
  this->connected_ = connected;
#ifdef USE_SENSOR
  if (!connected) {
    this->meter_enabled_ = false;
    this->power_grid_in_flight_ = false;
  }
#endif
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
