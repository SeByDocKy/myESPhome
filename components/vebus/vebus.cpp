#include "vebus.h"

#ifdef USE_ESP32

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>

#include <cmath>

namespace esphome {
namespace vebus {

static const char *const TAG = "vebus";

static constexpr int BAUD_RATE = 256000;
static constexpr int RX_BUFFER_SIZE = 2048;
static constexpr uint32_t SYNC_TIMEOUT_MS = 1000;
static constexpr UBaseType_t RAW_QUEUE_LENGTH = 16;
static constexpr int UART_EVENT_QUEUE_LENGTH = 32;
// A frame is sent between tx_delay and tx_delay + TX_WINDOW_US after a sync frame, or not at all
static constexpr int64_t TX_WINDOW_US = 1500;
// Highest accepted difference between two sync periods: more means that the sync was handled late
static constexpr int64_t SYNC_JITTER_US = 1000;
// No transmission when the main loop is stuck (OTA update, crash of another component)
static constexpr uint32_t LOOP_TIMEOUT_MS = 2000;

static const char *const MODE_NAMES[] = {"on", "charger_only", "inverter_only", "off"};
static const uint8_t MODE_STATES[] = {SWITCH_ON, SWITCH_CHARGER_ONLY, SWITCH_INVERTER_ONLY, SWITCH_OFF};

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
  // With listen_only: false, the UART drives DE (RTS) only while it sends.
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

  this->engine_mutex_ = xSemaphoreCreateMutex();
  if (this->engine_mutex_ == nullptr) {
    this->mark_failed();
    return;
  }
  this->engine_.configure(this->engine_config_());
#ifdef USE_SWITCH
  // With a tx_enable switch, nothing is sent until the switch says so
  if (this->tx_enable_switch_ != nullptr)
    this->tx_enabled_ = false;
#endif

  esp_err_t err = uart_driver_install(this->uart_num_, RX_BUFFER_SIZE, 0, UART_EVENT_QUEUE_LENGTH,
                                      &this->uart_events_, 0);
  if (err == ESP_OK)
    err = uart_param_config(this->uart_num_, &config);
  if (err == ESP_OK && !this->listen_only_)
    err = uart_set_mode(this->uart_num_, UART_MODE_RS485_HALF_DUPLEX);
  if (err == ESP_OK) {
    const int tx = this->listen_only_ ? UART_PIN_NO_CHANGE : this->tx_pin_;
    const int rts = (this->listen_only_ || this->flow_control_pin_ < 0) ? UART_PIN_NO_CHANGE : this->flow_control_pin_;
    err = uart_set_pin(this->uart_num_, tx, this->rx_pin_, rts, UART_PIN_NO_CHANGE);
  }
  // Report received bytes quickly: the transmit slot is timed from the sync frame
  if (err == ESP_OK)
    err = uart_set_rx_timeout(this->uart_num_, 2);
  if (err == ESP_OK)
    err = uart_set_rx_full_threshold(this->uart_num_, 64);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "UART setup failed: %s", esp_err_to_name(err));
    this->mark_failed();
    return;
  }

  set_output(this->shutdown_pin_, 1);

  if (this->log_raw_frames_)
    this->raw_queue_ = xQueueCreate(RAW_QUEUE_LENGTH, sizeof(RawFrame));

  this->last_loop_ms_ = millis();
  // High priority, on the core which does not run Wi-Fi
  if (xTaskCreatePinnedToCore(rx_task_, "vebus_rx", 4096, this, 19, &this->task_, portNUM_PROCESSORS - 1) != pdPASS) {
    ESP_LOGE(TAG, "Cannot create the RX task");
    this->mark_failed();
  }
}

void VEBusComponent::rx_task_(void *arg) { static_cast<VEBusComponent *>(arg)->receive_(); }

