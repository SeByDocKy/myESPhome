#include "samduo.h"

#include <cinttypes>
#include <cmath>
#include <ctime>

#include "esphome/components/json/json_util.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome {
namespace samduo {

static const char *const TAG = "samduo";

static const uint32_t RESPONSE_TIMEOUT_MS = 8000;  // same as the ACK timeout of the spec
static const uint32_t RELEASE_TIMEOUT_S = 5;
static const uint32_t MIN_WRITE_INTERVAL_MS = 1000;  // spares the battery when a fast loop drives the setpoint
static const uint8_t OFFLINE_AFTER_FAILURES = 3;
// Ignored-setpoint detector (values from github.com/StekkerDeal/samduo-local)
static const float TRACK_TOLERANCE_W = 150.0f;
static const float TRACK_TOLERANCE_REL = 0.10f;
static const float TRACK_CLAMP_MIN_W = 100.0f;
static const uint8_t TRACK_MIN_POLLS = 3;
static const uint32_t TRACK_MIN_MS = 10000;
static const uint32_t TRACK_SETTLE_MS = 10000;

static const char *request_name(RequestKind kind) {
  switch (kind) {
    case REQ_DATA:
      return "22600 device data";
    case REQ_SET_POWER:
      return "22045 set power";
    case REQ_GET_POWER:
      return "22046 get power";
    case REQ_SET_BACKUP:
      return "22013 set backup";
    case REQ_GET_BACKUP:
      return "22023 get backup";
    default:
      return "none";
  }
}

void SamduoComponent::setup() {
#ifdef USE_SWITCH
  if (this->samduo_sign_switch_ != nullptr) {
    this->samduo_sign_ = this->samduo_sign_switch_->get_initial_state_with_restore_mode().value_or(false);
    this->samduo_sign_switch_->publish_state(this->samduo_sign_);
  }
#endif
#ifdef USE_NUMBER
  if (this->power_number_ != nullptr) {
    // Symmetric range: Home Assistant only reads it on connection, so it must not depend on the sign switch.
    // set_power_setpoint() clamps to the real charge / discharge limits.
    const float limit = std::max(this->max_charge_power_, this->max_discharge_power_);
    this->power_number_->traits.set_min_value(-limit);
    this->power_number_->traits.set_max_value(limit);
    this->power_number_->publish_state(0);
  }
#endif
#ifdef USE_BINARY_SENSOR
  if (this->connected_sensor_ != nullptr)
    this->connected_sensor_->publish_state(false);
  if (this->blocked_sensor_ != nullptr)
    this->blocked_sensor_->publish_state(false);
#endif
}

void SamduoComponent::update() {
  this->want_data_ = true;
  if (this->controlling_)
    this->want_config_ = true;
}

void SamduoComponent::loop() {
  const bool up = this->parent_->is_connected();
  if (up != this->link_up_) {
    this->link_up_ = up;
    this->parser_.reset();
    this->pending_ = REQ_NONE;
    if (!up) {
      this->set_online_(false);
    } else if (this->controlling_) {
      this->want_power_ = true;  // bytes written while disconnected are lost
    }
  }

  uint8_t byte;
  size_t budget = 2048;
  while (budget-- > 0 && this->available() && this->read_byte(&byte)) {
    if (this->parser_.feed(byte)) {
      if (this->parser_.type() == FRAME_ERROR)
        ESP_LOGW(TAG, "Error frame: %s", this->parser_.json().c_str());
      this->handle_message_(this->parser_.json());
    }
  }

  if (!up)
    return;
  const uint32_t now = millis();
  if (this->pending_ != REQ_NONE && now - this->sent_ms_ > RESPONSE_TIMEOUT_MS)
    this->handle_failure_("timeout");
  // Refresh the setpoint before the watchdog of the battery expires.
  if (this->controlling_ && now - this->last_power_ms_ >= this->keepalive_ms_)
    this->want_power_ = true;
  if (this->pending_ == REQ_NONE)
    this->send_next_();
}

void SamduoComponent::send_next_() {
  // The battery accepts one service per message and we keep one request in flight.
  // A fast regulation loop must not starve the polls: after a power write, let a pending poll through.
  const bool poll_turn = this->last_sent_ == REQ_SET_POWER && (this->want_data_ || this->want_config_);
  const bool power_due = this->want_power_ && millis() - this->last_power_ms_ >= MIN_WRITE_INTERVAL_MS;
  if (!poll_turn && this->want_release_) {
    this->want_release_ = false;
    this->send_(REQ_SET_POWER);
  } else if (!poll_turn && power_due) {
    this->want_power_ = false;
    this->last_power_ms_ = millis();
    this->send_(REQ_SET_POWER);
  } else if (!poll_turn && this->want_backup_) {
    this->want_backup_ = false;
    this->send_(REQ_SET_BACKUP);
  } else if (!poll_turn && this->want_backup_check_) {
    this->want_backup_check_ = false;
    this->send_(REQ_GET_BACKUP);
  } else if (this->want_data_) {
    this->want_data_ = false;
    this->send_(REQ_DATA);
  } else if (this->want_config_) {
    this->want_config_ = false;
    this->send_(REQ_GET_POWER);
  }
}

void SamduoComponent::send_(RequestKind kind) {
  const char *service = "22600";
  char params[64] = "{}";
  switch (kind) {
    case REQ_SET_POWER:
      service = "22045";
      if (this->controlling_) {
        snprintf(params, sizeof(params), "{\"power\":%" PRId32 ",\"timeoutS\":%" PRIu32 "}", -this->setpoint_,
                 this->control_timeout_s_);
      } else {  // release: short 0 W hold, then the watchdog expires
        snprintf(params, sizeof(params), "{\"power\":0,\"timeoutS\":%" PRIu32 "}", RELEASE_TIMEOUT_S);
      }
      break;
    case REQ_GET_POWER:
      service = "22046";
      break;
    case REQ_SET_BACKUP:
      service = "22013";
      snprintf(params, sizeof(params), "{\"inv_backup\":%d}", this->backup_request_ ? 1 : 0);
      break;
    case REQ_GET_BACKUP:
      service = "22023";
      break;
    default:
      break;
  }

  // Milliseconds since the epoch if the clock is set, uptime otherwise; strictly increasing (used as msgId).
  const time_t seconds = ::time(nullptr);
  uint64_t ts = seconds > 1600000000 ? uint64_t(seconds) * 1000 + millis() % 1000 : millis();
  if (ts <= this->last_ts_)
    ts = this->last_ts_ + 1;
  this->last_ts_ = ts;
  char id[24];
  snprintf(id, sizeof(id), "%llu", static_cast<unsigned long long>(ts));
  this->pending_id_ = id;

  char message[384];
  // "ack":1 is mandatory: the battery does not answer at all with "ack":0.
  snprintf(message, sizeof(message),
           "{\"header\":\"triplus/ESD/%s/thing/action/execute\",\"payload\":{\"ver\":\"1.0\",\"msgId\":\"%s\","
           "\"contentType\":\"json\",\"ts\":%s,\"sys\":{\"ack\":1,\"trace\":0},"
           "\"services\":[{\"serviceId\":\"%s\",\"params\":%s}]}}",
           this->serial_.empty() ? "0" : this->serial_.c_str(), id, id, service, params);

  ESP_LOGV(TAG, "TX %s", message);
  std::string out = this->framing_ == FRAMING_RS485 ? wrap_rs485(message, this->source_id_) : std::string(message);
  this->write_array(reinterpret_cast<const uint8_t *>(out.data()), out.size());
  this->pending_ = this->last_sent_ = kind;
  this->sent_ms_ = millis();
}

void SamduoComponent::handle_message_(const std::string &message) {
  ESP_LOGV(TAG, "RX %s", message.c_str());
  const bool parsed = json::parse_json(message, [this](JsonObject root) -> bool {
    JsonObject payload = root["payload"];
    const char *msg_id = payload["msgId"] | "";
    if (this->pending_ == REQ_NONE || this->pending_id_ != msg_id)
      return true;  // late answer to a request we gave up on

    // The battery stamps its real serial number on every answer.
    const std::string header = root["header"] | "";
    const size_t start = header.find("ESD/");
    const size_t end = start == std::string::npos ? std::string::npos : header.find('/', start + 4);
    if (end != std::string::npos) {
      const std::string sn = header.substr(start + 4, end - start - 4);
      if (!sn.empty() && sn != "0") {
        this->serial_ = sn;
        this->publish_text_(TEXT_SERIAL_NUMBER, sn);
      }
    }

    const int code = payload["code"] | 0;
    JsonObject result = payload["services"][0]["result"];
    if (code != 200 || result.isNull()) {
      ESP_LOGW(TAG, "%s failed: code %d, %s", request_name(this->pending_), code,
               payload["services"][0]["error"]["message"] | "no message");
      this->pending_ = REQ_NONE;
      return true;
    }
    const RequestKind kind = this->pending_;
    this->pending_ = REQ_NONE;
    this->failures_ = 0;
    this->set_online_(true);

    if (kind == REQ_DATA) {
      auto value = [&result](const char *key, float scale) -> float {
        JsonVariant v = result[key];
        return v.is<float>() ? v.as<float>() * scale + 0.0f : NAN;  // + 0.0f: no "-0"
      };
      const float grid_power = value("inv_gridp", -1.0f);
      this->grid_power_ = grid_power;
      this->offgrid_power_ = value("inv_offgridp", -1.0f);
      const float soc = value("bms_soc", 0.1f);
      const float state = value("inv_state", 1.0f);
      this->publish_power_sensors_();
      this->publish_sensor_(SENSOR_GRID_VOLTAGE, value("inv_gridv", 0.1f));
      this->publish_sensor_(SENSOR_OFFGRID_VOLTAGE, value("inv_offgridv", 0.1f));
      this->publish_sensor_(SENSOR_GRID_FREQUENCY, value("inv_gridf", 0.1f));
      this->publish_sensor_(SENSOR_ENERGY_CHARGED, value("inv_gridAcwh", 0.001f));
      this->publish_sensor_(SENSOR_ENERGY_DISCHARGED, value("inv_gridAdwh", 0.001f));
      this->publish_sensor_(SENSOR_SOC, soc);
      this->publish_sensor_(SENSOR_SOH, value("bms_soh", 0.1f));
      this->publish_sensor_(SENSOR_BATTERY_VOLTAGE, value("bms_vol", 0.1f));
      this->publish_sensor_(SENSOR_TEMPERATURE_1, value("inv_temp1", 0.1f));
      this->publish_sensor_(SENSOR_TEMPERATURE_2, value("inv_temp2", 0.1f));
      this->publish_sensor_(SENSOR_INVERTER_STATE, state);
      this->publish_sensor_(SENSOR_ERROR_CODE, value("inv_err1", 1.0f));

      if (!std::isnan(state)) {
        this->publish_text_(TEXT_INVERTER_STATUS,
                            state == 0 ? std::string("Normal") : "Unknown (" + to_string(int(state)) + ")");
      }
      if (!std::isnan(grid_power)) {
        this->publish_text_(TEXT_BATTERY_STATUS, grid_power > 10   ? "Charging"
                                                 : grid_power < -10 ? "Discharging"
                                                                    : "Idle");
      }
      const std::pair<const char *, TextKind> versions[] = {
          {"inv_ver", TEXT_INVERTER_VERSION}, {"bms_ver", TEXT_BMS_VERSION}, {"ems_ver", TEXT_EMS_VERSION}};
      for (const auto &version : versions) {
        if (result[version.first].is<int>())
          this->publish_text_(version.second, to_string(result[version.first].as<int>()));
      }
#ifdef USE_SWITCH
      if (this->backup_switch_ != nullptr && result["inv_backup"].is<int>() && !this->want_backup_)
        this->backup_switch_->publish_state(result["inv_backup"].as<int>() == 1);
#endif
      this->evaluate_tracking_(grid_power, soc, std::isnan(state) ? 0 : int(state));
    } else if (kind == REQ_GET_POWER) {
      // Firmware 0.0.0.236 really sends "timeLeft " with a trailing space.
      JsonVariant left = result["timeLeft"].isNull() ? result["timeLeft "] : result["timeLeft"];
      this->publish_sensor_(SENSOR_CONTROL_TIME_LEFT, left.is<float>() ? left.as<float>() : NAN);
    } else if (kind == REQ_SET_BACKUP) {
      // The echo of 22013 holds the PREVIOUS value: read it back.
      this->want_backup_check_ = true;
    } else if (kind == REQ_GET_BACKUP) {
#ifdef USE_SWITCH
      if (this->backup_switch_ != nullptr && result["inv_backup"].is<int>())
        this->backup_switch_->publish_state(result["inv_backup"].as<int>() == 1);
#endif
    }
    return true;
  });
  if (!parsed)
    ESP_LOGW(TAG, "Unparseable message (%u bytes)", static_cast<unsigned>(message.size()));
}

void SamduoComponent::handle_failure_(const char *reason) {
  const RequestKind kind = this->pending_;
  this->pending_ = REQ_NONE;
  ESP_LOGW(TAG, "%s: %s (is another client using the battery?)", request_name(kind), reason);
  if (this->failures_ < 255)
    this->failures_++;
  if (this->failures_ >= OFFLINE_AFTER_FAILURES)
    this->set_online_(false);
  // Writes are idempotent and re-sent; polls simply wait for the next interval.
  if (this->failures_ < OFFLINE_AFTER_FAILURES) {
    if (kind == REQ_SET_POWER) {
      if (this->controlling_)
        this->want_power_ = true;
      else
        this->want_release_ = true;
    } else if (kind == REQ_SET_BACKUP) {
      this->want_backup_ = true;
    }
  }
}

void SamduoComponent::set_online_(bool online) {
  if (online == this->online_)
    return;
  this->online_ = online;
  // The watchdog of the battery may have expired while it was silent: send the setpoint again.
  if (online && this->controlling_)
    this->want_power_ = true;
#ifdef USE_BINARY_SENSOR
  if (this->connected_sensor_ != nullptr)
    this->connected_sensor_->publish_state(online);
#endif
  if (!online) {
    // Do not leave stale measurements, a regulation loop would keep acting on them.
    this->grid_power_ = this->offgrid_power_ = NAN;
    for (uint8_t kind = 0; kind < SENSOR_COUNT; kind++)
      this->publish_sensor_(kind, NAN);
    this->clear_tracking_();
  }
}

void SamduoComponent::set_power_setpoint(float watts) {
  if (std::isnan(watts))
    return;
  // Clamp before converting: a huge float would overflow the integer conversion.
  const int32_t value = lroundf(clamp(watts, -float(this->max_discharge_power_), float(this->max_charge_power_)));
  if (this->controlling_ && value == this->setpoint_) {
    this->publish_setpoint_(value);
    return;  // the keepalive takes care of it
  }
  // The detector only restarts its grace period on a material change, so a PID loop does not blind it.
  const float tolerance = std::max(TRACK_TOLERANCE_W, std::abs(value) * TRACK_TOLERANCE_REL);
  if (!this->controlling_ || (value > 0) != (this->setpoint_ > 0) || (value < 0) != (this->setpoint_ < 0) ||
      std::abs(value - this->setpoint_) > tolerance) {
    this->setpoint_changed_ms_ = millis();
    this->track_streak_ = 0;
  }
  this->controlling_ = true;
  this->setpoint_ = value;
  this->want_release_ = false;
  this->want_power_ = true;
  this->publish_setpoint_(value);
}

void SamduoComponent::release_control() {
  if (!this->controlling_)
    return;
  this->controlling_ = false;
  this->setpoint_ = 0;
  this->charge_fraction_ = this->discharge_fraction_ = 0.0f;
  this->want_power_ = false;
  this->want_config_ = false;
  this->want_release_ = true;
  this->publish_setpoint_(0);
  this->publish_sensor_(SENSOR_CONTROL_TIME_LEFT, 0);
  this->clear_tracking_();
}

void SamduoComponent::set_backup(bool enabled) {
  this->backup_request_ = enabled;
  this->want_backup_ = true;
}

void SamduoComponent::set_charge_fraction(float fraction) {
  this->charge_fraction_ = clamp(fraction, 0.0f, 1.0f);
  this->set_power_setpoint(this->charge_fraction_ * this->max_charge_power_ -
                           this->discharge_fraction_ * this->max_discharge_power_);
}

void SamduoComponent::set_discharge_fraction(float fraction) {
  this->discharge_fraction_ = clamp(fraction, 0.0f, 1.0f);
  this->set_power_setpoint(this->charge_fraction_ * this->max_charge_power_ -
                           this->discharge_fraction_ * this->max_discharge_power_);
}

void SamduoComponent::evaluate_tracking_(float delivered, float soc, int inverter_state) {
  if (!this->controlling_ || std::isnan(delivered))
    return;
  const uint32_t now = millis();
  if (now - this->setpoint_changed_ms_ < TRACK_SETTLE_MS)
    return;
  const float commanded = this->setpoint_;
  if ((commanded > 0 && soc >= 99.0f) || (commanded < 0 && soc <= 5.0f) || inverter_state != 0)
    return;  // full, empty or faulted: not an ignored setpoint
  const float tolerance = std::max(TRACK_TOLERANCE_W, std::fabs(commanded) * TRACK_TOLERANCE_REL);
  const bool clamped = commanded != 0 && delivered * commanded > 0 && std::fabs(delivered) >= TRACK_CLAMP_MIN_W;
  if (std::fabs(delivered - commanded) <= tolerance || clamped) {
    this->clear_tracking_();
    return;
  }
  if (this->track_streak_ == 0)
    this->diverging_since_ = now;
  if (this->track_streak_ < 255)
    this->track_streak_++;
  if (!this->blocked_ && this->track_streak_ >= TRACK_MIN_POLLS && now - this->diverging_since_ >= TRACK_MIN_MS) {
    this->blocked_ = true;
    ESP_LOGW(TAG, "Setpoint %" PRId32 " W not followed (%.0f W): is 'HEMS Managed' on in the SAMDUO app?",
             this->setpoint_, delivered);
#ifdef USE_BINARY_SENSOR
    if (this->blocked_sensor_ != nullptr)
      this->blocked_sensor_->publish_state(true);
#endif
  }
}

void SamduoComponent::clear_tracking_() {
  this->track_streak_ = 0;
  if (!this->blocked_)
    return;
  this->blocked_ = false;
#ifdef USE_BINARY_SENSOR
  if (this->blocked_sensor_ != nullptr)
    this->blocked_sensor_->publish_state(false);
#endif
}

void SamduoComponent::publish_sensor_(uint8_t kind, float value) {
#ifdef USE_SENSOR
  if (this->sensors_[kind] != nullptr)
    this->sensors_[kind]->publish_state(value);
#endif
}

void SamduoComponent::publish_text_(uint8_t kind, const std::string &value) {
#ifdef USE_TEXT_SENSOR
  auto *s = this->text_sensors_[kind];
  if (s != nullptr && (!s->has_state() || s->state != value))
    s->publish_state(value);
#endif
}

void SamduoComponent::publish_setpoint_(float value) {
#ifdef USE_NUMBER
  if (this->power_number_ != nullptr)
    this->power_number_->publish_state(value * this->sign_() + 0.0f);  // + 0.0f: no "-0"
#endif
}

void SamduoComponent::publish_power_sensors_() {
  this->publish_sensor_(SENSOR_GRID_POWER, this->grid_power_ * this->sign_() + 0.0f);
  this->publish_sensor_(SENSOR_OFFGRID_POWER, this->offgrid_power_ * this->sign_() + 0.0f);
}

void SamduoComponent::set_samduo_sign(bool samduo_sign) {
  if (samduo_sign == this->samduo_sign_)
    return;
  this->samduo_sign_ = samduo_sign;
  // Only the display changes: the battery keeps doing the same thing.
  this->publish_setpoint_(this->setpoint_);
  if (this->online_)
    this->publish_power_sensors_();
}

void SamduoComponent::dump_config() {
  ESP_LOGCONFIG(TAG,
                "SAMDUO battery:\n"
                "  Framing: %s\n"
                "  Power sign: %s\n"
                "  Max charge / discharge: %u / %u W\n"
                "  Control timeout: %" PRIu32 " s, keepalive: %" PRIu32 " ms",
                this->framing_ == FRAMING_RS485 ? "rs485" : "json",
                this->samduo_sign_ ? "SAMDUO (+ discharge)" : "+ charge", this->max_charge_power_,
                this->max_discharge_power_, this->control_timeout_s_, this->keepalive_ms_);
  LOG_UPDATE_INTERVAL(this);
}

}  // namespace samduo
}  // namespace esphome
