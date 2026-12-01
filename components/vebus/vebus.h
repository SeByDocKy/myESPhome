#pragma once

#include "esphome/core/component.h"
#include "esphome/core/defines.h"

#ifdef USE_ESP32

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif

#include <driver/uart.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>

#include "vebus_proto.h"

namespace esphome {
namespace vebus {

struct RawFrame {
  uint8_t len;
  uint8_t data[MAX_FRAME];
};

class VEBusComponent : public PollingComponent {
 public:
  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  void set_tx_pin(int pin) { this->tx_pin_ = pin; }
  void set_rx_pin(int pin) { this->rx_pin_ = pin; }
  void set_flow_control_pin(int pin) { this->flow_control_pin_ = pin; }
  void set_shutdown_pin(int pin) { this->shutdown_pin_ = pin; }
  void set_power_pin(int pin) { this->power_pin_ = pin; }
  void set_log_raw_frames(bool value) { this->log_raw_frames_ = value; }
  void set_invert_dc_current(bool value) { this->invert_dc_current_ = value; }

#ifdef USE_SENSOR
  SUB_SENSOR(dc_current)
  SUB_SENSOR(temperature)
  SUB_SENSOR(ac_input_limit_min)
  SUB_SENSOR(ac_input_limit_max)
  SUB_SENSOR(ac_input_limit_actual)
  SUB_SENSOR(frames_received)
  SUB_SENSOR(checksum_errors)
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
#endif

 protected:
  static void rx_task_(void *arg);
  void receive_();

  int tx_pin_{-1};
  int rx_pin_{-1};
  int flow_control_pin_{-1};
  int shutdown_pin_{-1};
  int power_pin_{-1};
  bool log_raw_frames_{false};
  bool invert_dc_current_{false};

  uart_port_t uart_num_{UART_NUM_MAX};
  TaskHandle_t task_{nullptr};
  QueueHandle_t raw_queue_{nullptr};
  FrameParser parser_;  // used by the RX task only

  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  BusData data_;  // protected by lock_
  uint32_t last_sync_ms_{0};
  bool sync_seen_{false};
  bool was_synced_{false};
  std::atomic<uint32_t> frames_received_{0};
  std::atomic<uint32_t> checksum_errors_{0};
  std::atomic<uint32_t> raw_dropped_{0};
};

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
