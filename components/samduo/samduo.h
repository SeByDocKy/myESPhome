#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/components/uart/uart.h"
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
#ifdef USE_BUTTON
#include "esphome/components/button/button.h"
#endif
#ifdef USE_OUTPUT
#include "esphome/components/output/float_output.h"
#endif

#include <cmath>
#include <string>

#include "esphome/core/preferences.h"
#include "samduo_protocol.h"

namespace esphome {
namespace samduo {

// Order MUST match the tables in sensor/__init__.py and text_sensor/__init__.py.
enum SensorKind : uint8_t {
  SENSOR_GRID_POWER,
  SENSOR_OFFGRID_POWER,
  SENSOR_GRID_VOLTAGE,
  SENSOR_OFFGRID_VOLTAGE,
  SENSOR_GRID_FREQUENCY,
  SENSOR_ENERGY_CHARGED,
  SENSOR_ENERGY_DISCHARGED,
  SENSOR_SOC,
  SENSOR_SOH,
  SENSOR_BATTERY_VOLTAGE,
  SENSOR_TEMPERATURE_1,
  SENSOR_TEMPERATURE_2,
  SENSOR_INVERTER_STATE,
  SENSOR_ERROR_CODE,
  SENSOR_CONTROL_TIME_LEFT,
  SENSOR_COUNT,
};

enum TextKind : uint8_t {
  TEXT_SERIAL_NUMBER,
  TEXT_INVERTER_STATUS,
  TEXT_BATTERY_STATUS,
  TEXT_INVERTER_VERSION,
  TEXT_BMS_VERSION,
  TEXT_EMS_VERSION,
  TEXT_COUNT,
};

enum RequestKind : uint8_t { REQ_NONE, REQ_DATA, REQ_SET_POWER, REQ_GET_POWER, REQ_SET_BACKUP, REQ_GET_BACKUP };

// Internally every power is positive = charging, negative = discharging; the device uses the opposite and values are
// negated on the wire. Entities follow the internal convention unless the `samduo_sign` switch is on.
class SamduoComponent : public PollingComponent, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void set_framing(Framing framing) {
    this->framing_ = framing;
    this->parser_.set_framing(framing);
  }
  void set_source_id(uint8_t id) { this->source_id_ = id; }
  void set_serial(const std::string &sn) { this->serial_ = sn; }
  void set_max_charge_power(uint16_t w) { this->max_charge_power_ = w; }
  void set_max_discharge_power(uint16_t w) { this->max_discharge_power_ = w; }
  void set_control_timeout(uint32_t ms) { this->control_timeout_s_ = ms / 1000; }
  void set_keepalive_interval(uint32_t ms) { this->keepalive_ms_ = ms; }

#ifdef USE_SENSOR
  void set_sensor(uint8_t kind, sensor::Sensor *s) { this->sensors_[kind] = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_text_sensor(uint8_t kind, text_sensor::TextSensor *s) { this->text_sensors_[kind] = s; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_connected_binary_sensor(binary_sensor::BinarySensor *s) { this->connected_sensor_ = s; }
  void set_blocked_binary_sensor(binary_sensor::BinarySensor *s) { this->blocked_sensor_ = s; }
#endif
#ifdef USE_NUMBER
  void set_power_number(number::Number *n) { this->power_number_ = n; }
#endif
#ifdef USE_SWITCH
  void set_backup_switch(switch_::Switch *s) { this->backup_switch_ = s; }
  void set_samduo_sign_switch(switch_::Switch *s) { this->samduo_sign_switch_ = s; }
#endif

  // Signed setpoint in W (+ charge, - discharge), clamped to the configured limits.
  void set_power_setpoint(float watts);
  // Value written to the number entity, in the convention currently selected for the entities.
  void set_entity_power_setpoint(float watts) { this->set_power_setpoint(watts * this->sign_()); }
  // true: entities use the SAMDUO convention (positive = discharging).
  void set_samduo_sign(bool samduo_sign);
  void release_control();
  void set_backup(bool enabled);
  // Fractions 0..1 of the max charge / discharge power; the request is (charge - discharge).
  void set_charge_fraction(float fraction);
  void set_discharge_fraction(float fraction);

 protected:
  void send_next_();
  void send_(RequestKind kind);
  void handle_message_(const std::string &message);
  void handle_failure_(const char *reason);
  void set_online_(bool online);
  void publish_sensor_(uint8_t kind, float value);
  void publish_text_(uint8_t kind, const std::string &value);
  void publish_setpoint_(float value);
  void publish_power_sensors_();
  float sign_() const { return this->samduo_sign_ ? -1.0f : 1.0f; }
  void evaluate_tracking_(float delivered, float soc, int inverter_state);
  void clear_tracking_();

  Framing framing_{FRAMING_JSON};
  FrameParser parser_;
  std::string serial_;
  uint8_t source_id_{2};
  uint16_t max_charge_power_{800};
  uint16_t max_discharge_power_{800};
  uint32_t control_timeout_s_{90};
  uint32_t keepalive_ms_{30000};

  // request in flight
  RequestKind pending_{REQ_NONE};
  RequestKind last_sent_{REQ_NONE};
  std::string pending_id_;
  uint32_t sent_ms_{0};
  uint64_t last_ts_{0};

  // work queue (one flag per request kind, the latest value wins)
  bool want_data_{false};
  bool want_config_{false};
  bool want_power_{false};
  bool want_backup_{false};
  bool want_backup_check_{false};
  bool want_release_{false};

  // control state
  bool controlling_{false};
  int32_t setpoint_{0};  // internal sign: + charge
  bool samduo_sign_{false};
  float grid_power_{NAN};  // internal sign
  float offgrid_power_{NAN};
  bool backup_request_{false};
  uint32_t last_power_ms_{0};
  float charge_fraction_{0.0f};
  float discharge_fraction_{0.0f};

  // link state
  bool link_up_{false};
  bool online_{false};
  uint8_t failures_{0};

  // detection of an ignored setpoint ("HEMS Managed" left on in the app)
  bool blocked_{false};
  uint8_t track_streak_{0};
  uint32_t diverging_since_{0};
  uint32_t setpoint_changed_ms_{0};

#ifdef USE_SENSOR
  sensor::Sensor *sensors_[SENSOR_COUNT]{};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *text_sensors_[TEXT_COUNT]{};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *connected_sensor_{nullptr};
  binary_sensor::BinarySensor *blocked_sensor_{nullptr};
#endif
#ifdef USE_NUMBER
  number::Number *power_number_{nullptr};
#endif
#ifdef USE_SWITCH
  switch_::Switch *backup_switch_{nullptr};
  switch_::Switch *samduo_sign_switch_{nullptr};
#endif
};

#ifdef USE_NUMBER
class SamduoPowerNumber : public number::Number, public Parented<SamduoComponent> {
 protected:
  void control(float value) override { this->parent_->set_entity_power_setpoint(value); }
};
#endif

#ifdef USE_SWITCH
// Not a Component: no restore mode, nothing is written to the battery at boot.
class SamduoBackupSwitch : public switch_::Switch, public Parented<SamduoComponent> {
 protected:
  void write_state(bool state) override { this->parent_->set_backup(state); }
};

// Local setting, nothing is sent to the battery. The state is restored from flash at boot.
class SamduoSignSwitch : public switch_::Switch, public Parented<SamduoComponent> {
 protected:
  void write_state(bool state) override {
    this->parent_->set_samduo_sign(state);
    this->publish_state(state);
    global_preferences->sync();  // do not lose it if power is cut before the periodic flash write
  }
};
#endif

#ifdef USE_BUTTON
class SamduoReleaseButton : public button::Button, public Parented<SamduoComponent> {
 protected:
  void press_action() override { this->parent_->release_control(); }
};
#endif

#ifdef USE_OUTPUT
class SamduoChargeOutput : public output::FloatOutput, public Parented<SamduoComponent> {
 protected:
  void write_state(float state) override { this->parent_->set_charge_fraction(state); }
};

class SamduoDischargeOutput : public output::FloatOutput, public Parented<SamduoComponent> {
 protected:
  void write_state(float state) override { this->parent_->set_discharge_fraction(state); }
};
#endif

}  // namespace samduo
}  // namespace esphome
