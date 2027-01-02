#include "indevolt_modbus.h"

namespace esphome::indevolt_modbus {

static const char *const TAG = "indevolt_modbus";

// Values of the real-time order register
static constexpr uint16_t ORDER_STANDBY = 0;
static constexpr uint16_t ORDER_CHARGE = 1;
static constexpr uint16_t ORDER_DISCHARGE = 2;
// The system mode read back is ignored for this long after it was written (it may be the old value)
static constexpr uint32_t MODE_READBACK_HOLD_MS = 10000;
// A power write whose frame never leaves does not block the next ones for ever
static constexpr uint32_t POWER_UNLOCK_MS = 10000;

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
  // The controller only reports the offline -> online transitions, not its very first reply: so the first reply
  // of the BatteryState register is used to tell that the battery answers.
  // The grid power sensor and the power outputs need to know that the battery answers too.
  bool heartbeat = this->power_control_;
#ifdef USE_BINARY_SENSOR
  heartbeat = heartbeat || this->connection_sensor_ != nullptr;
#endif
#ifdef USE_SENSOR
  heartbeat = heartbeat || this->power_grid_sensor_ != nullptr;
#endif
  if (heartbeat) {
    this->heartbeat_reader_.configure(REG_HEARTBEAT, 1, SensorValueType::U_WORD, EntityType::HOLDING);
    this->heartbeat_reader_.set_callback([this]() { this->set_connected_(true); });
    this->add_item(&this->heartbeat_reader_, false);
  }

  if (this->power_control_) {
    // The real-time commands only act in the "Real-time control" system mode: follow what the battery says
    this->mode_reader_.configure(REG_SYSTEM_MODE, 1, SensorValueType::U_WORD, EntityType::HOLDING);
    this->mode_reader_.set_callback([this]() {
      if (this->mode_written_ && millis() - this->mode_write_time_ < MODE_READBACK_HOLD_MS)
        return;
      const int32_t mode = static_cast<int32_t>(this->mode_reader_.value());
      if (mode == this->system_mode_)
        return;
      this->system_mode_ = mode;
      // Commands written in another mode may have been ignored
      this->resend_power_();
    });
    this->add_item(&this->mode_reader_, false);
    this->controller_->add_on_command_sent_callback([this](int function_code, int address) {
      if (function_code == 0x06 && address == this->power_in_flight_) {
        this->power_in_flight_ = -1;
        this->cancel_timeout("power_unlock");
        this->power_dirty_ = true;  // look for the next register to write
      }
    });
  }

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

void IndevoltModbusHub::set_power_fraction(bool charging, float fraction) {
  if (std::isnan(fraction))
    fraction = 0.0f;
  (charging ? this->charge_fraction_ : this->discharge_fraction_) = std::min(std::max(fraction, 0.0f), 1.0f);
  this->power_dirty_ = true;
}

void IndevoltModbusHub::resend_power_() {
  this->sent_order_ = -1;
  this->sent_power_ = -1;
  this->sent_end_soc_ = -1;
  // Only a running request is sent again: a stop must not change the system mode
  if (this->charge_fraction_ > 0.0f || this->discharge_fraction_ > 0.0f)
    this->power_dirty_ = true;
}

void IndevoltModbusHub::loop() {
  if (this->power_dirty_ && this->power_in_flight_ < 0)
    this->apply_power_();
}

void IndevoltModbusHub::send_power_register_(uint16_t reg, uint16_t value) {
  this->power_in_flight_ = reg;
  this->set_timeout("power_unlock", POWER_UNLOCK_MS, [this]() {
    ESP_LOGW(TAG, "Power command not sent, trying again");
    this->power_in_flight_ = -1;
    this->resend_power_();
  });
  this->write_register(reg, value);
}

void IndevoltModbusHub::apply_power_() {
  this->power_dirty_ = false;
  if (!this->connected_)
    return;  // sent again when the battery answers
  const float request = this->discharge_fraction_ * static_cast<float>(this->max_discharge_power_) -
                        this->charge_fraction_ * static_cast<float>(this->max_charge_power_);
  const int32_t watts = static_cast<int32_t>(std::round(std::fabs(request)));
  const uint16_t order = watts == 0 ? ORDER_STANDBY : (request < 0.0f ? ORDER_CHARGE : ORDER_DISCHARGE);

  // Nothing was ever commanded: do not touch the battery just to tell it to stand by
  if (order == ORDER_STANDBY && this->sent_order_ < 0)
    return;

  if (this->system_mode_ != SYSTEM_MODE_REALTIME) {
    if (order == ORDER_STANDBY)
      return;
    if (!this->auto_realtime_control_) {
      if (!this->power_ignored_warned_)
        ESP_LOGW(TAG, "Power request ignored: the system mode is not Real-time control");
      this->power_ignored_warned_ = true;
      return;
    }
    this->send_power_register_(REG_SYSTEM_MODE, SYSTEM_MODE_REALTIME);
    return;
  }
  this->power_ignored_warned_ = false;

  // One register per call, in the documented order: end SOC and power first, then the order
  if (order != ORDER_STANDBY) {
    const uint16_t end_soc = order == ORDER_CHARGE ? this->charge_end_soc_ : this->discharge_end_soc_;
    if (this->sent_end_soc_ != end_soc) {
      this->sent_end_soc_ = end_soc;
      this->send_power_register_(REG_REALTIME_END_SOC, end_soc);
      return;
    }
    if (this->sent_power_ != watts) {
      this->sent_power_ = watts;
      this->send_power_register_(REG_REALTIME_POWER, static_cast<uint16_t>(watts));
      return;
    }
  }
  if (this->sent_order_ != order) {
    this->sent_order_ = order;
    this->send_power_register_(REG_REALTIME_ORDER, order);
  }
}

void IndevoltModbusHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Indevolt Modbus:\n"
                "  Slow controller: %s",
                YESNO(this->slow_controller_ != nullptr && this->slow_controller_ != this->controller_));
  if (this->power_control_) {
    ESP_LOGCONFIG(TAG,
                  "  Power outputs: charge %u W, discharge %u W, end SOC %u %% / %u %%, auto real-time control: %s",
                  this->max_charge_power_, this->max_discharge_power_, this->charge_end_soc_,
                  this->discharge_end_soc_, YESNO(this->auto_realtime_control_));
  }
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
  if (!connected) {
    this->power_in_flight_ = -1;
    this->system_mode_ = -1;  // read again once the battery answers
  }
  if (connected) {
    this->resend_power_();
    ESP_LOGI(TAG, "Battery answers");
  }
#ifdef USE_BINARY_SENSOR
  if (this->connection_sensor_ != nullptr)
    this->connection_sensor_->publish_state(connected);
#endif
}

void IndevoltModbusHub::write_register(uint16_t reg, uint16_t value) {
  if (reg == REG_SYSTEM_MODE) {
    if (value != SYSTEM_MODE_REALTIME) {
      // Control given back (select, automation): stop a running request first, then drop it
      if (this->sent_order_ > ORDER_STANDBY) {
        this->sent_order_ = ORDER_STANDBY;
        this->write_register(REG_REALTIME_ORDER, ORDER_STANDBY);
      }
      this->charge_fraction_ = 0.0f;
      this->discharge_fraction_ = 0.0f;
      this->power_dirty_ = false;
      this->sent_order_ = -1;
    }
    this->system_mode_ = value;
    this->mode_written_ = true;
    this->mode_write_time_ = millis();
  }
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
