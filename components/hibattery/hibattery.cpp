#include "hibattery.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::hibattery {

static const char *const TAG = "hibattery";

static constexpr uint32_t SETPOINT_MIN_GAP_MS = 500;    // coalesce fast updates (PID loops)
static constexpr uint32_t MODE_GRACE_MS = 15000;        // ignore mode reports older than our own command
static constexpr uint32_t TOU_ACK_TIMEOUT_MS = 20000;
static constexpr uint32_t TOU_SETTLE_MS = 2000;         // let the battery switch to tou_plan
static constexpr uint32_t HINT_TIMEOUT_MS = 120000;
static constexpr size_t MAX_STATE_LENGTH = 255;         // Home Assistant limit of a state

// ---------------------------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------------------------

/// Number from a JSON value that may be a number or a numeric string. NAN when absent.
static float number_of(JsonVariantConst v) {
  if (v.is<float>())
    return v.as<float>();
  if (v.is<const char *>()) {
    auto parsed = parse_number<float>(v.as<const char *>());
    if (parsed.has_value())
      return *parsed;
  }
  return NAN;
}

/// Boolean sent as true/false, 0/1 or "0"/"1". Returns false when absent.
static bool bool_of(JsonVariantConst v, bool &out) {
  if (v.is<bool>()) {
    out = v.as<bool>();
    return true;
  }
  if (v.is<const char *>()) {
    const char *s = v.as<const char *>();
    out = strcmp(s, "1") == 0 || strcmp(s, "true") == 0 || strcmp(s, "on") == 0;
    return true;
  }
  const float f = number_of(v);
  if (std::isnan(f))
    return false;
  out = f != 0;
  return true;
}

/// Wire <-> component sign of a battery power (Hoymiles: positive = discharge). Avoids "-0".
static float flip(float watts) { return watts == 0 ? 0.0f : -watts; }

std::string HiBatteryHub::sensor_topic_(const char *suffix) const {
  return this->prefix_ + "/sensor/" + this->device_id_ + "/" + suffix;
}

// ---------------------------------------------------------------------------------------------------------------
// Component
// ---------------------------------------------------------------------------------------------------------------

void HiBatteryHub::setup() {
  this->start_ms_ = millis();
  this->min_setpoint_ = -this->max_power_;
  this->max_setpoint_ = this->max_power_;
  this->broker_->add_sink(this);
  this->set_binary_(BinaryKind::ONLINE, false);
  this->set_binary_(BinaryKind::CLIENT_CONNECTED, false);
  this->set_binary_(BinaryKind::POWER_CONTROL_ACTIVE, false);
#ifdef USE_SELECT
  if (this->tou_select_ != nullptr && !this->plans_.empty())
    this->tou_select_->publish_state(this->selected_plan_);
#endif
}

void HiBatteryHub::loop() {
  const uint32_t now = millis();

  // millis() again: last_rx_ms_ may be newer than `now`, and the unsigned difference would wrap around
  if (this->online_ && millis() - this->last_rx_ms_ > this->offline_timeout_ms_)
    this->go_offline_();

  if (this->control_active_) {
    if (this->setpoint_pending_) {
      if (now - this->last_setpoint_ms_ >= SETPOINT_MIN_GAP_MS)
        this->publish_setpoint_();
    } else if (now - this->last_setpoint_ms_ >= this->refresh_ms_) {
      this->publish_setpoint_();
    }
  }

  if (this->online_ && !std::isnan(this->max_output_wanted_) && this->max_output_wanted_ != this->max_output_sent_ &&
      millis() - this->last_max_output_ms_ >= SETPOINT_MIN_GAP_MS) {
    this->last_max_output_ms_ = millis();
    this->set_max_output_power(this->max_output_wanted_);
  }

  this->tou_loop_(now);

  if (!this->ever_received_ && !this->hint_logged_ && now - this->start_ms_ > HINT_TIMEOUT_MS) {
    this->hint_logged_ = true;
    ESP_LOGW(TAG, "Nothing received from %s. Check the broker address / port in the S-Miles Home app (MQTT Service)",
             this->device_id_.c_str());
    if (!this->other_id_.empty())
      ESP_LOGW(TAG, "Another device identifier publishes on this broker: %s", this->other_id_.c_str());
  }
}

void HiBatteryHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Hoymiles HiBattery:\n"
                "  Device id: %s\n"
                "  Topic prefix: %s\n"
                "  Setpoint refresh: %u ms, offline timeout: %u ms\n"
                "  Max power: %.0f W\n"
                "  TOU plans: %u",
                this->device_id_.c_str(), this->prefix_.c_str(), static_cast<unsigned>(this->refresh_ms_),
                static_cast<unsigned>(this->offline_timeout_ms_), this->max_power_,
                static_cast<unsigned>(this->plans_.size()));
}

// ---------------------------------------------------------------------------------------------------------------
// Reception
// ---------------------------------------------------------------------------------------------------------------

void HiBatteryHub::on_message(const std::string &topic, const uint8_t *payload, size_t len) {
  // <prefix>/<domain>/<device_id>/<suffix>
  if (topic.compare(0, this->prefix_.size(), this->prefix_) != 0 || topic.size() <= this->prefix_.size() ||
      topic[this->prefix_.size()] != '/')
    return;
  const size_t id_start = topic.find('/', this->prefix_.size() + 1);
  if (id_start == std::string::npos)
    return;
  const size_t id_end = topic.find('/', id_start + 1);
  if (id_end == std::string::npos)
    return;
  const std::string domain = topic.substr(this->prefix_.size() + 1, id_start - this->prefix_.size() - 1);
  const std::string id = topic.substr(id_start + 1, id_end - id_start - 1);
  if (id != this->device_id_) {
    if (id.compare(0, 4, "MSA-") == 0)
      this->other_id_ = id;
    return;
  }
  const std::string suffix = topic.substr(id_end + 1);

  const bool is_quick = domain == "sensor" && suffix == "quick/state";
  const bool is_device = domain == "sensor" && suffix == "device/state";
  const bool is_system = domain == "sensor" && suffix == "system/state";
  const bool is_tou = domain == "sensor" && (suffix == "tou_day_plan/ack" || suffix == "tou_week_plan/ack" ||
                                              suffix == "tou_plan/status");
  const bool is_power_config = domain == "number" && suffix == "power_ctrl/config";
  // Anything else (our own commands are not echoed to sinks, other discovery payloads) is ignored
  if (!is_quick && !is_device && !is_system && !is_tou && !is_power_config)
    return;

  const bool parsed = json::parse_json(payload, len, [&](JsonObject root) -> bool {
    if (is_quick) {
      this->handle_quick_(root);
    } else if (is_device) {
      this->handle_device_(root);
    } else if (is_system) {
      this->handle_system_(root);
    } else if (is_tou) {
      this->handle_tou_reply_(suffix, root);
    } else {
      this->handle_power_config_(root);
    }
    return true;
  });
  if (!parsed) {
    ESP_LOGW(TAG, "Invalid JSON on %s (%u bytes)", topic.c_str(), static_cast<unsigned>(len));
    return;
  }
  // The discovery payload is not a sign of life
  if (is_power_config)
    return;
  this->last_rx_ms_ = millis();
  this->ever_received_ = true;
  if (!this->online_) {
    this->online_ = true;
    ESP_LOGI(TAG, "%s is online", this->device_id_.c_str());
    this->set_binary_(BinaryKind::ONLINE, true);
  }
}

void HiBatteryHub::on_clients_changed(size_t connected) {
  this->set_binary_(BinaryKind::CLIENT_CONNECTED, connected > 0);
}

