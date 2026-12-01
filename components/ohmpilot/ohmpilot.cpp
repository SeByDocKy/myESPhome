#include "ohmpilot.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>

namespace esphome::ohmpilot {

static const char *const TAG = "ohmpilot";

static uint16_t reg_at(const uint8_t *data, size_t index) {
  return static_cast<uint16_t>((data[index * 2] << 8) | data[index * 2 + 1]);
}

#ifdef USE_TEXT_SENSOR
static void publish_if_changed(text_sensor::TextSensor *sensor, const std::string &value) {
  if (sensor != nullptr && (!sensor->has_state() || sensor->state != value))
    sensor->publish_state(value);
}

static void publish_string(text_sensor::TextSensor *sensor, const uint8_t *data, size_t reg, size_t count) {
  std::string value;
  for (size_t i = reg * 2; i < (reg + count) * 2 && data[i] != 0; i++)
    value += static_cast<char>(data[i]);
  publish_if_changed(sensor, value);
}

static const char *status_name(uint16_t status) {
  switch (status) {
    case 0:
    case 1:
      return "Running";
    case 2:
      return "Legionella protection";
    case 3:
      return "Critical fault";
    case 4:
      return "Fault";
    case 5:
      return "Boost";
    default:
      return "Unknown";
  }
}
#endif

void OhmpilotHub::setup() {
  if (this->controller_ == nullptr) {
    this->mark_failed();
    return;
  }
  if (this->info_controller_ == nullptr)
    this->info_controller_ = this->controller_;

  this->setpoint_writer_.init(this->controller_);
  this->time_writer_.init(this->controller_);

  this->status_block_.configure(REG_STATUS, STATUS_COUNT);
  this->status_block_.set_callback([this](const uint8_t *data) { this->parse_status_(data); });
  this->controller_->add_sensor_item(&this->status_block_);

  this->info_block_.configure(REG_INFO, INFO_COUNT);
  this->info_block_.set_callback([this](const uint8_t *data) { this->parse_info_(data); });
  this->info_controller_->add_sensor_item(&this->info_block_);

#ifdef USE_TEXT_SENSOR
  // Only polled when the matching text sensor is declared
  if (this->description_text_sensor_ != nullptr) {
    this->description_block_.configure(REG_DESCRIPTION, DESCRIPTION_COUNT);
    this->description_block_.set_callback([this](const uint8_t *data) {
      publish_string(this->description_text_sensor_, data, 0, DESCRIPTION_COUNT);
    });
    this->info_controller_->add_sensor_item(&this->description_block_);
  }
  if (this->connected_to_text_sensor_ != nullptr) {
    this->connected_to_block_.configure(REG_CONNECTED_TO, CONNECTED_TO_COUNT);
    this->connected_to_block_.set_callback([this](const uint8_t *data) {
      publish_string(this->connected_to_text_sensor_, data, 0, CONNECTED_TO_COUNT);
    });
    this->info_controller_->add_sensor_item(&this->connected_to_block_);
  }
#endif

  this->add_config_blocks_();

  this->controller_->add_on_offline_callback([this](int, int) { this->set_connected_(false); });

#ifdef USE_BINARY_SENSOR
  if (this->connected_binary_sensor_ != nullptr)
    this->connected_binary_sensor_->publish_state(false);
  if (this->limit_binary_sensor_ != nullptr)
    this->limit_binary_sensor_->publish_state(false);
  if (this->timeout_binary_sensor_ != nullptr)
    this->timeout_binary_sensor_->publish_state(false);
#endif

  this->last_command_ = millis();
  this->set_interval("setpoint", this->setpoint_interval_, [this]() {
    this->send_time_();
    this->send_setpoint_();
  });
}

void OhmpilotHub::add_config_block_(ConfigItem item, uint16_t reg, uint8_t count) {
  this->config_blocks_[item].configure(reg, count);
  this->config_blocks_[item].set_callback([this, item](const uint8_t *data) { this->parse_config_(item, data); });
  this->info_controller_->add_sensor_item(&this->config_blocks_[item]);
}

void OhmpilotHub::add_config_blocks_() {
#ifdef USE_SENSOR
  if (this->device_max_power_sensor_ != nullptr)
    this->add_config_block_(CFG_DEVICE_MAX_POWER, 40405, 2);
  if (this->heater_max_power_sensor_ != nullptr)
    this->add_config_block_(CFG_HEATER_MAX_POWER, 40408, 2);
  if (this->min_temperature_sensor_ != nullptr)
    this->add_config_block_(CFG_MIN_TEMPERATURE_1, 40420, 1);
  if (this->max_temperature_setting_sensor_ != nullptr)
    this->add_config_block_(CFG_MAX_TEMPERATURE_SETTING, 40446, 1);
#endif
#ifdef USE_TEXT_SENSOR
  if (this->language_text_sensor_ != nullptr)
    this->add_config_block_(CFG_LANGUAGE, 40404, 1);
  if (this->heater_mode_text_sensor_ != nullptr)
    this->add_config_block_(CFG_HEATER_MODE, 40444, 1);
#endif
#ifdef USE_BINARY_SENSOR
  if (this->day_curve_binary_sensor_ != nullptr)
    this->add_config_block_(CFG_ADAPT_DAY_CURVE, 40419, 1);
  if (this->max_temperature_enabled_binary_sensor_ != nullptr)
    this->add_config_block_(CFG_MAX_TEMPERATURE_ENABLED, 40445, 1);
#endif
}

void OhmpilotHub::parse_config_(ConfigItem item, const uint8_t *data) {
  switch (item) {
#ifdef USE_SENSOR
    case CFG_DEVICE_MAX_POWER:
    case CFG_HEATER_MAX_POWER: {
      const uint32_t watts = (static_cast<uint32_t>(reg_at(data, 0)) << 16) | reg_at(data, 1);
      auto *sensor = item == CFG_DEVICE_MAX_POWER ? this->device_max_power_sensor_ : this->heater_max_power_sensor_;
      sensor->publish_state(watts);
      break;
    }
    case CFG_MIN_TEMPERATURE_1:
      this->min_temperature_sensor_->publish_state(reg_at(data, 0) * 0.1f);
      break;
    case CFG_MAX_TEMPERATURE_SETTING:
      this->max_temperature_setting_sensor_->publish_state(reg_at(data, 0) * 0.1f);
      break;
#endif
#ifdef USE_TEXT_SENSOR
    case CFG_LANGUAGE:
      publish_string(this->language_text_sensor_, data, 0, 1);
      break;
    case CFG_HEATER_MODE: {
      const uint16_t mode = reg_at(data, 0);
      publish_if_changed(this->heater_mode_text_sensor_, mode == 0 ? "Manual" : (mode == 1 ? "Auto" : "Unknown"));
      break;
    }
#endif
#ifdef USE_BINARY_SENSOR
    case CFG_ADAPT_DAY_CURVE:
      this->day_curve_binary_sensor_->publish_state(reg_at(data, 0) != 0);
      break;
    case CFG_MAX_TEMPERATURE_ENABLED:
      this->max_temperature_enabled_binary_sensor_->publish_state(reg_at(data, 0) != 0);
      break;
#endif
    default:
      break;
  }
}

void OhmpilotHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Ohmpilot:\n"
                "  Max power: %u W\n"
                "  Set point interval: %" PRIu32 " ms\n"
                "  Time sync interval: %" PRIu32 " ms\n"
                "  Command timeout: %" PRIu32 " ms",
                this->max_power_, this->setpoint_interval_, this->time_sync_interval_, this->command_timeout_);