EngineConfig VEBusComponent::engine_config_() {
  EngineConfig config;
  config.ess_timeout_ms = this->ess_timeout_ms_;
#ifdef USE_SENSOR
  auto want = [&config](sensor::Sensor *sensor, uint8_t id) {
    if (sensor != nullptr)
      config.ram_mask |= 1UL << id;
  };
  want(this->ac_input_voltage_sensor_, RAM_AC_IN_VOLTAGE);
  want(this->ac_input_current_sensor_, RAM_AC_IN_CURRENT);
  want(this->ac_input_frequency_sensor_, RAM_AC_IN_PERIOD);
  want(this->ac_input_power_sensor_, RAM_AC_IN_POWER);
  want(this->ac_output_voltage_sensor_, RAM_AC_OUT_VOLTAGE);
  want(this->ac_output_current_sensor_, RAM_AC_OUT_CURRENT);
  want(this->ac_output_frequency_sensor_, RAM_AC_OUT_PERIOD);
  want(this->ac_output_power_sensor_, RAM_AC_OUT_POWER);
  want(this->battery_voltage_sensor_, RAM_BATTERY_VOLTAGE);
  want(this->battery_current_sensor_, RAM_BATTERY_CURRENT);
  want(this->battery_power_sensor_, RAM_BATTERY_VOLTAGE);
  want(this->battery_power_sensor_, RAM_BATTERY_CURRENT);
  want(this->battery_ripple_voltage_sensor_, RAM_BATTERY_RIPPLE);
  want(this->state_of_charge_sensor_, RAM_SOC);
  want(this->inverter_power_sensor_, RAM_INVERTER_POWER);
#endif
#ifdef USE_BINARY_SENSOR
  if (this->virtual_switch_binary_sensor_ != nullptr)
    config.ram_mask |= 1UL << RAM_VIRTUAL_SWITCH;
  if (this->ignore_ac_input_binary_sensor_ != nullptr)
    config.ram_mask |= 1UL << RAM_IGNORE_AC_INPUT;
  if (this->relay_binary_sensor_ != nullptr)
    config.ram_mask |= 1UL << RAM_RELAY;
  config.find_ess |= this->ess_assistant_binary_sensor_ != nullptr;
#endif
#ifdef USE_TEXT_SENSOR
  config.read_state = this->device_state_text_sensor_ != nullptr;
  config.read_version = this->firmware_version_text_sensor_ != nullptr;
#endif
#ifdef USE_NUMBER
  config.find_ess |= this->ess_setpoint_number_ != nullptr;
  config.read_ac_limit = this->ac_input_current_limit_number_ != nullptr;
#endif
#ifdef USE_SWITCH
  config.find_ess |= this->ess_disable_charge_switch_ != nullptr || this->ess_disable_feed_in_switch_ != nullptr;
#endif
  return config;
}

bool VEBusComponent::tx_allowed_() const {
  return !this->listen_only_ && this->tx_enabled_ && millis() - this->last_loop_ms_ < LOOP_TIMEOUT_MS;
}

void VEBusComponent::queue_raw_(const uint8_t *data, size_t len, bool tx) {
  if (this->raw_queue_ == nullptr)
    return;
  RawFrame raw;
  raw.tx = tx;
  raw.len = len;
  memcpy(raw.data, data, len);
  if (xQueueSend(this->raw_queue_, &raw, 0) != pdTRUE)
    this->raw_dropped_++;
}

void VEBusComponent::send_(uint8_t frame_nr) {
  uint8_t frame[40];
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  // Checked again under the lock: the switch may just have been turned off
  const size_t len = this->tx_allowed_() ? this->engine_.next_frame(millis(), frame_nr, frame) : 0;
  xSemaphoreGive(this->engine_mutex_);
  if (len == 0)
    return;
  uart_write_bytes(this->uart_num_, frame, len);
  this->queue_raw_(frame, len, true);
}

void VEBusComponent::transmit_slot_(int64_t sync_us, uint8_t frame_nr) {
  if (!this->tx_allowed_())
    return;
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  const bool work = this->engine_.has_work(millis());
  xSemaphoreGive(this->engine_mutex_);
  if (!work)
    return;

  const int64_t target = sync_us + this->tx_delay_us_;
  const int64_t wait = target - esp_timer_get_time();
  // Sleep most of the delay, then busy wait the last millisecond or two
  if (wait > 2000)
    vTaskDelay(pdMS_TO_TICKS((wait - 1000) / 1000));
  while (esp_timer_get_time() < target)
    esp_rom_delay_us(20);
  if (esp_timer_get_time() - target > TX_WINDOW_US) {
    this->missed_slots_++;
    return;
  }
  this->send_((frame_nr + 1) & 0x7F);
}

