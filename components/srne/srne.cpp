#include "srne.h"

#ifdef USE_API
#include "esphome/components/api/api_pb2.h"
#include "esphome/components/api/api_server.h"
#endif

#include <algorithm>
#include <cmath>

namespace esphome::srne {

static const char *const TAG = "srne";

// Debounce of the API resync, and minimum time between two of them
static constexpr uint32_t RESYNC_DELAY_MS = 500;
static constexpr uint32_t RESYNC_MIN_INTERVAL_MS = 5000;

// Delay between setup() and the first poll of the controllers
static constexpr uint32_t FIRST_POLL_DELAY_MS = 1000;

// Delay between a write and the poll that reads the register back
static constexpr uint32_t READ_BACK_DELAY_MS = 800;

void SrneItem::parse_and_publish(std::span<const uint8_t> data) {
  const size_t count = std::min<size_t>(this->count_, MAX_ITEM_REGISTERS);
  if (count == 0 || data.size() < static_cast<size_t>(this->offset) + count * 2u)
    return;
  uint16_t regs[MAX_ITEM_REGISTERS];
  for (size_t i = 0; i < count; i++) {
    const size_t pos = static_cast<size_t>(this->offset) + i * 2u;
    regs[i] = static_cast<uint16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
  }
  this->on_registers(regs);
}

int64_t SrneItem::decode_(const uint16_t *regs) const {
  if (this->vtype_ == SrneValueType::U_DWORD)
    return static_cast<int64_t>((static_cast<uint32_t>(regs[0]) << 16) | regs[1]);

  const uint16_t raw = regs[0];
  if (this->mask_ != 0xFFFF) {
    const int shift = __builtin_ctz(this->mask_);
    int64_t value = (raw & this->mask_) >> shift;
    // Sign + magnitude (the temperature registers): the sign bit is not part of the mask
    if (this->sign_mask_ != 0 && (raw & this->sign_mask_) != 0)
      value = -value;
    return value;
  }
  if (this->vtype_ == SrneValueType::S_WORD)
    return static_cast<int16_t>(raw);
  return raw;
}

static constexpr uint8_t BOOT_READ_RETRIES = 3;

bool SrneBootReader::start(ModbusController *controller) {
  this->set_parent(controller->hub());
  this->set_address(controller->device_address());
  return this->read_holding_registers(REG_BATTERY_SETTING, 1);
}

void SrneBootReader::on_read_holding_registers(uint16_t start_address, std::span<const uint16_t> registers,
                                               modbus::ResponseStatus status) {
  if (!modbus::succeeded(status) || registers.empty()) {
    ESP_LOGW(TAG, "Boot read of 0x%04X refused: the coefficient will come with the first poll", start_address);
    return;
  }
  if (this->callback_)
    this->callback_(registers[0]);
}

bool SrneBootReader::on_no_response(std::span<const uint8_t> request_pdu) {
  if (this->retries_ < BOOT_READ_RETRIES) {
    this->retries_++;
    return true;
  }
  ESP_LOGW(TAG, "Boot read of the battery voltage setting: no answer, the coefficient will come with the first poll");
  return false;
}

void SrneHub::setup() {
  if (this->controller_ == nullptr) {
    ESP_LOGE(TAG, "No modbus_controller: nothing to talk to the controller with");
    this->mark_failed();
    return;
  }
  if (this->slow_controller_ == nullptr)
    this->slow_controller_ = this->controller_;

  this->writer_.init(this->controller_);
  this->batch_writer_.init(this->controller_);

  // The hub adds its own readers here, before the controllers build their read ranges from the registered items
  // (this hub's setup priority is higher than theirs).
  if (this->need_heartbeat_) {
    // The Modbus controller only reports the offline -> online transitions, not its very first reply
    this->heartbeat_reader_.configure(REG_BATTERY_SOC, 1, SrneValueType::U_WORD);
    this->heartbeat_reader_.set_callback([this](const uint16_t *) { this->set_connected_(true); });
    this->add_item(&this->heartbeat_reader_, false);
  }
  if (this->need_coefficient_) {
    this->setting_reader_.configure(REG_BATTERY_SETTING, 1, SrneValueType::U_WORD);
    this->setting_reader_.set_callback([this](const uint16_t *regs) { this->on_battery_setting_(regs); });
    this->add_item(&this->setting_reader_, true);
  }
  if (this->need_voltage_params_) {
    this->voltage_reader_.configure(REG_VOLTAGE_FIRST, VOLTAGE_PARAM_COUNT, SrneValueType::U_WORD);
    this->voltage_reader_.set_callback([this](const uint16_t *regs) {
      std::copy(regs, regs + VOLTAGE_PARAM_COUNT, this->voltage_regs_.begin());
      this->voltage_regs_known_ = true;
    });
    this->add_item(&this->voltage_reader_, true);
  }
  if (this->need_load_mode_) {
    this->load_mode_reader_.configure(REG_LOAD_MODE, 1, SrneValueType::U_WORD);
    this->load_mode_reader_.set_callback([this](const uint16_t *regs) {
      this->load_mode_ = regs[0];
      this->load_mode_known_ = true;
    });
    this->add_item(&this->load_mode_reader_, true);
  }

  if (this->need_coefficient_) {
    // Read the battery voltage setting right now: every voltage number then starts with the right limits
    // No API resync for it: the API clients list the entities after setup(), with the right limits
    this->boot_reader_.set_callback([this](uint16_t value) { this->on_battery_setting_(&value, false); });
    ModbusController *source = this->slow_controller_ != nullptr ? this->slow_controller_ : this->controller_;
    if (!this->boot_reader_.start(source))
      ESP_LOGW(TAG, "Boot read of the battery voltage setting refused by the Modbus bus");
  }

  // First poll of both controllers right after the boot, without waiting for their update_interval (the slow one can
  // be a minute): the controllers build their read ranges in their own setup(), which runs after this one
  this->set_timeout("srne_first_poll", FIRST_POLL_DELAY_MS, [this]() { this->refresh(); });

  this->controller_->add_on_online_callback([this](int, int) { this->set_connected_(true); });
  this->controller_->add_on_offline_callback([this](int, int) { this->set_connected_(false); });
  this->set_connected_(false);
}

void SrneHub::add_item(SrneItem *item, bool slow) {
  ModbusController *controller = slow && this->slow_controller_ != nullptr ? this->slow_controller_ : this->controller_;
  if (controller != nullptr)
    controller->add_sensor_item(item);
  this->listeners_.push_back(item);
}

ModbusController *SrneHub::controller_for_(uint16_t reg) const {
  // Battery parameters and load mode are polled by the slow controller
  return reg >= 0xE000 && this->slow_controller_ != nullptr ? this->slow_controller_ : this->controller_;
}

void SrneHub::dump_config() {
  ESP_LOGCONFIG(TAG,
                "SRNE solar charger:\n"
                "  Slow controller: %s",
                YESNO(this->slow_controller_ != nullptr && this->slow_controller_ != this->controller_));
}

void SrneHub::set_connected_(bool connected) {
  if (this->connected_known_ && this->connected_ == connected)
    return;
  this->connected_known_ = true;
  this->connected_ = connected;
  if (connected)
    ESP_LOGI(TAG, "Controller answers");
  else
    ESP_LOGW(TAG, "Controller does not answer");
  for (SrneItem *item : this->listeners_)
    item->on_status(connected);
}

void SrneHub::refresh() {
  if (this->controller_ != nullptr)
    this->controller_->update();
  if (this->slow_controller_ != nullptr && this->slow_controller_ != this->controller_)
    this->slow_controller_->update();
}

void SrneHub::schedule_read_back_(uint16_t reg) {
  // Poll the controller that owns the register once the write has been applied: it confirms the write, or restores
  // the entity when the controller refused it
  ModbusController *controller = this->controller_for_(reg);
  this->set_timeout(reg >= 0xE000 ? "srne_read_back_slow" : "srne_read_back_fast", READ_BACK_DELAY_MS, [controller]() {
    if (controller != nullptr)
      controller->update();
  });
}

bool SrneHub::battery_recognized_voltage(uint8_t &value) const {
  if (!this->battery_setting_known_)
    return false;
  value = this->battery_setting_ & 0xFF;
  return true;
}

void SrneHub::on_battery_setting_(const uint16_t *regs, bool resync) {
  this->battery_setting_ = regs[0];
  this->battery_setting_known_ = true;
  const uint8_t system_voltage = regs[0] >> 8;
  if (system_voltage < 12 || system_voltage % 12 != 0) {
    ESP_LOGW(TAG, "System voltage setting %u V is not a multiple of 12 V: battery coefficient left at %u",
             system_voltage, this->coefficient_);
    return;
  }
  const uint8_t coefficient = system_voltage / 12;
  if (this->coefficient_known_ && coefficient == this->coefficient_)
    return;
  const bool changed = coefficient != this->coefficient_;
  this->coefficient_known_ = true;
  this->coefficient_ = coefficient;
  ESP_LOGD(TAG, "Battery coefficient: %u (%u V)", coefficient, system_voltage);
  for (SrneItem *item : this->listeners_)
    item->on_coefficient(coefficient);
  // The limits of the numbers changed: Home Assistant only reads them when it lists the entities
  if (changed && resync)
    this->request_api_resync_();
}

void SrneHub::request_api_resync_() {
#ifdef USE_API
  // Same timeout name: a new request replaces the pending one (debounce)
  this->set_timeout("srne_api_resync", RESYNC_DELAY_MS, [this]() { this->do_api_resync_(); });
#endif
}

void SrneHub::do_api_resync_() {
#ifdef USE_API
  if (api::global_api_server == nullptr || !api::global_api_server->is_connected()) {
    // No client: Home Assistant will list the entities, with the right limits, when it connects
    return;
  }
  const uint32_t now = millis();
  if (this->has_resynced_) {
    const uint32_t elapsed = now - this->last_resync_ms_;
    if (elapsed < RESYNC_MIN_INTERVAL_MS) {
      // Too early: postponed to the end of the interval, never dropped
      this->set_timeout("srne_api_resync", RESYNC_MIN_INTERVAL_MS - elapsed, [this]() { this->do_api_resync_(); });
      return;
    }
  }
  this->has_resynced_ = true;
  this->last_resync_ms_ = now;
  ESP_LOGD(TAG, "Battery coefficient changed: asking the API clients to reconnect to refresh the number limits");
  for (const auto &conn : api::global_api_server->active_clients()) {
    api::DisconnectRequest req;
    if (!conn->send_message(req))
      conn->on_fatal_error();  // TX buffer full: drop the socket, the client reconnects anyway
  }
#endif
}

bool SrneHub::write_register(uint16_t reg, uint16_t value) {
  ESP_LOGD(TAG, "Write register 0x%04X = %u", reg, value);
  if (!this->writer_.write_single_register(reg, value)) {
    ESP_LOGW(TAG, "Write of 0x%04X refused by the Modbus bus (queue full?)", reg);
    return false;
  }
  this->schedule_read_back_(reg);
  return true;
}

bool SrneHub::write_battery_voltage(uint16_t reg, float value) {
  if (reg < REG_VOLTAGE_FIRST || reg > REG_VOLTAGE_LAST)
    return false;
  if (!this->voltage_regs_known_) {
    ESP_LOGW(TAG, "Battery voltage parameters not read yet: write postponed");
    return false;
  }
  std::array<uint16_t, VOLTAGE_PARAM_COUNT> values = this->voltage_regs_;
  // register = voltage / (0.1 V x coefficient)
  const float raw = std::round(value * 10.0f / static_cast<float>(this->coefficient_));
  values[reg - REG_VOLTAGE_FIRST] = static_cast<uint16_t>(std::min(std::max(raw, 0.0f), 65535.0f));
  ESP_LOGD(TAG, "Write battery voltage parameters 0xE005-0xE00E (0x%04X = %u)", reg, values[reg - REG_VOLTAGE_FIRST]);
  if (!this->batch_writer_.write_multiple_registers(REG_VOLTAGE_FIRST, std::span<const uint16_t>(values))) {
    ESP_LOGW(TAG, "Write of the battery voltage parameters refused by the Modbus bus (queue full?)");
    return false;
  }
  this->voltage_regs_ = values;
  this->schedule_read_back_(REG_VOLTAGE_FIRST);
  return true;
}

void SrneHub::load_dc_on() {
  if (this->load_mode_known_) {
    if (this->load_mode_ != LOAD_MODE_MANUAL) {
      this->previous_load_mode_ = this->load_mode_;
      this->previous_load_mode_stored_ = true;
    }
  } else if (!this->previous_load_mode_stored_) {
    ESP_LOGW(TAG, "Load working mode unknown: it will not be restored");
  }
  // Manual mode first: in the other modes the controller drives the load by itself
  this->write_register(REG_LOAD_MODE, LOAD_MODE_MANUAL);
  this->cancel_timeout("srne_load_off");
  this->set_timeout("srne_load_on", 3000, [this]() { this->write_register(REG_LOAD_SWITCH, 1); });
}

void SrneHub::load_dc_off() {
  this->cancel_timeout("srne_load_on");
  this->write_register(REG_LOAD_SWITCH, 0);
  this->set_timeout("srne_load_off", 200, [this]() {
    if (this->previous_load_mode_stored_)
      this->write_register(REG_LOAD_MODE, this->previous_load_mode_);
  });
}

}  // namespace esphome::srne
