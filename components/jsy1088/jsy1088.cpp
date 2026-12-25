#include "jsy1088.h"
#include "esphome/core/log.h"

#include <cmath>
#include <cstdio>

namespace esphome::jsy1088 {

static const char *const TAG = "jsy1088";

// Delay between setup() and the first poll of both controllers
static constexpr uint32_t FIRST_POLL_DELAY_MS = 1000;
// Delay between a write and the poll that reads the register back
static constexpr uint32_t READ_BACK_DELAY_MS = 500;

// Low nibble of register 0x0004: 5 = 4800, 6 = 9600, 7 = 19200, 8 = 38400 bauds
static constexpr uint8_t BAUD_CODE_FIRST = 5;
static constexpr uint8_t BAUD_CODE_COUNT = 4;

void BlockReader::parse_and_publish(std::span<const uint8_t> data) {
  uint16_t regs[DATA_COUNT];  // the largest block
  if (this->count_ > DATA_COUNT || data.size() < static_cast<size_t>(this->offset) + this->count_ * 2u)
    return;
  for (uint8_t i = 0; i < this->count_; i++) {
    const size_t pos = this->offset + i * 2u;
    regs[i] = static_cast<uint16_t>((data[pos] << 8) | data[pos + 1]);
  }
  (this->hub_->*this->handler_)(regs);
}

void Jsy1088Hub::setup() {
  if (this->controller_ == nullptr) {
    this->mark_failed();
    return;
  }
  if (this->slow_controller_ == nullptr)
    this->slow_controller_ = this->controller_;
  this->writer_.init(this->controller_);

  this->data_reader_.configure(this, &Jsy1088Hub::on_data_, REG_DATA_FIRST, DATA_COUNT);
  this->controller_->add_sensor_item(&this->data_reader_);
  this->info_reader_.configure(this, &Jsy1088Hub::on_info_, REG_INFO_FIRST, INFO_COUNT);
  this->slow_controller_->add_sensor_item(&this->info_reader_);
  if (this->need_settings_) {
    this->settings_reader_.configure(this, &Jsy1088Hub::on_settings_, REG_SETTINGS_FIRST, SETTINGS_COUNT);
    this->slow_controller_->add_sensor_item(&this->settings_reader_);
  }

  this->controller_->add_on_online_callback([this](int, int) { this->set_connected_(true); });
  this->controller_->add_on_offline_callback([this](int, int) { this->set_connected_(false); });
  this->set_connected_(false);

  // Without waiting for the update_interval of the slow controller
  this->set_timeout("first_poll", FIRST_POLL_DELAY_MS, [this]() { this->refresh(); });
}

void Jsy1088Hub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "JSY1088 energy meter:\n"
                "  Slow controller: %s\n"
                "  Settings polled: %s",
                YESNO(this->slow_controller_ != this->controller_), YESNO(this->need_settings_));
}

void Jsy1088Hub::refresh() {
  this->controller_->update();
  if (this->slow_controller_ != this->controller_)
    this->slow_controller_->update();
}

void Jsy1088Hub::set_connected_(bool connected) {
  if (this->connected_known_ && this->connected_ == connected)
    return;
  this->connected_known_ = true;
  this->connected_ = connected;
#ifdef USE_BINARY_SENSOR
  if (this->status_ != nullptr)
    this->status_->publish_state(connected);
#endif
}