void VEBusComponent::receive_() {
  uint8_t buffer[128];
  BusData data;
  uint32_t last_sync = millis();
  bool synced = false;
  uint8_t frame_nr = 0;
  int64_t previous_sync_us = 0;
  int64_t previous_period_us = 0;
  while (true) {
    uart_event_t event;
    if (xQueueReceive(this->uart_events_, &event, pdMS_TO_TICKS(10)) == pdTRUE &&
        (event.type == UART_FIFO_OVF || event.type == UART_BUFFER_FULL)) {
      uart_flush_input(this->uart_num_);
      xQueueReset(this->uart_events_);
    }

    // After a silent bus, start again from empty data so that old values do not come back
    if (millis() - last_sync >= SYNC_TIMEOUT_MS) {
      data = BusData{};
      last_sync = millis();
      if (synced) {
        synced = false;
        xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
        if (this->engine_.ess_active())
          this->ess_cleared_ = true;
        this->engine_.reset();
        xSemaphoreGive(this->engine_mutex_);
      }
    }

    // A sync frame which is the very last thing received opens a transmit slot
    bool slot = false;
    size_t available = 0;
    while (uart_get_buffered_data_len(this->uart_num_, &available) == ESP_OK && available > 0) {
      const int count =
          uart_read_bytes(this->uart_num_, buffer, available < sizeof(buffer) ? available : sizeof(buffer), 0);
      if (count <= 0)
        break;
      for (int i = 0; i < count; i++) {
        slot = false;
        const FrameType type = this->parser_.feed(buffer[i], data);
        if (type == FrameType::INCOMPLETE || type == FrameType::INVALID)
          continue;
        if (type == FrameType::BAD_CHECKSUM) {
          this->checksum_errors_++;
        } else {
          this->frames_received_++;
          if (type == FrameType::SYNC) {
            slot = true;
            synced = true;
            frame_nr = this->parser_.raw()[3];
            last_sync = millis();
          }
          portENTER_CRITICAL(&this->lock_);
          if (type == FrameType::SYNC) {
            this->last_sync_ms_ = millis();
            this->sync_seen_ = true;
          } else if (type == FrameType::LEDS || type == FrameType::CHARGER) {
            this->data_ = data;
          }
          portEXIT_CRITICAL(&this->lock_);
          if (type == FrameType::RESPONSE) {
            xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
            this->engine_.on_response(this->parser_.response(), millis());
            xSemaphoreGive(this->engine_mutex_);
          }
        }
        // Sync frames (50 per second) are left out of the raw log
        if (type != FrameType::SYNC)
          this->queue_raw_(this->parser_.raw(), this->parser_.length(), false);
      }
    }

    if (slot) {
      const int64_t now_us = esp_timer_get_time();
      const int64_t period_us = now_us - previous_sync_us;
      const int64_t jitter_us = period_us - previous_period_us;
      previous_sync_us = now_us;
      previous_period_us = period_us;
      if (period_us > 10000 && period_us < 25000 && jitter_us > -SYNC_JITTER_US && jitter_us < SYNC_JITTER_US) {
        this->transmit_slot_(now_us, frame_nr);
      } else if (this->tx_allowed_()) {
        this->missed_slots_++;
      }
    } else if (!synced && this->tx_allowed_()) {
      // A silent bus has no slot to wait for: only a mode change is sent, to wake the unit up
      xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
      const bool wake = this->engine_.switch_pending();
      xSemaphoreGive(this->engine_mutex_);
      if (wake)
        this->send_((++frame_nr) & 0x7F);
    }
  }
}

// ---------------------------------------------------------------------------
// Commands (main loop)
// ---------------------------------------------------------------------------

void VEBusComponent::set_tx_enabled(bool enabled) {
  if (this->engine_mutex_ == nullptr) {
    this->tx_enabled_ = enabled;
    return;
  }
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  this->tx_enabled_ = enabled;
  if (!enabled) {
    // Nothing pending, and no old ESS setpoint, is sent after enabling again
    if (this->engine_.ess_active())
      this->ess_cleared_ = true;
    this->engine_.reset();
  }
  xSemaphoreGive(this->engine_mutex_);
}

bool VEBusComponent::can_command_(const char *what) const {
  if (this->engine_mutex_ == nullptr || this->is_failed())
    return false;
  if (this->listen_only_) {
    ESP_LOGW(TAG, "%s refused: listen_only is true", what);
    return false;
  }
  if (!this->tx_enabled_) {
    ESP_LOGW(TAG, "%s refused: transmission is disabled", what);
    return false;
  }
  return true;
}