void HiBatteryHub::handle_quick_(JsonObject root) {
  this->set_from_(root, "soc", SensorKind::BATTERY_SOC);
  this->set_value_(SensorKind::BATTERY_POWER, flip(number_of(root["bat_p"])));
  this->set_from_(root, "pv_p", SensorKind::PV_POWER);
  this->set_from_(root, "grid_on_p", SensorKind::GRID_POWER);
  this->set_from_(root, "grid_off_p", SensorKind::EPS_POWER);
  this->set_from_(root, "sys_soc", SensorKind::SYSTEM_SOC);
  this->set_from_(root, "sys_pv_p", SensorKind::SYSTEM_PV_POWER);
  this->set_from_(root, "sys_pv2_p", SensorKind::SYSTEM_PV2_POWER);
  this->set_from_(root, "sys_plug_p", SensorKind::SYSTEM_PLUG_POWER);
  this->set_value_(SensorKind::SYSTEM_BATTERY_POWER, flip(number_of(root["sys_bat_p"])));
  this->set_from_(root, "sys_grid_p", SensorKind::SYSTEM_GRID_POWER);
  this->set_from_(root, "sys_load_p", SensorKind::SYSTEM_LOAD_POWER);
  this->set_from_(root, "sys_sp_p", SensorKind::SYSTEM_SMART_PLUG_POWER);
  this->set_from_(root, "sys_eps_p", SensorKind::SYSTEM_EPS_POWER);
  bool b;
  if (bool_of(root["heat"], b))
    this->set_binary_(BinaryKind::HEATING, b);
  if (bool_of(root["sys_heat"], b))
    this->set_binary_(BinaryKind::SYSTEM_HEATING, b);
  if (const char *status = root["bat_sts"])
    this->set_text_(TextKind::BATTERY_STATUS, status);
}

void HiBatteryHub::handle_device_(JsonObject root) {
  this->set_from_(root, "rssi", SensorKind::RSSI);
  this->set_from_(root, "bat_v", SensorKind::BATTERY_VOLTAGE);
  // bat_i is already negative while discharging on the wire: no sign change
  this->set_from_(root, "bat_i", SensorKind::BATTERY_CURRENT);
  this->set_value_(SensorKind::BATTERY_DC_POWER, number_of(root["bat_v"]) * number_of(root["bat_i"]));
  this->set_from_(root, "bat_temp", SensorKind::BATTERY_TEMPERATURE);
  this->set_from_(root, "pack_num", SensorKind::BATTERY_PACK_COUNT);

  const JsonArray ports = root["grid"];
  for (JsonObject port : ports) {
    const char *type = port["type"] | "";
    SensorKind first;
    if (strcmp(type, "grid_on") == 0) {
      first = SensorKind::GRID_VOLTAGE;
    } else if (strcmp(type, "grid_off") == 0) {
      first = SensorKind::EPS_VOLTAGE;
    } else if (strcmp(type, "inv") == 0) {
      // the inverter port has no frequency field, hence its own list
      this->set_from_(port, "v", SensorKind::INVERTER_VOLTAGE);
      this->set_from_(port, "i", SensorKind::INVERTER_CURRENT);
      this->set_from_(port, "p", SensorKind::INVERTER_POWER);
      this->set_from_(port, "q", SensorKind::INVERTER_REACTIVE_POWER);
      this->set_from_(port, "ein", SensorKind::INVERTER_ENERGY_IN_TODAY, 0, 0.001f);
      this->set_from_(port, "eout", SensorKind::INVERTER_ENERGY_OUT_TODAY, 0, 0.001f);
      this->set_from_(port, "etin", SensorKind::INVERTER_ENERGY_IN_TOTAL, 0, 0.001f);
      this->set_from_(port, "etout", SensorKind::INVERTER_ENERGY_OUT_TOTAL, 0, 0.001f);
      continue;
    } else {
      continue;
    }
    // GRID_* and EPS_* are declared in the same order in SensorKind. Port power comes from quick/state (1 s).
    const auto at = [first](uint8_t offset) { return static_cast<SensorKind>(static_cast<uint8_t>(first) + offset); };
    this->set_from_(port, "v", at(0));
    this->set_from_(port, "i", at(1));
    this->set_from_(port, "f", at(2));
    this->set_from_(port, "q", at(4));
    this->set_from_(port, "ein", at(5), 0, 0.001f);
    this->set_from_(port, "eout", at(6), 0, 0.001f);
    this->set_from_(port, "etin", at(7), 0, 0.001f);
    this->set_from_(port, "etout", at(8), 0, 0.001f);
  }

  // pvs[].id and packs[].id start at 1 on the wire, 0 in the configuration
  const JsonArray pvs = root["pvs"];
  for (JsonObject pv : pvs) {
    const int id = pv["id"] | 0;
    if (id >= 1 && id <= MAX_INDEX)
      this->set_from_(pv, "p", SensorKind::PV_CHANNEL_POWER, id - 1);
  }
  const JsonArray packs = root["packs"];
  for (JsonObject pack : packs) {
    const int id = pack["id"] | 0;
    if (id < 1 || id > MAX_INDEX)
      continue;
    this->set_from_(pack, "soc", SensorKind::PACK_SOC, id - 1);
    this->set_from_(pack, "temp", SensorKind::PACK_TEMPERATURE, id - 1);
  }
}

