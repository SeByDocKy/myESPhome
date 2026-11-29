#pragma once

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_NUMBER
#include "esphome/components/number/number.h"
#endif
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif

#include <cmath>
#include <deque>
#include <string>
#include <vector>

#include "esphome/components/json/json_util.h"
#include "esphome/components/mqtt_broker/mqtt_broker_component.h"

namespace esphome::hibattery {

static constexpr uint8_t MAX_INDEX = 4;  // PV inputs and battery packs

/// Every numeric value the hub can decode. The names are used by sensor/__init__.py.
enum class SensorKind : uint8_t {
  RSSI,
  // PV
  PV_POWER, PV_ENERGY_TODAY, PV_CHANNEL_POWER,
  // battery
  BATTERY_SOC, BATTERY_POWER, BATTERY_VOLTAGE, BATTERY_CURRENT, BATTERY_DC_POWER, BATTERY_TEMPERATURE,
  BATTERY_PACK_COUNT, PACK_SOC, PACK_TEMPERATURE,
  // grid-tied port
  GRID_VOLTAGE, GRID_CURRENT, GRID_FREQUENCY, GRID_POWER, GRID_REACTIVE_POWER, GRID_ENERGY_IN_TODAY,
  GRID_ENERGY_OUT_TODAY, GRID_ENERGY_IN_TOTAL, GRID_ENERGY_OUT_TOTAL,
  // off-grid (EPS) port
  EPS_VOLTAGE, EPS_CURRENT, EPS_FREQUENCY, EPS_POWER, EPS_REACTIVE_POWER, EPS_ENERGY_IN_TODAY,
  EPS_ENERGY_OUT_TODAY, EPS_ENERGY_IN_TOTAL, EPS_ENERGY_OUT_TOTAL,
  // inverter port
  INVERTER_VOLTAGE, INVERTER_CURRENT, INVERTER_POWER, INVERTER_REACTIVE_POWER, INVERTER_ENERGY_IN_TODAY,
  INVERTER_ENERGY_OUT_TODAY, INVERTER_ENERGY_IN_TOTAL, INVERTER_ENERGY_OUT_TOTAL,
  // whole system (master / standalone unit)
  SYSTEM_SOC, SYSTEM_PV_POWER, SYSTEM_PV2_POWER, SYSTEM_PLUG_POWER, SYSTEM_BATTERY_POWER, SYSTEM_GRID_POWER,
  SYSTEM_LOAD_POWER, SYSTEM_SMART_PLUG_POWER, SYSTEM_EPS_POWER, SYSTEM_PV2_ENERGY_TODAY,
  SYSTEM_CHARGE_ENERGY_TODAY, SYSTEM_DISCHARGE_ENERGY_TODAY, SYSTEM_PLUG_OUTPUT_ENERGY_TODAY,
  SYSTEM_PLUG_INPUT_ENERGY_TODAY, SYSTEM_EPS_INPUT_ENERGY_TODAY, SYSTEM_EPS_OUTPUT_ENERGY_TODAY,
  COUNT,
};

enum class BinaryKind : uint8_t { ONLINE, CLIENT_CONNECTED, HEATING, SYSTEM_HEATING, POWER_CONTROL_ACTIVE, COUNT };
enum class TextKind : uint8_t { BATTERY_STATUS, EMS_MODE, TOU_RESULT, TOU_PLAN_READBACK, COUNT };
enum class NumberKind : uint8_t { POWER_SETPOINT, MAX_OUTPUT_POWER };
enum class SelectKind : uint8_t { EMS_MODE, TOU_PLAN };
enum class OutputKind : uint8_t { DISCHARGE_POWER, CHARGE_POWER, MAX_OUTPUT_POWER };

/// One slot of a day plan. `start` / `end` are quarter-of-hour indexes (0..96).
struct TouSlot {
  uint8_t mode;  // 1 forced charge, 2 PV charge, 4 self-consumption
  uint8_t start;
  uint8_t end;
  uint8_t soc;
  uint16_t power;
};

struct TouPlan {
  std::string name;
  std::vector<TouSlot> slots;
};

class HiBatteryHub : public Component, public mqtt_broker::MessageSink {
 public:
  // ---- configuration (generated code) -----------------------------------------------------------------------
  void set_mqtt_broker(mqtt_broker::MqttBrokerComponent *broker) { this->broker_ = broker; }
  void set_device_id(const std::string &id) { this->device_id_ = id; }
  void set_topic_prefix(const std::string &prefix) { this->prefix_ = prefix; }
  void set_setpoint_refresh(uint32_t ms) { this->refresh_ms_ = ms; }
  void set_offline_timeout(uint32_t ms) { this->offline_timeout_ms_ = ms; }
  void set_max_power(float watts) { this->max_power_ = watts; }
  void add_tou_plan(const std::string &name) { this->plans_.push_back({name, {}}); }
  void add_tou_slot(uint8_t plan, uint8_t mode, uint8_t start, uint8_t end, uint8_t soc, uint16_t power) {
    if (plan < this->plans_.size())
      this->plans_[plan].slots.push_back({mode, start, end, soc, power});
  }