void Jsy1088Hub::on_data_(const uint16_t *regs) {
  this->set_connected_(true);
  for (uint8_t ch = 0; ch < CHANNEL_COUNT; ch++) {
    const uint16_t *r = regs + ch * CHANNEL_STRIDE;
    // 32-bit values: high word first. Current and power are signed (two's complement): the sign is the flow direction
    auto u32 = [r](uint8_t i) { return (static_cast<uint32_t>(r[i]) << 16) | r[i + 1]; };
#ifdef USE_SENSOR
    auto s32 = [&u32](uint8_t i) { return static_cast<int32_t>(u32(i)); };
    const float values[SENSOR_TYPES] = {
        r[0] / 10.0f,                          // voltage (V)
        s32(1) / 1000.0f,                      // current (A), signed
        static_cast<float>(s32(3)),            // active power (W), signed
        u32(5) / 100.0f,                       // energy (kWh)
        r[7] / 1000.0f,                        // power factor
        r[8] / 100.0f,                         // frequency (Hz)
        static_cast<int16_t>(r[9]) / 100.0f,  // temperature (°C)
    };
    for (size_t i = 0; i < SENSOR_TYPES; i++) {
      if (this->sensors_[ch][i] != nullptr)
        this->sensors_[ch][i]->publish_state(values[i]);
    }
#endif
#ifdef USE_BINARY_SENSOR
    for (size_t i = 0; i < ALARM_TYPES; i++) {
      if (this->alarms_[ch][i] != nullptr)
        this->alarms_[ch][i]->publish_state((r[10] & (1u << i)) != 0);
    }
#endif
#ifdef USE_SWITCH
    if (this->relays_[ch] != nullptr)
      this->relays_[ch]->publish_state(r[11] != 0);
#endif
  }
}

void Jsy1088Hub::on_info_(const uint16_t *regs) {
  if (!this->model_checked_) {
    this->model_checked_ = true;
    if (regs[0] != MODEL_ID)
      ESP_LOGW(TAG, "Unexpected model 0x%04X (0x%04X expected)", regs[0], MODEL_ID);
  }
  this->comm_ = regs[REG_COMM];
  this->comm_known_ = true;

#ifdef USE_TEXT_SENSOR
  for (size_t i = 0; i < TEXT_TYPES; i++) {
    auto *text = this->texts_[i];
    if (text == nullptr)
      continue;
    const uint16_t v = regs[i];
    char buf[16];
    if (i == static_cast<size_t>(TextType::MODEL)) {
      snprintf(buf, sizeof(buf), "JSY%04X", v);
    } else {
      // 0x1001 -> V1.00.1
      snprintf(buf, sizeof(buf), "V%X.%X%X.%X", (v >> 12) & 0xF, (v >> 8) & 0xF, (v >> 4) & 0xF, v & 0xF);
    }
    if (!text->has_state() || text->state != buf)
      text->publish_state(buf);
  }
#endif
#ifdef USE_NUMBER
  if (this->address_number_ != nullptr)
    this->address_number_->publish_state(this->comm_ >> 8);
#endif
#ifdef USE_SELECT
  const uint8_t baud_code = this->comm_ & 0x0F;
  auto *baud = this->selects_[static_cast<size_t>(CommSelect::BAUD_RATE)];
  if (baud != nullptr && baud_code >= BAUD_CODE_FIRST && baud_code < BAUD_CODE_FIRST + BAUD_CODE_COUNT)
    baud->publish_state(static_cast<size_t>(baud_code - BAUD_CODE_FIRST));
  auto *format = this->selects_[static_cast<size_t>(CommSelect::DATA_FORMAT)];
  if (format != nullptr)
    format->publish_state(static_cast<size_t>((this->comm_ >> 6) & 0x03));
#endif
}

void Jsy1088Hub::on_settings_(const uint16_t *regs) {
#ifdef USE_NUMBER
  for (uint8_t i = 0; i < SETTINGS_COUNT; i++) {
    if (this->numbers_[i] != nullptr)
      this->numbers_[i]->publish_raw(regs[i]);
  }
#endif
  for (uint8_t ch = 0; ch < CHANNEL_COUNT; ch++) {
    const uint16_t control = regs[REG_RELAY_CONTROL[ch] - REG_SETTINGS_FIRST];
    // The alarm mask is only readable while the high byte is 0 (not forced on / off)
    if ((control & 0xFF00) != 0)
      continue;
    this->trip_mask_[ch] = control & 0x07;
#ifdef USE_SWITCH
    for (size_t i = 0; i < ALARM_TYPES; i++) {
      if (this->trips_[ch][i] != nullptr)
        this->trips_[ch][i]->publish_state((control & (1u << i)) != 0);
    }
#endif
  }
#ifdef USE_SWITCH
  if (this->buzzer_ != nullptr)
    this->buzzer_->publish_state(regs[REG_BUZZER - REG_SETTINGS_FIRST] != 0);
#endif
}