bool VEBusComponent::set_ess_setpoint(float watts) {
  if (!this->can_command_("ESS setpoint") || std::isnan(watts))
    return false;
  // The assistant counts feed-in as positive: opposite of this component
  float raw = this->invert_ess_setpoint_ ? watts : -watts;
  raw = clamp(raw, -32767.0f, 32767.0f);
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  // Not accepted before the assistant has been located, so that nothing stays pending unseen
  const bool missing = this->engine_.values().ess_setpoint_id == 0;
  if (!missing)
    this->engine_.set_ess_setpoint(static_cast<int16_t>(lroundf(raw)), millis());
  xSemaphoreGive(this->engine_mutex_);
  if (missing)
    ESP_LOGW(TAG, "ESS setpoint refused: ESS assistant not found (yet) in this unit");
  return !missing;
}

bool VEBusComponent::set_ac_input_current_limit(float amps) {
  if (!this->can_command_("AC input current limit") || std::isnan(amps))
    return false;
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  const bool ok = this->engine_.set_ac_limit(amps);
  xSemaphoreGive(this->engine_mutex_);
  if (!ok)
    ESP_LOGW(TAG, "AC input current limit refused: setting range not read from the unit yet");
  return ok;
}

bool VEBusComponent::set_mode(size_t index) {
  if (index >= sizeof(MODE_STATES) || !this->can_command_("Mode change"))
    return false;
  ESP_LOGI(TAG, "Mode change requested: %s", MODE_NAMES[index]);
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  this->engine_.set_switch_state(MODE_STATES[index]);
  xSemaphoreGive(this->engine_mutex_);
  return true;
}

bool VEBusComponent::force_charge_state(uint8_t action) {
  if (!this->can_command_("Charge state change"))
    return false;
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  this->engine_.force_charge_state(action);
  xSemaphoreGive(this->engine_mutex_);
  return true;
}

bool VEBusComponent::set_ess_flag(uint8_t bit, bool state) {
  if (!this->can_command_("ESS flag"))
    return false;
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  const bool ok = this->engine_.set_ess_flag(bit, state);
  xSemaphoreGive(this->engine_mutex_);
  if (!ok)
    ESP_LOGW(TAG, "ESS flag refused: flags not read from the unit yet");
  return ok;
}

// ---------------------------------------------------------------------------
// Publication (main loop)
// ---------------------------------------------------------------------------

static std::string state_name(uint8_t state, uint8_t substate) {
  static const char *const STATES[] = {"down",        "startup",     "off",          "slave",  "invert_full",
                                       "invert_half", "invert_aes",  "power_assist", "bypass", "charge"};
  static const char *const CHARGE[] = {"init",    "bulk",
                                       "absorption", "float",
                                       "storage", "repeated_absorption",
                                       "forced_absorption", "equalise",
                                       "bulk_stopped"};
  if (state >= 10)
    return "unknown";
  if (state == 9 && substate < 9)
    return std::string("charge_") + CHARGE[substate];
  return STATES[state];
}