  // ---- entity registration (generated code) -----------------------------------------------------------------
#ifdef USE_SENSOR
  void add_sensor(SensorKind kind, uint8_t index, sensor::Sensor *s) { this->sensors_.push_back({s, kind, index}); }
#endif
#ifdef USE_BINARY_SENSOR
  void add_binary_sensor(BinaryKind kind, binary_sensor::BinarySensor *s) { this->binaries_.push_back({s, kind}); }
#endif
#ifdef USE_TEXT_SENSOR
  void add_text_sensor(TextKind kind, text_sensor::TextSensor *s) { this->texts_.push_back({s, kind}); }
#endif
#ifdef USE_NUMBER
  void set_number(NumberKind kind, number::Number *n) {
    (kind == NumberKind::POWER_SETPOINT ? this->setpoint_number_ : this->max_output_number_) = n;
  }
#endif
#ifdef USE_SELECT
  void set_select(SelectKind kind, select::Select *s) {
    (kind == SelectKind::EMS_MODE ? this->ems_select_ : this->tou_select_) = s;
  }
#endif
  const std::vector<TouPlan> &tou_plans() const { return this->plans_; }

  // ---- commands ---------------------------------------------------------------------------------------------
  /// Watts, positive = charge, negative = discharge. Switches to mqtt_ctrl and keeps repeating the value.
  bool set_power_setpoint(float watts);
  /// Stop repeating the setpoint and give the control back to the battery ("general" mode).
  bool release_control();
  bool set_ems_mode(const std::string &mode);
  bool set_max_output_power(float watts);
  /// From the float outputs, level 0..1. discharge_power and charge_power are netted into one setpoint.
  void set_output_level(OutputKind kind, float level);
  bool reboot();
  /// Send plan `index` of `tou_plans:` as day plan 1, applied to the whole week.
  bool send_tou_plan(size_t index);
  bool send_selected_tou_plan();
  bool send_tou_day_plan(int day_index, const std::string &slots_json);
  bool send_tou_week_plan(const std::string &week_json);
  bool read_tou_plan(const std::string &day = "Mon");

  // ---- Component --------------------------------------------------------------------------------------------
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  // ---- MessageSink (run from the broker's loop: never publish from here) ------------------------------------
  void on_message(const std::string &topic, const uint8_t *payload, size_t len) override;
  void on_clients_changed(size_t connected) override;

 protected:
  /// One step of a TOU exchange: publish, then (optionally) wait for the answer on `reply`.
  struct TouStep {
    std::string topic;
    std::string payload;
    std::string reply;  // empty: no answer expected, just wait TOU_SETTLE_MS
  };

