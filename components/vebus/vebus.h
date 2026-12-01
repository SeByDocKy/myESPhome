#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"

#ifdef USE_ESP32

#include "esphome/components/uart/uart_component_esp_idf.h"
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
#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_BUTTON
#include "esphome/components/button/button.h"
#endif

#include <driver/uart.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>

#include "vebus_engine.h"

namespace esphome {
namespace vebus {

struct RawFrame {
  bool tx;
  uint8_t len;
  uint8_t data[MAX_FRAME];
};

class VEBusComponent : public PollingComponent {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  // Runs before the uart component deletes the driver (lower setup priority)
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_uart(uart::IDFUARTComponent *uart) { this->uart_ = uart; }
  void set_tx_pin(int pin) { this->tx_pin_ = pin; }
  void set_flow_control_pin(int pin) { this->flow_control_pin_ = pin; }
  void set_shutdown_pin(int pin) { this->shutdown_pin_ = pin; }
  void set_power_pin(int pin) { this->power_pin_ = pin; }
  void set_log_raw_frames(bool value) { this->log_raw_frames_ = value; }
  void set_invert_dc_current(bool value) { this->invert_dc_current_ = value; }
  void set_listen_only(bool value) { this->listen_only_ = value; }
  void set_tx_delay_us(uint32_t value) { this->tx_delay_us_ = value; }
  void set_ess_timeout_ms(uint32_t value) { this->ess_timeout_ms_ = value; }
  void set_invert_ess_setpoint(bool value) { this->invert_ess_setpoint_ = value; }

  // Commands of the control entities. They return false when the command is refused.
  bool is_listen_only() const { return this->listen_only_; }
  void set_tx_enabled(bool enabled);
  bool set_ess_setpoint(float watts);  // positive: charge (take from AC input)
  bool set_ac_input_current_limit(float amps);
  bool set_mode(size_t index);  // 0 on, 1 charger only, 2 inverter only, 3 off
  bool force_charge_state(uint8_t action);
  bool set_ess_flag(uint8_t bit, bool state);

#ifdef USE_SENSOR
  SUB_SENSOR(dc_current)
  SUB_SENSOR(temperature)
  SUB_SENSOR(ac_input_limit_min)
  SUB_SENSOR(ac_input_limit_max)
  SUB_SENSOR(ac_input_limit_actual)
  SUB_SENSOR(frames_received)
  SUB_SENSOR(checksum_errors)
  SUB_SENSOR(response_timeouts)
  SUB_SENSOR(ac_input_voltage)
  SUB_SENSOR(ac_input_current)
  SUB_SENSOR(ac_input_frequency)
  SUB_SENSOR(ac_input_power)
  SUB_SENSOR(ac_output_voltage)
  SUB_SENSOR(ac_output_current)
  SUB_SENSOR(ac_output_frequency)
  SUB_SENSOR(ac_output_power)
  SUB_SENSOR(battery_voltage)
  SUB_SENSOR(battery_current)
  SUB_SENSOR(battery_power)
  SUB_SENSOR(battery_ripple_voltage)
  SUB_SENSOR(state_of_charge)
  SUB_SENSOR(inverter_power)
#endif
#ifdef USE_BINARY_SENSOR
  SUB_BINARY_SENSOR(sync)
  SUB_BINARY_SENSOR(mains_on)
  SUB_BINARY_SENSOR(inverter_on)
  SUB_BINARY_SENSOR(bulk)
  SUB_BINARY_SENSOR(absorption)
  SUB_BINARY_SENSOR(float)
  SUB_BINARY_SENSOR(overload)
  SUB_BINARY_SENSOR(low_battery)
  SUB_BINARY_SENSOR(over_temperature)
  SUB_BINARY_SENSOR(virtual_switch)
  SUB_BINARY_SENSOR(ignore_ac_input)
  SUB_BINARY_SENSOR(relay)
  SUB_BINARY_SENSOR(ess_assistant)
#endif
#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(device_state)
  SUB_TEXT_SENSOR(firmware_version)
#endif
#ifdef USE_NUMBER
  SUB_NUMBER(ess_setpoint)
  SUB_NUMBER(ac_input_current_limit)
#endif
#ifdef USE_SELECT
  SUB_SELECT(mode)
#endif
#ifdef USE_SWITCH
  SUB_SWITCH(tx_enable)
  SUB_SWITCH(ess_disable_charge)
  SUB_SWITCH(ess_disable_feed_in)
#endif
#ifdef USE_BUTTON
  SUB_BUTTON(force_absorption)
  SUB_BUTTON(force_float)
#endif

 protected:
  static void rx_task_(void *arg);
  void receive_();
  void transmit_slot_(int64_t sync_us, uint8_t frame_nr);
  void send_(uint8_t frame_nr);
  void queue_raw_(const uint8_t *data, size_t len, bool tx);
  EngineConfig engine_config_();
  bool tx_allowed_() const;
  bool can_command_(const char *what) const;
  void publish_readings_(const Values &values);

  int tx_pin_{-1};
  int flow_control_pin_{-1};
  int shutdown_pin_{-1};
  int power_pin_{-1};
  bool log_raw_frames_{false};
  bool invert_dc_current_{false};
  bool listen_only_{true};
  bool invert_ess_setpoint_{false};
  uint32_t tx_delay_us_{8000};
  uint32_t ess_timeout_ms_{60000};

  uart::IDFUARTComponent *uart_{nullptr};
  uart_port_t uart_num_{UART_NUM_MAX};
  TaskHandle_t task_{nullptr};
  QueueHandle_t raw_queue_{nullptr};
  SemaphoreHandle_t engine_mutex_{nullptr};
  Engine engine_;  // protected by engine_mutex_
  FrameParser parser_;  // used by the RX task only

  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  BusData data_;  // protected by lock_
  uint32_t last_sync_ms_{0};
  bool sync_seen_{false};
  bool was_synced_{false};
  std::atomic<uint32_t> frames_received_{0};
  std::atomic<uint32_t> checksum_errors_{0};
  std::atomic<uint32_t> raw_dropped_{0};
  std::atomic<uint32_t> missed_slots_{0};
  std::atomic<uint32_t> last_loop_ms_{0};
  std::atomic<bool> tx_enabled_{true};
  std::atomic<bool> ess_cleared_{false};
  std::atomic<bool> stop_task_{false};
  std::atomic<bool> task_stopped_{false};

  // Main loop only
  uint32_t published_ram_{0};
  bool state_published_{false};
  bool ac_limit_published_{false};
  bool ess_reported_{false};
  uint32_t reported_errors_{0};
  uint8_t last_state_{0};
  uint8_t last_substate_{0};
  uint32_t last_version_{0};
};

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