void HiBatteryHub::handle_system_(JsonObject root) {
  // Instantaneous system powers are taken from quick/state; only the energies and the mode are read here
  this->set_from_(root, "pv_e", SensorKind::PV_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "pv2_e", SensorKind::SYSTEM_PV2_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "chg_e", SensorKind::SYSTEM_CHARGE_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "dchg_e", SensorKind::SYSTEM_DISCHARGE_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "plug_out_e", SensorKind::SYSTEM_PLUG_OUTPUT_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "plug_in_e", SensorKind::SYSTEM_PLUG_INPUT_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "eps_in_e", SensorKind::SYSTEM_EPS_INPUT_ENERGY_TODAY, 0, 0.001f);
  this->set_from_(root, "eps_out_e", SensorKind::SYSTEM_EPS_OUTPUT_ENERGY_TODAY, 0, 0.001f);
  if (const char *mode = root["ems_mode"]) {
    if (this->control_active_ && strcmp(mode, "mqtt_ctrl") != 0) {
      if (millis() - this->last_mode_cmd_ms_ < MODE_GRACE_MS)
        return;
      this->stop_control_("the battery left mqtt_ctrl");
      this->lock_outputs_();
    }
    this->publish_ems_state_(mode);
  }
}

void HiBatteryHub::handle_power_config_(JsonObject root) {
  const float lo = number_of(root["min"]);
  const float hi = number_of(root["max"]);
  if (std::isnan(lo) || std::isnan(hi) || lo >= hi)
    return;
  // wire [lo, hi] (positive = discharge) -> component [-hi, -lo], never wider than max_power
  this->min_setpoint_ = std::max(-hi, -this->max_power_);
  this->max_setpoint_ = std::min(-lo, this->max_power_);
  ESP_LOGI(TAG, "Setpoint range announced by the battery: %.0f .. %.0f W", this->min_setpoint_, this->max_setpoint_);
#ifdef USE_NUMBER
  if (this->setpoint_number_ != nullptr) {
    this->setpoint_number_->traits.set_min_value(this->min_setpoint_);
    this->setpoint_number_->traits.set_max_value(this->max_setpoint_);
  }
#endif
}

void HiBatteryHub::go_offline_() {
  this->online_ = false;
  ESP_LOGW(TAG, "%s is offline", this->device_id_.c_str());
  this->stop_control_("the battery is offline");
  if (this->tou_busy_())
    this->tou_finish_("aborted: battery offline");
  this->set_binary_(BinaryKind::ONLINE, false);
#ifdef USE_SENSOR
  for (auto &e : this->sensors_) {
    if (e.entity->has_state() && !std::isnan(e.entity->state))
      e.entity->publish_state(NAN);
  }
#endif
}