void VEBusComponent::publish_readings_(const Values &values) {
  const uint32_t now = millis();
  // RAM variables which are recent enough
  float ram[RAM_COUNT];
  uint32_t fresh = 0;
  for (uint8_t id = 0; id < RAM_COUNT; id++) {
    const bool ok = !std::isnan(values.ram[id]) && now - values.ram_ms[id] < VALUE_MAX_AGE_MS;
    ram[id] = ok ? values.ram[id] : NAN;
    if (ok)
      fresh |= 1UL << id;
  }
  const uint32_t lost = this->published_ram_ & ~fresh;
  const uint32_t changed = fresh | lost;
  this->published_ram_ = fresh;

#ifdef USE_SENSOR
  auto publish = [changed](sensor::Sensor *sensor, uint8_t id, float value) {
    if (sensor != nullptr && ((changed >> id) & 1))
      sensor->publish_state(value);
  };
  const float sign = this->invert_dc_current_ ? -1.0f : 1.0f;
  auto frequency = [](float period) { return period > 0 ? 10.0f / period : NAN; };
  publish(this->ac_input_voltage_sensor_, RAM_AC_IN_VOLTAGE, ram[RAM_AC_IN_VOLTAGE]);
  publish(this->ac_input_current_sensor_, RAM_AC_IN_CURRENT, ram[RAM_AC_IN_CURRENT]);
  publish(this->ac_input_frequency_sensor_, RAM_AC_IN_PERIOD, frequency(ram[RAM_AC_IN_PERIOD]));
  publish(this->ac_input_power_sensor_, RAM_AC_IN_POWER, ram[RAM_AC_IN_POWER]);
  publish(this->ac_output_voltage_sensor_, RAM_AC_OUT_VOLTAGE, ram[RAM_AC_OUT_VOLTAGE]);
  publish(this->ac_output_current_sensor_, RAM_AC_OUT_CURRENT, ram[RAM_AC_OUT_CURRENT]);
  publish(this->ac_output_frequency_sensor_, RAM_AC_OUT_PERIOD, frequency(ram[RAM_AC_OUT_PERIOD]));
  publish(this->ac_output_power_sensor_, RAM_AC_OUT_POWER, ram[RAM_AC_OUT_POWER]);
  publish(this->battery_voltage_sensor_, RAM_BATTERY_VOLTAGE, ram[RAM_BATTERY_VOLTAGE]);
  publish(this->battery_current_sensor_, RAM_BATTERY_CURRENT, sign * ram[RAM_BATTERY_CURRENT]);
  publish(this->battery_power_sensor_, RAM_BATTERY_CURRENT,
          sign * ram[RAM_BATTERY_CURRENT] * ram[RAM_BATTERY_VOLTAGE]);
  publish(this->battery_ripple_voltage_sensor_, RAM_BATTERY_RIPPLE, ram[RAM_BATTERY_RIPPLE]);
  publish(this->state_of_charge_sensor_, RAM_SOC, ram[RAM_SOC] * 100.0f);
  publish(this->inverter_power_sensor_, RAM_INVERTER_POWER, ram[RAM_INVERTER_POWER]);
#endif

#ifdef USE_BINARY_SENSOR
  auto publish_bit = [&](binary_sensor::BinarySensor *sensor, uint8_t id) {
    if (sensor == nullptr)
      return;
    if ((fresh >> id) & 1) {
      sensor->publish_state(ram[id] != 0);
    } else if ((lost >> id) & 1) {
      sensor->invalidate_state();
    }
  };
  publish_bit(this->virtual_switch_binary_sensor_, RAM_VIRTUAL_SWITCH);
  publish_bit(this->ignore_ac_input_binary_sensor_, RAM_IGNORE_AC_INPUT);
  publish_bit(this->relay_binary_sensor_, RAM_RELAY);
  if (this->ess_assistant_binary_sensor_ != nullptr && values.ess_searched)
    this->ess_assistant_binary_sensor_->publish_state(values.ess_setpoint_id != 0);
#endif

  if (values.ess_searched && !this->ess_reported_) {
    if (values.ess_setpoint_id != 0) {
      ESP_LOGI(TAG, "ESS assistant found, setpoint at RAM id %u", values.ess_setpoint_id);
    } else {
      ESP_LOGW(TAG, "No ESS assistant found");
    }
  }
  this->ess_reported_ = values.ess_searched;

#ifdef USE_TEXT_SENSOR
  const bool has_state = values.has_state && now - values.state_ms < VALUE_MAX_AGE_MS;
  if (this->device_state_text_sensor_ != nullptr) {
    if (has_state && (!this->state_published_ || values.state != this->last_state_ ||
                      values.substate != this->last_substate_)) {
      this->device_state_text_sensor_->publish_state(state_name(values.state, values.substate));
      this->last_state_ = values.state;
      this->last_substate_ = values.substate;
      this->state_published_ = true;
    } else if (!has_state && this->state_published_) {
      this->device_state_text_sensor_->publish_state("unknown");
      this->state_published_ = false;
    }
  }
  if (this->firmware_version_text_sensor_ != nullptr && values.has_version && values.version != this->last_version_) {
    char version[11];
    snprintf(version, sizeof(version), "%u", static_cast<unsigned>(values.version));
    this->firmware_version_text_sensor_->publish_state(version);
    this->last_version_ = values.version;
  }
#endif

#ifdef USE_NUMBER
  if (this->ac_input_current_limit_number_ != nullptr) {
    if (values.has_ac_limit) {
      if (!this->ac_limit_published_ || this->ac_input_current_limit_number_->state != values.ac_limit)
        this->ac_input_current_limit_number_->publish_state(values.ac_limit);
      this->ac_limit_published_ = true;
    } else if (this->ac_limit_published_) {
      this->ac_input_current_limit_number_->publish_state(NAN);
      this->ac_limit_published_ = false;
    }
  }
#endif

#ifdef USE_SWITCH
  if (values.has_ess_flags) {
    if (this->ess_disable_charge_switch_ != nullptr)
      this->ess_disable_charge_switch_->publish_state((values.ess_flags & 0x01) != 0);
    if (this->ess_disable_feed_in_switch_ != nullptr)
      this->ess_disable_feed_in_switch_->publish_state((values.ess_flags & 0x02) != 0);
  }
#endif
}

