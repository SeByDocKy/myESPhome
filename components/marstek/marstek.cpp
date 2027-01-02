#include "marstek.h"

namespace esphome::marstek {

static const char *const TAG = "marstek";

// Values of the force mode register
static constexpr uint16_t FORCE_STANDBY = 0;
static constexpr uint16_t FORCE_CHARGE = 1;
static constexpr uint16_t FORCE_DISCHARGE = 2;
// The RS485 mode read back is ignored for this long after it was written (it may be the old value)
static constexpr uint32_t RS485_READBACK_HOLD_MS = 5000;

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

  // Power control needs to know if the battery left the RS485 control mode (reboot, app...), whether or not the
  // rs485_control_mode switch is declared
  if (this->power_control_) {
    this->rs485_reader_.configure(REG_RS485_CONTROL_MODE, 1, SensorValueType::U_WORD, EntityType::HOLDING);
    this->rs485_reader_.set_callback([this]() {
      if (this->rs485_written_ && millis() - this->rs485_write_time_ < RS485_READBACK_HOLD_MS)
        return;
      this->set_rs485_enabled(static_cast<uint16_t>(this->rs485_reader_.value()) == RS485_CONTROL_ENABLE);
    });
    this->add_item(&this->rs485_reader_, false);
  }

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
  if (this->power_control_) {
    ESP_LOGCONFIG(TAG,
                  "  Power outputs: charge %u W, discharge %u W, step %u W",
                  this->max_charge_power_, this->max_discharge_power_, this->power_step_);
    if (!this->auto_rs485_control_) {
      ESP_LOGW(TAG, "auto_rs485_control is off: the power outputs only act while the RS485 control mode is on");
    }
  }
}

void MarstekHub::set_connected_(bool connected) {
  if (this->connected_known_ && this->connected_ == connected)
    return;
  this->connected_known_ = true;
  this->connected_ = connected;
  if (connected) {
    this->resend_power_();
    ESP_LOGI(TAG, "Battery answers (%s)", this->model_);
  }
#ifdef USE_BINARY_SENSOR
  if (this->connection_sensor_ != nullptr)
    this->connection_sensor_->publish_state(connected);
#endif
}

void MarstekHub::set_rs485_enabled(bool enabled) {
  if (enabled == this->rs485_enabled_)
    return;
  this->rs485_enabled_ = enabled;
  // The commands written while the mode was off were ignored by the battery
  this->resend_power_();
}

void MarstekHub::set_power_fraction(bool charging, float fraction) {
  if (std::isnan(fraction))
    fraction = 0.0f;
  (charging ? this->charge_fraction_ : this->discharge_fraction_) = std::min(std::max(fraction, 0.0f), 1.0f);
  this->power_dirty_ = true;
}

void MarstekHub::resend_power_() {
  this->sent_force_mode_ = -1;
  this->sent_charge_power_ = -1;
  this->sent_discharge_power_ = -1;
  // Only a running request is sent again: a stop must not switch the RS485 control mode back on
  if (this->charge_fraction_ > 0.0f || this->discharge_fraction_ > 0.0f)
    this->power_dirty_ = true;
}

void MarstekHub::loop() {
  if (this->power_dirty_)
    this->apply_power_();
}

void MarstekHub::apply_power_() {
  this->power_dirty_ = false;
  const float request = this->discharge_fraction_ * static_cast<float>(this->max_discharge_power_) -
                        this->charge_fraction_ * static_cast<float>(this->max_charge_power_);
  const float step = static_cast<float>(this->power_step_);
  const int32_t watts = static_cast<int32_t>(std::round(std::fabs(request) / step) * step);
  const uint16_t mode = watts == 0 ? FORCE_STANDBY : (request < 0.0f ? FORCE_CHARGE : FORCE_DISCHARGE);

  // Nothing was ever commanded: do not take the control of the battery just to tell it to stand by
  if (mode == FORCE_STANDBY && this->sent_force_mode_ < 0)
    return;

  if (!this->auto_rs485_control_ && !this->rs485_enabled_) {
    if (!this->power_ignored_warned_)
      ESP_LOGW(TAG, "Power request ignored: the RS485 control mode is off");
    this->power_ignored_warned_ = true;
    return;
  }
  this->power_ignored_warned_ = false;

  // Power first, then the mode, so that the battery never starts on an old power value
  if (mode != FORCE_STANDBY) {
    const bool charging = mode == FORCE_CHARGE;
    int32_t &sent = charging ? this->sent_charge_power_ : this->sent_discharge_power_;
    if (sent != watts) {
      this->write_register(charging ? REG_SET_CHARGE_POWER : REG_SET_DISCHARGE_POWER, static_cast<uint16_t>(watts));
      sent = watts;
    }
  }
  if (this->sent_force_mode_ != mode) {
    this->write_register(REG_FORCE_MODE, mode);
    this->sent_force_mode_ = mode;
  }
}

void MarstekHub::write_register(uint16_t reg, uint16_t value) {
  // A stop still pending must reach the battery before the RS485 control mode is switched off
  if (reg == REG_RS485_CONTROL_MODE && value != RS485_CONTROL_ENABLE && this->power_dirty_)
    this->apply_power_();
  if (this->auto_rs485_control_ && reg > REG_RS485_CONTROL_MODE && reg <= REG_CONTROLLED_LAST &&
      !this->rs485_enabled_) {
    ESP_LOGD(TAG, "Enabling RS485 control mode before writing register %u", reg);
    if (this->rs485_writer_.write_single_register(REG_RS485_CONTROL_MODE, RS485_CONTROL_ENABLE)) {
      this->rs485_enabled_ = true;
      this->rs485_written_ = true;
      this->rs485_write_time_ = millis();
    } else {
      ESP_LOGW(TAG, "Write of the RS485 control mode refused by the Modbus bus (queue full?)");
    }
  }
  if (reg == REG_RS485_CONTROL_MODE) {
    this->rs485_written_ = true;
    this->rs485_write_time_ = millis();
    this->set_rs485_enabled(value == RS485_CONTROL_ENABLE);
    if (value != RS485_CONTROL_ENABLE) {
      // Control given back: drop the request, the next write of an output starts over
      this->charge_fraction_ = 0.0f;
      this->discharge_fraction_ = 0.0f;
      this->power_dirty_ = false;
      this->sent_force_mode_ = -1;
    }
  }

  ESP_LOGD(TAG, "Write register %u = %u (0x%04X)", reg, value, value);
  if (!this->writer_.write_single_register(reg, value))
    ESP_LOGW(TAG, "Write of register %u refused by the Modbus bus (queue full?)", reg);
}

}  // namespace esphome::marstek