// ---------------------------------------------------------------------------------------------------------------
// Entity helpers
// ---------------------------------------------------------------------------------------------------------------

void HiBatteryHub::set_value_(SensorKind kind, float value, uint8_t index) {
#ifdef USE_SENSOR
  if (std::isnan(value))
    return;
  for (auto &e : this->sensors_) {
    if (e.kind != kind || e.index != index)
      continue;
    if (!e.entity->has_state() || e.entity->get_raw_state() != value)
      e.entity->publish_state(value);
  }
#endif
}

void HiBatteryHub::set_from_(JsonObject obj, const char *key, SensorKind kind, uint8_t index, float factor) {
  this->set_value_(kind, number_of(obj[key]) * factor, index);
}

void HiBatteryHub::set_binary_(BinaryKind kind, bool value) {
#ifdef USE_BINARY_SENSOR
  for (auto &e : this->binaries_) {
    if (e.kind == kind)
      e.entity->publish_state(value);  // binary_sensor already drops repeated values
  }
#endif
}

void HiBatteryHub::set_text_(TextKind kind, const std::string &value) {
#ifdef USE_TEXT_SENSOR
  for (auto &e : this->texts_) {
    if (e.kind == kind && (!e.entity->has_state() || e.entity->state != value))
      e.entity->publish_state(value);
  }
#endif
}

void HiBatteryHub::publish_ems_state_(const std::string &mode) {
  this->ems_mode_ = mode;
  this->set_text_(TextKind::EMS_MODE, mode);
#ifdef USE_SELECT
  if (this->ems_select_ != nullptr && this->ems_select_->has_option(mode))
    this->ems_select_->publish_state(mode);
#endif
}

// ---------------------------------------------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------------------------------------------

bool HiBatteryHub::publish_(const std::string &topic, const std::string &payload) {
  if (!this->broker_->is_listening() || this->broker_->publish(topic, payload) == 0) {
    ESP_LOGW(TAG, "No MQTT client is subscribed to %s: command not delivered", topic.c_str());
    return false;
  }
  ESP_LOGD(TAG, "TX %s: %s", topic.c_str(), payload.c_str());
  return true;
}

bool HiBatteryHub::publish_ems_(const char *mode) {
  if (!this->publish_(this->prefix_ + "/select/" + this->device_id_ + "/ems_mode/command", mode))
    return false;
  this->last_mode_cmd_ms_ = millis();
  this->publish_ems_state_(mode);
  return true;
}

bool HiBatteryHub::publish_setpoint_() {
  char payload[16];
  snprintf(payload, sizeof(payload), "%.1f", flip(this->setpoint_));
  this->setpoint_pending_ = false;
  this->last_setpoint_ms_ = millis();
  if (!this->publish_(this->prefix_ + "/number/" + this->device_id_ + "/power_ctrl/set", payload)) {
    this->stop_control_("the setpoint could not be delivered");
    return false;
  }
  return true;
}

bool HiBatteryHub::set_power_setpoint(float watts) {
  // a manual command: it replaces what the outputs asked for and gives them the control back
  this->outputs_locked_ = false;
  this->discharge_level_ = 0;
  this->charge_level_ = 0;
  return this->apply_setpoint_(watts);
}