#ifdef USE_TIME
  if (this->time_ == nullptr)
#endif
    ESP_LOGW(TAG, "  No time source: the Ohmpilot will report error 925 (time not synchronised)");
}

void OhmpilotHub::set_power_setpoint(float watts) {
  if (std::isnan(watts))
    watts = 0.0f;
  watts = std::min(std::max(watts, 0.0f), static_cast<float>(this->max_power_));
  this->requested_power_ = static_cast<uint16_t>(std::lround(watts));
  this->last_command_ = millis();
}

void OhmpilotHub::set_control_enabled(bool enabled) {
  if (this->control_enabled_ && !enabled)
    this->write_setpoint_(0);
  this->control_enabled_ = enabled;
}

bool OhmpilotHub::write_setpoint_(int32_t watts) {
  const uint32_t raw = static_cast<uint32_t>(watts);
  const uint16_t words[2] = {static_cast<uint16_t>(raw >> 16), static_cast<uint16_t>(raw & 0xFFFF)};
  const bool queued = this->setpoint_writer_.write_multiple_registers(REG_SETPOINT, words);
  if (!queued)
    ESP_LOGW(TAG, "Set point write refused by the Modbus bus (queue full?)");
#ifdef USE_SENSOR
  if (queued && this->applied_setpoint_sensor_ != nullptr &&
      (!this->applied_setpoint_sensor_->has_state() || this->applied_setpoint_sensor_->state != watts))
    this->applied_setpoint_sensor_->publish_state(watts);
#endif
  return queued;
}

