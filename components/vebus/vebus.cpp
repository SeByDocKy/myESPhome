#include "vebus.h"

#ifdef USE_ESP32

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#include <driver/gpio.h>

#include <cmath>

namespace esphome {
namespace vebus {

static const char *const TAG = "vebus";

static constexpr int BAUD_RATE = 256000;
static constexpr int RX_BUFFER_SIZE = 2048;
static constexpr uint32_t SYNC_TIMEOUT_MS = 1000;
static constexpr UBaseType_t RAW_QUEUE_LENGTH = 16;

static void set_output(int pin, int level) {
  if (pin < 0)
    return;
  const auto gpio = static_cast<gpio_num_t>(pin);
  gpio_reset_pin(gpio);
  gpio_set_level(gpio, level);
  gpio_set_direction(gpio, GPIO_MODE_OUTPUT);
}

void VEBusComponent::setup() {
  // Listen-only guarantee: TX is never routed to the UART. It is a plain GPIO held
  // high, which keeps the driver of an auto-direction transceiver disabled. Transceivers with a
  // DE input are held in reception by flow_control_pin.
  set_output(this->shutdown_pin_, 0);
  set_output(this->tx_pin_, 1);
  set_output(this->flow_control_pin_, 0);  // DE low: driver off, /RE low: receiver on
  set_output(this->power_pin_, 1);

  // Take the highest free UART, ESPHome "uart:" buses are allocated from the lowest
  for (int i = UART_NUM_MAX - 1; i > 0; i--) {
    if (!uart_is_driver_installed(static_cast<uart_port_t>(i))) {
      this->uart_num_ = static_cast<uart_port_t>(i);
      break;
    }
  }
  if (this->uart_num_ == UART_NUM_MAX) {
    ESP_LOGE(TAG, "No free UART");
    this->mark_failed();
    return;
  }

  uart_config_t config{};
  config.baud_rate = BAUD_RATE;
  config.data_bits = UART_DATA_8_BITS;
  config.parity = UART_PARITY_DISABLE;
  config.stop_bits = UART_STOP_BITS_1;
  config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  config.source_clk = UART_SCLK_DEFAULT;

  esp_err_t err = uart_driver_install(this->uart_num_, RX_BUFFER_SIZE, 0, 0, nullptr, 0);
  if (err == ESP_OK)
    err = uart_param_config(this->uart_num_, &config);
  if (err == ESP_OK)
    err = uart_set_pin(this->uart_num_, UART_PIN_NO_CHANGE, this->rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "UART setup failed: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }

  set_output(this->shutdown_pin_, 1);

  if (this->log_raw_frames_)
    this->raw_queue_ = xQueueCreate(RAW_QUEUE_LENGTH, sizeof(RawFrame));

  if (xTaskCreate(rx_task_, "vebus_rx", 4096, this, 5, &this->task_) != pdPASS) {
    ESP_LOGE(TAG, "Cannot create the RX task");
    this->mark_failed();
  }
}

void VEBusComponent::rx_task_(void *arg) { static_cast<VEBusComponent *>(arg)->receive_(); }

void VEBusComponent::receive_() {
  uint8_t buffer[128];
  BusData data;
  uint32_t last_sync = millis();
  while (true) {
    const int count = uart_read_bytes(this->uart_num_, buffer, sizeof(buffer), pdMS_TO_TICKS(5));
    // After a silent bus, start again from empty data so that old values do not come back
    if (millis() - last_sync >= SYNC_TIMEOUT_MS) {
      data = BusData{};
      last_sync = millis();
    }
    for (int i = 0; i < count; i++) {
      const FrameType type = this->parser_.feed(buffer[i], data);
      if (type == FrameType::INCOMPLETE || type == FrameType::INVALID)
        continue;
      if (type == FrameType::BAD_CHECKSUM) {
        this->checksum_errors_++;
      } else {
        this->frames_received_++;
        portENTER_CRITICAL(&this->lock_);
        if (type == FrameType::SYNC) {
          last_sync = millis();
          this->last_sync_ms_ = millis();
          this->sync_seen_ = true;
        } else if (type == FrameType::LEDS || type == FrameType::CHARGER) {
          this->data_ = data;
        }
        portEXIT_CRITICAL(&this->lock_);
      }
      // Sync frames (50 per second) are left out of the raw log
      if (this->raw_queue_ != nullptr && type != FrameType::SYNC) {
        RawFrame raw;
        raw.len = this->parser_.length();
        memcpy(raw.data, this->parser_.raw(), raw.len);
        if (xQueueSend(this->raw_queue_, &raw, 0) != pdTRUE)
          this->raw_dropped_++;
      }
    }
  }
}

void VEBusComponent::loop() {
  // Logging is done here, never from the RX task. A few frames per loop at most.
  RawFrame raw;
  for (int i = 0; i < 4 && this->raw_queue_ != nullptr && xQueueReceive(this->raw_queue_, &raw, 0) == pdTRUE; i++) {
    char hex[format_hex_pretty_size(MAX_FRAME)];
    ESP_LOGD(TAG, "RX %s", format_hex_pretty_to(hex, raw.data, raw.len, ' '));
  }
}

void VEBusComponent::update() {
  portENTER_CRITICAL(&this->lock_);
  const BusData data = this->data_;
  const bool synced = this->sync_seen_ && millis() - this->last_sync_ms_ < SYNC_TIMEOUT_MS;
  // Forget old values once the bus goes silent
  if (!synced && this->was_synced_)
    this->data_ = BusData{};
  portEXIT_CRITICAL(&this->lock_);

  const bool lost = !synced && this->was_synced_;
  this->was_synced_ = synced;

  if (this->raw_queue_ != nullptr && this->raw_dropped_ > 0)
    ESP_LOGD(TAG, "Raw frames not logged: %u", static_cast<unsigned>(this->raw_dropped_.exchange(0)));

#ifdef USE_BINARY_SENSOR
  if (this->sync_binary_sensor_ != nullptr)
    this->sync_binary_sensor_->publish_state(synced);
  if (lost) {
    for (auto *sensor : {this->mains_on_binary_sensor_, this->inverter_on_binary_sensor_, this->bulk_binary_sensor_,
                         this->absorption_binary_sensor_, this->float_binary_sensor_, this->overload_binary_sensor_,
                         this->low_battery_binary_sensor_, this->over_temperature_binary_sensor_}) {
      if (sensor != nullptr)
        sensor->invalidate_state();
    }
  } else if (synced && data.has_leds) {
    // A blinking LED counts as active
    const uint8_t leds = data.led_on | data.led_blink;
    auto publish = [leds](binary_sensor::BinarySensor *sensor, uint8_t mask) {
      if (sensor != nullptr)
        sensor->publish_state((leds & mask) != 0);
    };
    publish(this->mains_on_binary_sensor_, LED_MAINS);
    publish(this->inverter_on_binary_sensor_, LED_INVERTER);
    publish(this->bulk_binary_sensor_, LED_BULK);
    publish(this->absorption_binary_sensor_, LED_ABSORPTION);
    publish(this->float_binary_sensor_, LED_FLOAT);
    publish(this->overload_binary_sensor_, LED_OVERLOAD);
    publish(this->low_battery_binary_sensor_, LED_LOW_BATTERY);
    publish(this->over_temperature_binary_sensor_, LED_TEMPERATURE);
  }
#endif

#ifdef USE_SENSOR
  auto publish_value = [](sensor::Sensor *sensor, float value) {
    if (sensor != nullptr)
      sensor->publish_state(value);
  };
  publish_value(this->frames_received_sensor_, this->frames_received_);
  publish_value(this->checksum_errors_sensor_, this->checksum_errors_);
  if (lost) {
    for (auto *sensor : {this->dc_current_sensor_, this->temperature_sensor_, this->ac_input_limit_min_sensor_,
                         this->ac_input_limit_max_sensor_, this->ac_input_limit_actual_sensor_}) {
      publish_value(sensor, NAN);
    }
  } else if (synced) {
    if (data.has_charger)
      publish_value(this->dc_current_sensor_, this->invert_dc_current_ ? -data.dc_current : data.dc_current);
    if (data.has_temperature)
      publish_value(this->temperature_sensor_, data.temperature);
    if (data.has_leds) {
      publish_value(this->ac_input_limit_min_sensor_, data.ac_limit_min);
      publish_value(this->ac_input_limit_max_sensor_, data.ac_limit_max);
      publish_value(this->ac_input_limit_actual_sensor_, data.ac_limit_actual);
    }
  }
#endif
}

void VEBusComponent::dump_config() {
  ESP_LOGCONFIG(TAG,
                "VE.Bus (listen-only):\n"
                "  UART: %d, %d baud\n"
                "  RX pin: %d\n"
                "  TX pin: %d (held high)\n"
                "  /RE pin: %d, /SHDN pin: %d, power pin: %d\n"
                "  Raw frame log: %s\n"
                "  Invert DC current: %s",
                static_cast<int>(this->uart_num_), BAUD_RATE, this->rx_pin_, this->tx_pin_, this->flow_control_pin_,
                this->shutdown_pin_, this->power_pin_, YESNO(this->log_raw_frames_), YESNO(this->invert_dc_current_));
  LOG_UPDATE_INTERVAL(this);
#ifdef USE_SENSOR
  LOG_SENSOR("  ", "DC current", this->dc_current_sensor_);
  LOG_SENSOR("  ", "Temperature", this->temperature_sensor_);
  LOG_SENSOR("  ", "AC input limit min", this->ac_input_limit_min_sensor_);
  LOG_SENSOR("  ", "AC input limit max", this->ac_input_limit_max_sensor_);
  LOG_SENSOR("  ", "AC input limit actual", this->ac_input_limit_actual_sensor_);
  LOG_SENSOR("  ", "Frames received", this->frames_received_sensor_);
  LOG_SENSOR("  ", "Checksum errors", this->checksum_errors_sensor_);
#endif
#ifdef USE_BINARY_SENSOR
  LOG_BINARY_SENSOR("  ", "Sync", this->sync_binary_sensor_);
#endif
}

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