void HiBatteryHub::set_output_level(OutputKind kind, float level) {
  if (std::isnan(level))
    return;
  level = clamp(level, 0.0f, 1.0f);
  if (kind == OutputKind::MAX_OUTPUT_POWER) {
    this->max_output_wanted_ = std::round(level * this->max_power_);  // sent from loop()
    return;
  }
  (kind == OutputKind::CHARGE_POWER ? this->charge_level_ : this->discharge_level_) = level;
  // silent: a regulation loop writes continuously
  if (this->outputs_locked_ || !this->online_ || this->tou_busy_())
    return;
  const float watts = this->charge_level_ * std::max(this->max_setpoint_, 0.0f) +
                      this->discharge_level_ * std::min(this->min_setpoint_, 0.0f);
  // a zero never takes the control, it only holds the battery once it is driven
  if (!this->control_active_ && watts == 0)
    return;
  if (this->control_active_ && !this->setpoint_pending_ && watts == this->setpoint_)
    return;
  this->apply_setpoint_(watts);
}

void HiBatteryHub::lock_outputs_() {
  this->outputs_locked_ = true;
  this->discharge_level_ = 0;
  this->charge_level_ = 0;
}

bool HiBatteryHub::apply_setpoint_(float watts) {
  if (std::isnan(watts))
    return false;
  if (!this->online_) {
    ESP_LOGW(TAG, "Battery offline: setpoint ignored");
    return false;
  }
  if (this->tou_busy_()) {
    ESP_LOGW(TAG, "TOU exchange in progress: setpoint ignored");
    return false;
  }
  this->setpoint_ = clamp(watts, this->min_setpoint_, this->max_setpoint_);
  if (!this->control_active_ || this->ems_mode_ != "mqtt_ctrl") {
    if (!this->publish_ems_("mqtt_ctrl"))
      return false;
    this->control_active_ = true;
    this->set_binary_(BinaryKind::POWER_CONTROL_ACTIVE, true);
    // send the first value from loop(), after the mode command
    this->last_setpoint_ms_ = millis();
  }
  this->setpoint_pending_ = true;
#ifdef USE_NUMBER
  if (this->setpoint_number_ != nullptr)
    this->setpoint_number_->publish_state(this->setpoint_);
#endif
  return true;
}

void HiBatteryHub::stop_control_(const char *reason) {
  if (!this->control_active_)
    return;
  this->control_active_ = false;
  this->setpoint_pending_ = false;
  this->discharge_level_ = 0;
  this->charge_level_ = 0;
  ESP_LOGI(TAG, "Power control stopped: %s", reason);
  this->set_binary_(BinaryKind::POWER_CONTROL_ACTIVE, false);
#ifdef USE_NUMBER
  if (this->setpoint_number_ != nullptr)
    this->setpoint_number_->publish_state(NAN);
#endif
}

bool HiBatteryHub::release_control() {
  if (this->tou_busy_())
    this->tou_finish_("aborted by the user");
  this->stop_control_("released");
  this->lock_outputs_();
  return this->publish_ems_("general");
}

bool HiBatteryHub::set_ems_mode(const std::string &mode) {
  if (this->tou_busy_())
    this->tou_finish_("aborted by the user");
  if (mode != "mqtt_ctrl") {
    this->stop_control_("another EMS mode was selected");
    this->lock_outputs_();
  } else {
    this->outputs_locked_ = false;
  }
  return this->publish_ems_(mode.c_str());
}

bool HiBatteryHub::set_max_output_power(float watts) {
  const float value = clamp(watts, 0.0f, this->max_power_);
  char payload[16];
  snprintf(payload, sizeof(payload), "%.0f", value);
  if (!this->publish_(this->prefix_ + "/number/" + this->device_id_ + "/output_power/set", payload))
    return false;
  this->max_output_sent_ = value;
  this->max_output_wanted_ = value;
#ifdef USE_NUMBER
  // the battery does not report this limit: optimistic state
  if (this->max_output_number_ != nullptr)
    this->max_output_number_->publish_state(value);
#endif
  return true;
}

bool HiBatteryHub::reboot() {
  this->stop_control_("reboot requested");
  return this->publish_(this->prefix_ + "/button/" + this->device_id_ + "/reboot/trigger", "RESTART");
}

// ---------------------------------------------------------------------------------------------------------------
// TOU plans
// ---------------------------------------------------------------------------------------------------------------