void VEBusComponent::loop() {
  this->last_loop_ms_ = millis();

  // Logging is done here, never from the RX task. A few frames per loop at most.
  RawFrame raw;
  for (int i = 0; i < 4 && this->raw_queue_ != nullptr && xQueueReceive(this->raw_queue_, &raw, 0) == pdTRUE; i++) {
    char hex[format_hex_pretty_size(MAX_FRAME)];
    ESP_LOGD(TAG, "%s %s", raw.tx ? "TX" : "RX", format_hex_pretty_to(hex, raw.data, raw.len, ' '));
  }

  if (this->engine_mutex_ == nullptr)
    return;
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  const bool expired = this->engine_.take_ess_expired();
  xSemaphoreGive(this->engine_mutex_);
  const bool cleared = this->ess_cleared_.exchange(false);
  if (expired)
    ESP_LOGW(TAG, "ESS setpoint not renewed in time: 0 W is applied");
  if (cleared)
    ESP_LOGW(TAG, "ESS setpoint dropped: it has to be set again");
#ifdef USE_NUMBER
  if (this->ess_setpoint_number_ != nullptr) {
    if (cleared) {
      this->ess_setpoint_number_->publish_state(NAN);
    } else if (expired) {
      this->ess_setpoint_number_->publish_state(0);
    }
  }
#endif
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

  if (this->engine_mutex_ == nullptr)
    return;
  xSemaphoreTake(this->engine_mutex_, portMAX_DELAY);
  const Values values = this->engine_.values();
  const uint32_t timeouts = this->engine_.timeouts();
  const uint32_t errors = this->engine_.errors();
  xSemaphoreGive(this->engine_mutex_);

  this->publish_readings_(values);
  if (errors > this->reported_errors_)
    ESP_LOGW(TAG, "%u request(s) refused by the unit", static_cast<unsigned>(errors - this->reported_errors_));
  this->reported_errors_ = errors;
  if (this->missed_slots_ > 0)
    ESP_LOGD(TAG, "Missed transmit slots: %u", static_cast<unsigned>(this->missed_slots_.exchange(0)));

#ifdef USE_SELECT
  if (this->mode_select_ != nullptr && synced && data.has_leds) {
    // Order of MODE_NAMES; index = state of the charger (bit 0) and inverter (bit 1)
    static const size_t MODE_OF_REGISTER[] = {3, 1, 2, 0};
    this->mode_select_->publish_state(MODE_OF_REGISTER[data.switch_register & 0x03]);
  }
#endif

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
  publish_value(this->response_timeouts_sensor_, timeouts);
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
                "VE.Bus:\n"
                "  Listen only: %s\n"
                "  UART: %d, %d baud\n"
                "  RX pin: %d, TX pin: %d\n"
                "  Flow control pin: %d, /SHDN pin: %d, power pin: %d\n"
                "  TX delay after sync: %u us\n"
                "  ESS setpoint timeout: %u ms\n"
                "  Raw frame log: %s\n"
                "  Invert DC current: %s",
                YESNO(this->listen_only_), static_cast<int>(this->uart_num_), BAUD_RATE, this->rx_pin_, this->tx_pin_,
                this->flow_control_pin_, this->shutdown_pin_, this->power_pin_,
                static_cast<unsigned>(this->tx_delay_us_), static_cast<unsigned>(this->ess_timeout_ms_),
                YESNO(this->log_raw_frames_), YESNO(this->invert_dc_current_));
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