bool Jsy1088Hub::write_(uint16_t reg, std::span<const uint16_t> values, ModbusController *read_back) {
  ESP_LOGD(TAG, "Write register 0x%04X = 0x%04X (%u register(s))", reg, values[0], static_cast<unsigned>(values.size()));
  if (!this->writer_.write_multiple_registers(reg, values)) {
    ESP_LOGW(TAG, "Write of 0x%04X refused by the Modbus bus (queue full?)", reg);
    return false;
  }
  this->set_timeout(read_back == this->controller_ ? "read_back_fast" : "read_back_slow", READ_BACK_DELAY_MS,
                    [read_back]() { read_back->update(); });
  return true;
}

bool Jsy1088Hub::write_setting(uint16_t reg, uint16_t value) {
  return this->write_(reg, std::span<const uint16_t>(&value, 1), this->slow_controller_);
}

bool Jsy1088Hub::set_relay(uint8_t channel, bool state) {
  const uint16_t value = state ? RELAY_FORCE_ON : RELAY_FORCE_OFF;
  return this->write_(REG_RELAY_CONTROL[channel], std::span<const uint16_t>(&value, 1), this->controller_);
}

bool Jsy1088Hub::set_trip(uint8_t channel, AlarmType type, bool state) {
  const uint8_t bit = 1u << static_cast<uint8_t>(type);
  const uint8_t mask = state ? (this->trip_mask_[channel] | bit) : (this->trip_mask_[channel] & ~bit);
  if (!this->write_setting(REG_RELAY_CONTROL[channel], mask))
    return false;
  this->trip_mask_[channel] = mask;
  return true;
}

void Jsy1088Hub::reset_energy(uint8_t channel) {
  const uint16_t zero[2] = {0, 0};
  this->write_(REG_ENERGY[channel], std::span<const uint16_t>(zero, 2), this->controller_);
}

bool Jsy1088Hub::write_comm_(uint16_t value) {
  if (!this->write_setting(REG_COMM, value))
    return false;
  this->comm_ = value;
  ESP_LOGW(TAG, "Communication settings changed: update `uart` and the `address` of the modbus_controllers");
  return true;
}

bool Jsy1088Hub::set_address(uint8_t address) {
  if (!this->comm_known_) {
    ESP_LOGW(TAG, "Register 0x0004 not read yet");
    return false;
  }
  return this->write_comm_((static_cast<uint16_t>(address) << 8) | (this->comm_ & 0x00FF));
}

bool Jsy1088Hub::set_comm_select(CommSelect type, size_t index) {
  if (!this->comm_known_) {
    ESP_LOGW(TAG, "Register 0x0004 not read yet");
    return false;
  }
  if (type == CommSelect::BAUD_RATE)
    return this->write_comm_((this->comm_ & 0xFFF0) | (BAUD_CODE_FIRST + index));
  return this->write_comm_((this->comm_ & 0xFF3F) | (index << 6));
}

#ifdef USE_NUMBER
void Jsy1088Number::control(float value) {
  const long raw = std::lround(value / this->scale_);
  if (this->parent_->write_setting(this->reg_, static_cast<uint16_t>(raw)))
    this->publish_state(value);
}
#endif

#ifdef USE_SELECT
void Jsy1088Select::control(size_t index) {
  if (this->parent_->set_comm_select(this->type_, index))
    this->publish_state(index);
}
#endif

}  // namespace esphome::jsy1088