void OhmpilotHub::send_setpoint_() {
  if (!this->control_enabled_)
    return;

  const bool timed_out = this->command_timeout_ != 0 && (millis() - this->last_command_) > this->command_timeout_;
  if (timed_out)
    this->requested_power_ = 0;  // stays at 0 until a new command arrives

  if (std::isnan(this->max_temperature_) || this->max_temperature_ <= 0.0f) {
    this->limit_active_ = false;
  } else if (std::isnan(this->temperature_) || this->temperature_ >= this->max_temperature_) {
    this->limit_active_ = true;  // unknown temperature: stay on the safe side
  } else if (this->temperature_ <= this->max_temperature_ - this->hysteresis_) {
    this->limit_active_ = false;
  }

#ifdef USE_BINARY_SENSOR
  // publish_state() of a binary sensor only forwards changes
  if (this->limit_binary_sensor_ != nullptr)
    this->limit_binary_sensor_->publish_state(this->limit_active_);
  if (this->timeout_binary_sensor_ != nullptr)
    this->timeout_binary_sensor_->publish_state(timed_out);
#endif

  this->write_setpoint_(this->limit_active_ ? 0 : this->requested_power_);
}

void OhmpilotHub::send_time_() {
#ifdef USE_TIME
  if (this->time_ == nullptr)
    return;
  if (this->time_synced_ && (millis() - this->last_time_sync_) < this->time_sync_interval_)
    return;
  const auto now = this->time_->now();
  if (!now.is_valid())
    return;
  const uint32_t epoch = static_cast<uint32_t>(now.timestamp);  // UTC
  // Local calendar fields read back as if they were UTC give the offset of the local time zone (DST included)
  auto local = now;
  local.recalc_timestamp_utc(false);
  const int16_t offset_min = static_cast<int16_t>((local.timestamp - now.timestamp) / 60);
  const uint16_t words[5] = {0, 0, static_cast<uint16_t>(epoch >> 16), static_cast<uint16_t>(epoch & 0xFFFF),
                             static_cast<uint16_t>(offset_min)};
  if (this->time_writer_.write_multiple_registers(REG_TIME, words)) {
    this->time_synced_ = true;
    this->last_time_sync_ = millis();
    ESP_LOGD(TAG, "Time sent: %" PRIu32 ", UTC offset %d min", epoch, offset_min);
  }
#endif
}

void OhmpilotHub::set_connected_(bool connected) {
  if (this->connected_ == connected)
    return;
  this->connected_ = connected;
  if (connected) {
    this->time_synced_ = false;  // the device may have rebooted: send the time again
  } else {
    this->temperature_ = NAN;
  }
  ESP_LOGI(TAG, "Ohmpilot %s", connected ? "connected" : "not answering");
#ifdef USE_BINARY_SENSOR
  if (this->connected_binary_sensor_ != nullptr)
    this->connected_binary_sensor_->publish_state(connected);
#endif
}

void OhmpilotHub::parse_status_(const uint8_t *data) {
  this->set_connected_(true);

  const uint16_t status = reg_at(data, 0);
  const uint32_t power = (static_cast<uint32_t>(reg_at(data, 1)) << 16) | reg_at(data, 2);
  const uint32_t current_ma = (static_cast<uint32_t>(reg_at(data, 3)) << 16) | reg_at(data, 4);
  uint64_t energy_wh = 0;
  for (size_t i = 5; i <= 8; i++)
    energy_wh = (energy_wh << 16) | reg_at(data, i);
  this->temperature_ = static_cast<int16_t>(reg_at(data, 9)) * 0.1f;

#ifdef USE_TEXT_SENSOR
  publish_if_changed(this->status_text_sensor_, status_name(status));
#endif
#ifdef USE_SENSOR
  if (this->status_code_sensor_ != nullptr)
    this->status_code_sensor_->publish_state(status);
  if (this->power_sensor_ != nullptr)
    this->power_sensor_->publish_state(power);
  if (this->current_sensor_ != nullptr)
    this->current_sensor_->publish_state(current_ma * 0.001f);
  if (this->energy_sensor_ != nullptr)
    this->energy_sensor_->publish_state(static_cast<float>(static_cast<double>(energy_wh) * 0.001));
  if (this->temperature_sensor_ != nullptr)
    this->temperature_sensor_->publish_state(this->temperature_);
#endif
}

void OhmpilotHub::parse_info_(const uint8_t *data) {
#ifdef USE_TEXT_SENSOR
  publish_string(this->manufacturer_text_sensor_, data, 0, 5);
  publish_string(this->model_text_sensor_, data, 5, 10);
  publish_string(this->serial_text_sensor_, data, 19, 8);
  const uint8_t *v = data + 37 * 2;
  char buffer[20];
  snprintf(buffer, sizeof(buffer), "%u.%u.%u-%u", v[0], v[1], v[2], v[3]);
  publish_if_changed(this->version_text_sensor_, buffer);
#endif
}

}  // namespace esphome::ohmpilot