bool HiBatteryHub::start_tou_(std::deque<TouStep> steps) {
  if (!this->online_) {
    ESP_LOGW(TAG, "Battery offline: TOU request ignored");
    this->set_text_(TextKind::TOU_RESULT, "battery offline");
    return false;
  }
  if (this->tou_busy_()) {
    ESP_LOGW(TAG, "A TOU exchange is already in progress");
    return false;
  }
  this->tou_queue_ = std::move(steps);
  this->set_text_(TextKind::TOU_RESULT, "in progress");
  return true;
}

void HiBatteryHub::tou_loop_(uint32_t now) {
  if (this->tou_waiting_) {
    if (this->tou_reply_.empty()) {
      if (now - this->tou_sent_ms_ < TOU_SETTLE_MS)
        return;
      this->tou_waiting_ = false;
      if (this->tou_queue_.empty())
        this->tou_finish_("ok");
    } else if (now - this->tou_sent_ms_ >= TOU_ACK_TIMEOUT_MS) {
      this->tou_finish_("no answer from the battery");
    }
    return;
  }
  if (this->tou_queue_.empty())
    return;
  TouStep step = std::move(this->tou_queue_.front());
  this->tou_queue_.pop_front();
  const bool is_mode = step.reply.empty();
  const bool sent = is_mode ? this->publish_ems_(step.payload.c_str()) : this->publish_(step.topic, step.payload);
  if (!sent) {
    this->tou_finish_("command not delivered");
    return;
  }
  this->tou_waiting_ = true;
  this->tou_reply_ = step.reply;
  this->tou_sent_ms_ = now;
}

void HiBatteryHub::tou_finish_(const std::string &result) {
  this->tou_queue_.clear();
  this->tou_waiting_ = false;
  this->tou_reply_.clear();
  if (result == "ok") {
    ESP_LOGI(TAG, "TOU exchange done");
  } else {
    ESP_LOGW(TAG, "TOU exchange failed: %s", result.c_str());
  }
  this->set_text_(TextKind::TOU_RESULT, result);
}

void HiBatteryHub::handle_tou_reply_(const std::string &suffix, JsonObject root) {
  if (!this->tou_waiting_ || this->tou_reply_ != suffix)
    return;
  const float status = number_of(root["status"]);
  if (std::isnan(status) || status != 0) {
    const char *message = root["err_msg"] | "unknown error";
    char text[96];
    snprintf(text, sizeof(text), "error %d: %s", std::isnan(status) ? -1 : static_cast<int>(status), message);
    this->tou_finish_(text);
    return;
  }
  if (suffix == "tou_plan/status") {
    static const char *const MODES[] = {"?", "forced_charge", "pv_charge", "?", "self_consumption"};
    std::string text;
    const JsonArray slots = root["day_plan"];
    for (JsonObject slot : slots) {
      const int mode = slot["mode"] | 0;
      const int ts = slot["ts"] | 0;
      const int te = slot["te"] | 0;
      char line[80];
      snprintf(line, sizeof(line), "%02d:%02d-%02d:%02d %s", ts / 4, (ts % 4) * 15, te / 4, (te % 4) * 15,
               (mode >= 0 && mode <= 4) ? MODES[mode] : "?");
      ESP_LOGI(TAG, "  %s soc=%d/%d%% power=%d/%d W", line, slot["sh"] | 0, slot["sl"] | 0, slot["pc"] | 0,
               slot["pd"] | 0);
      if (!text.empty())
        text += "; ";
      text += line;
    }
    if (text.size() > MAX_STATE_LENGTH)
      text = text.substr(0, MAX_STATE_LENGTH - 3) + "...";
    this->set_text_(TextKind::TOU_PLAN_READBACK, text);
  }
  this->tou_waiting_ = false;
  this->tou_reply_.clear();
  if (this->tou_queue_.empty())
    this->tou_finish_("ok");
}