  std::string sensor_topic_(const char *suffix) const;
  bool publish_(const std::string &topic, const std::string &payload);
  bool publish_ems_(const char *mode);
  bool publish_setpoint_();
  bool apply_setpoint_(float watts);
  void lock_outputs_();
  void stop_control_(const char *reason);
  bool tou_busy_() const { return this->tou_waiting_ || !this->tou_queue_.empty(); }
  bool start_tou_(std::deque<TouStep> steps);
  void tou_loop_(uint32_t now);
  void tou_finish_(const std::string &result);

  void handle_quick_(JsonObject root);
  void handle_device_(JsonObject root);
  void handle_system_(JsonObject root);
  void handle_tou_reply_(const std::string &suffix, JsonObject root);
  void handle_power_config_(JsonObject root);

  void set_value_(SensorKind kind, float value, uint8_t index = 0);
  void set_from_(JsonObject obj, const char *key, SensorKind kind, uint8_t index = 0, float factor = 1.0f);
  void set_binary_(BinaryKind kind, bool value);
  void set_text_(TextKind kind, const std::string &value);
  void publish_ems_state_(const std::string &mode);
  void go_offline_();

  mqtt_broker::MqttBrokerComponent *broker_{nullptr};
  std::string device_id_;
  std::string prefix_{"homeassistant"};
  uint32_t refresh_ms_{10000};
  uint32_t offline_timeout_ms_{30000};
  float max_power_{2500};
  float min_setpoint_{-2500};  // component convention (negative = discharge)
  float max_setpoint_{2500};
  std::vector<TouPlan> plans_;
  size_t selected_plan_{0};

  bool online_{false};
  uint32_t last_rx_ms_{0};
  bool ever_received_{false};
  uint32_t start_ms_{0};
  bool hint_logged_{false};
  std::string other_id_;

  // power control lease
  bool control_active_{false};
  bool setpoint_pending_{false};
  float setpoint_{0};
  uint32_t last_setpoint_ms_{0};
  uint32_t last_mode_cmd_ms_{0};
  std::string ems_mode_;  // last mode commanded or reported

  // float outputs
  float discharge_level_{0};
  float charge_level_{0};
  bool outputs_locked_{false};  // the user took the control back: a running regulation loop must not retake it
  float max_output_wanted_{NAN};
  float max_output_sent_{NAN};
  uint32_t last_max_output_ms_{0};

  // TOU exchange
  std::deque<TouStep> tou_queue_;
  bool tou_waiting_{false};
  std::string tou_reply_;
  uint32_t tou_sent_ms_{0};

#ifdef USE_SENSOR
  struct SensorEntry {
    sensor::Sensor *entity;
    SensorKind kind;
    uint8_t index;
  };
  std::vector<SensorEntry> sensors_;
#endif
#ifdef USE_BINARY_SENSOR
  struct BinaryEntry {
    binary_sensor::BinarySensor *entity;
    BinaryKind kind;
  };
  std::vector<BinaryEntry> binaries_;
#endif
#ifdef USE_TEXT_SENSOR
  struct TextEntry {
    text_sensor::TextSensor *entity;
    TextKind kind;
  };
  std::vector<TextEntry> texts_;
#endif
#ifdef USE_NUMBER
  number::Number *setpoint_number_{nullptr};
  number::Number *max_output_number_{nullptr};
#endif
#ifdef USE_SELECT
  select::Select *ems_select_{nullptr};
  select::Select *tou_select_{nullptr};
#endif
};

template<typename... Ts> class SendTouDayPlanAction : public Action<Ts...>, public Parented<HiBatteryHub> {
 public:
  TEMPLATABLE_VALUE(int, day_index)
  TEMPLATABLE_VALUE(std::string, payload)
  void play(const Ts &...x) override {
    this->parent_->send_tou_day_plan(this->day_index_.value(x...), this->payload_.value(x...));
  }
};

template<typename... Ts> class SendTouWeekPlanAction : public Action<Ts...>, public Parented<HiBatteryHub> {
 public:
  TEMPLATABLE_VALUE(std::string, payload)
  void play(const Ts &...x) override { this->parent_->send_tou_week_plan(this->payload_.value(x...)); }
};

}  // namespace esphome::hibattery