bool HiBatteryHub::send_tou_plan(size_t index) {
  if (index >= this->plans_.size())
    return false;
  const TouPlan &plan = this->plans_[index];
  const auto day = json::build_json([&plan](JsonObject root) {
    root["day_idx"] = 1;
    JsonArray slots = root["day_plan"].to<JsonArray>();
    for (const TouSlot &s : plan.slots) {
      JsonObject o = slots.add<JsonObject>();
      o["mode"] = s.mode;
      o["ts"] = s.start;
      o["te"] = s.end;
      // the unused fields of a mode are ignored by the battery but must stay in range
      o["sh"] = s.mode == 4 ? 100 : s.soc;
      o["sl"] = s.mode == 4 ? s.soc : 10;
      o["pc"] = s.mode == 1 ? s.power : 800;
      o["pd"] = s.mode == 4 ? s.power : 800;
    }
  });
  std::deque<TouStep> steps;
  // tou_plan first: the battery refuses a plan (day plan status 10, week plan status 6) while in another mode
  steps.push_back({"", "tou_plan", ""});
  steps.push_back({this->sensor_topic_("tou_day_plan/set"), std::string(day.c_str()), "tou_day_plan/ack"});
  steps.push_back({this->sensor_topic_("tou_week_plan/set"),
                   R"({"week_plan":[{"week":["Mon","Tue","Wed","Thu","Fri","Sat","Sun"],"day_idx":1}]})",
                   "tou_week_plan/ack"});
  if (!this->start_tou_(std::move(steps)))
    return false;
  this->stop_control_("a TOU plan is being sent");
  this->lock_outputs_();
  this->selected_plan_ = index;
  ESP_LOGI(TAG, "Sending TOU plan '%s' (%u slots)", plan.name.c_str(), static_cast<unsigned>(plan.slots.size()));
#ifdef USE_SELECT
  if (this->tou_select_ != nullptr)
    this->tou_select_->publish_state(index);
#endif
  return true;
}

bool HiBatteryHub::send_selected_tou_plan() { return this->send_tou_plan(this->selected_plan_); }

bool HiBatteryHub::send_tou_day_plan(int day_index, const std::string &slots_json) {
  if (day_index < 1 || day_index > 8 || slots_json.empty() || slots_json.front() != '[') {
    ESP_LOGW(TAG, "send_tou_day_plan: day_index must be 1..8 and payload a JSON array");
    return false;
  }
  const std::string payload =
      "{\"day_idx\":" + std::to_string(day_index) + ",\"day_plan\":" + slots_json + "}";
  std::deque<TouStep> steps;
  steps.push_back({"", "tou_plan", ""});
  steps.push_back({this->sensor_topic_("tou_day_plan/set"), payload, "tou_day_plan/ack"});
  if (!this->start_tou_(std::move(steps)))
    return false;
  this->stop_control_("a TOU plan is being sent");
  this->lock_outputs_();
  return true;
}

bool HiBatteryHub::send_tou_week_plan(const std::string &week_json) {
  if (week_json.empty() || week_json.front() != '[') {
    ESP_LOGW(TAG, "send_tou_week_plan: payload must be a JSON array");
    return false;
  }
  std::deque<TouStep> steps;
  steps.push_back({"", "tou_plan", ""});
  steps.push_back(
      {this->sensor_topic_("tou_week_plan/set"), "{\"week_plan\":" + week_json + "}", "tou_week_plan/ack"});
  if (!this->start_tou_(std::move(steps)))
    return false;
  this->stop_control_("a TOU plan is being sent");
  this->lock_outputs_();
  return true;
}

bool HiBatteryHub::read_tou_plan(const std::string &day) {
  std::deque<TouStep> steps;
  steps.push_back({this->sensor_topic_("tou_plan/get"), "{\"week\":\"" + day + "\"}", "tou_plan/status"});
  return this->start_tou_(std::move(steps));
}

}  // namespace esphome::hibattery
