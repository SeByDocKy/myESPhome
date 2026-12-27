#include "daren_bms.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <cmath>

namespace esphome {
namespace daren_bms {

static const char *const TAG = "daren_bms";

// Consecutive missed realtime replies before the pack is declared offline.
static const uint8_t MAX_FAILURES = 3;

// Publish only if the entity is configured.
#define PUBLISH(entity, value) \
  do { \
    if (this->entity != nullptr) \
      this->entity->publish_state(value); \
  } while (0)

void DarenBMS::dump_config() {
  ESP_LOGCONFIG(TAG, "Daren BMS pack 0x%02X:", this->address_);
  ESP_LOGCONFIG(TAG, "  Slow update interval: %u ms", (unsigned) this->slow_interval_);
  ESP_LOGCONFIG(TAG, "  Swap MOSFET bits: %s", YESNO(this->swap_mosfet_bits_));
  LOG_UPDATE_INTERVAL(this);
}

void DarenBMS::update() {
  this->due_ |= 1 << REQUEST_REALTIME;
  // Identification is read until both replies have been received once.
  if (!this->info_done_)
    this->due_ |= (1 << REQUEST_MANUFACTURER) | (1 << REQUEST_SERIAL);
  if (!this->slow_started_ || millis() - this->last_slow_ >= this->slow_interval_) {
    this->slow_started_ = true;
    this->last_slow_ = millis();
    this->due_ |= (1 << REQUEST_CAPACITY) | (1 << REQUEST_COUNTERS);
  }
}

bool DarenBMS::next_request(std::string &request) {
  if (this->due_ == 0)
    return false;
  uint8_t next = REQUEST_REALTIME;
  while (!(this->due_ & (1 << next)))
    next++;
  this->due_ &= ~(1 << next);
  this->pending_ = next;

  char group[3];
  snprintf(group, sizeof(group), "%02X", this->address_);
  const std::string adr(group);
  switch (next) {
    case REQUEST_REALTIME:
      request = daren::build_request(this->address_, daren::CID2_REALTIME, adr);
      break;
    case REQUEST_MANUFACTURER:
      request = daren::build_request(this->address_, daren::CID2_MANUFACTURER, "");
      break;
    case REQUEST_SERIAL:
      // group, operation (read), module, function id, function length
      request = daren::build_request(this->address_, daren::CID2_PARAMETERS, adr + "0103FF00");
      break;
    case REQUEST_CAPACITY:
      request = daren::build_request(this->address_, daren::CID2_PARAMETERS, adr + "0104FF00");
      break;
    default:
      request = daren::build_request(this->address_, daren::CID2_COUNTERS, adr + "01");
      break;
  }
  return true;
}

void DarenBMS::on_reply(const std::string &info) {
  bool ok = false;
  switch (this->pending_) {
    case REQUEST_REALTIME: {
      daren::Realtime data;
      if ((ok = daren::parse_realtime(info, data))) {
        this->failures_ = 0;
        this->publish_realtime_(data);
      }
      break;
    }
    case REQUEST_MANUFACTURER: {
      daren::Manufacturer data;
      if ((ok = daren::parse_manufacturer(info, data))) {
#ifdef USE_TEXT_SENSOR
        PUBLISH(software_version_text_sensor_, data.software_version);
        PUBLISH(model_text_sensor_, data.product_code + " " + data.project_code + " " + data.hardware_type);
#endif
      }
      break;
    }
    case REQUEST_SERIAL: {
      std::string serial;
      if ((ok = daren::parse_serial_number(info, serial))) {
        this->info_done_ = true;
#ifdef USE_TEXT_SENSOR
        PUBLISH(serial_number_text_sensor_, serial);
#endif
      }
      break;
    }
    case REQUEST_CAPACITY: {
      daren::Capacity data;
      if ((ok = daren::parse_capacity(info, data)))
        this->publish_capacity_(data);
      break;
    }
    default: {
      uint16_t counters[daren::COUNTER_COUNT];
      if ((ok = daren::parse_counters(info, counters)))
        this->publish_counters_(counters);
      break;
    }
  }
  if (!ok) {
    ESP_LOGW(TAG, "Pack 0x%02X: unexpected payload for request %u (%u characters)", this->address_,
             this->pending_, (unsigned) info.size());
    this->on_failure();
  }
}

void DarenBMS::on_failure() {
  // Optional services may not exist on every firmware: only 0x42 drives the online state.
  if (this->pending_ != REQUEST_REALTIME)
    return;
  if (this->failures_ < MAX_FAILURES && ++this->failures_ == MAX_FAILURES) {
    ESP_LOGW(TAG, "Pack 0x%02X is offline", this->address_);
    this->set_offline_();
  }
}

void DarenBMS::set_offline_() {
  this->info_done_ = false;  // the pack may be replaced while offline
#ifdef USE_BINARY_SENSOR
  PUBLISH(online_binary_sensor_, false);
#endif
#ifdef USE_SENSOR
  if (this->voltage_sensor_ != nullptr)
    this->voltage_sensor_->publish_state(NAN);
  if (this->current_sensor_ != nullptr)
    this->current_sensor_->publish_state(NAN);
  if (this->power_sensor_ != nullptr)
    this->power_sensor_->publish_state(NAN);
  if (this->state_of_charge_sensor_ != nullptr)
    this->state_of_charge_sensor_->publish_state(NAN);
  if (this->state_of_health_sensor_ != nullptr)
    this->state_of_health_sensor_->publish_state(NAN);
  if (this->remaining_capacity_sensor_ != nullptr)
    this->remaining_capacity_sensor_->publish_state(NAN);
  if (this->full_capacity_sensor_ != nullptr)
    this->full_capacity_sensor_->publish_state(NAN);
  if (this->cycle_count_sensor_ != nullptr)
    this->cycle_count_sensor_->publish_state(NAN);
  if (this->min_cell_voltage_sensor_ != nullptr)
    this->min_cell_voltage_sensor_->publish_state(NAN);
  if (this->max_cell_voltage_sensor_ != nullptr)
    this->max_cell_voltage_sensor_->publish_state(NAN);
  if (this->delta_cell_voltage_sensor_ != nullptr)
    this->delta_cell_voltage_sensor_->publish_state(NAN);
  if (this->ambient_temperature_sensor_ != nullptr)
    this->ambient_temperature_sensor_->publish_state(NAN);
  if (this->pack_temperature_sensor_ != nullptr)
    this->pack_temperature_sensor_->publish_state(NAN);
  if (this->mos_temperature_sensor_ != nullptr)
    this->mos_temperature_sensor_->publish_state(NAN);
  for (auto *sensor : this->cell_voltage_sensors_) {
    if (sensor != nullptr)
      sensor->publish_state(NAN);
  }
  for (auto *sensor : this->temperature_sensors_) {
    if (sensor != nullptr)
      sensor->publish_state(NAN);
  }
#endif
}

void DarenBMS::publish_realtime_(const daren::Realtime &data) {
  float min_cell = data.cell[0], max_cell = data.cell[0];
  for (size_t i = 1; i < data.cell_count; i++) {
    min_cell = std::min(min_cell, data.cell[i]);
    max_cell = std::max(max_cell, data.cell[i]);
  }
#ifdef USE_SENSOR
  PUBLISH(voltage_sensor_, data.voltage);
  PUBLISH(current_sensor_, data.current);
  PUBLISH(power_sensor_, data.voltage * data.current);
  PUBLISH(state_of_charge_sensor_, data.soc);
  PUBLISH(state_of_health_sensor_, data.soh);
  PUBLISH(remaining_capacity_sensor_, data.remaining_capacity);
  PUBLISH(full_capacity_sensor_, data.full_capacity);
  PUBLISH(cycle_count_sensor_, data.cycles);
  PUBLISH(min_cell_voltage_sensor_, min_cell);
  PUBLISH(max_cell_voltage_sensor_, max_cell);
  PUBLISH(delta_cell_voltage_sensor_, max_cell - min_cell);
  PUBLISH(ambient_temperature_sensor_, data.ambient_temperature);
  PUBLISH(pack_temperature_sensor_, data.pack_temperature);
  PUBLISH(mos_temperature_sensor_, data.mos_temperature);
  for (size_t i = 0; i < CELL_SENSORS && i < data.cell_count; i++)
    PUBLISH(cell_voltage_sensors_[i], data.cell[i]);
  for (size_t i = 0; i < TEMPERATURE_SENSORS && i < data.temperature_count; i++)
    PUBLISH(temperature_sensors_[i], data.temperature[i]);
#endif

  const daren::Flags flags = daren::decode_flags(data);
#ifdef USE_BINARY_SENSOR
  const uint16_t fet = data.status[daren::STATUS_FET];
  PUBLISH(online_binary_sensor_, true);
  PUBLISH(discharge_mosfet_binary_sensor_, (fet & (this->swap_mosfet_bits_ ? 0x02 : 0x01)) != 0);
  PUBLISH(charge_mosfet_binary_sensor_, (fet & (this->swap_mosfet_bits_ ? 0x01 : 0x02)) != 0);
  PUBLISH(balancing_binary_sensor_, data.balance_mask() != 0);
  PUBLISH(protection_binary_sensor_, flags.protection);
  PUBLISH(alarm_binary_sensor_, flags.alarm);
#endif
#ifdef USE_TEXT_SENSOR
  std::string cells;
  for (size_t i = 0; i < daren::MAX_CELLS; i++) {
    if (data.balance_mask() & (1UL << i)) {
      if (!cells.empty())
        cells += ",";
      cells += std::to_string(i + 1);
    }
  }
  // Home Assistant limits a state to 255 characters. Only publish on change.
  const std::string alarms = flags.text.empty() ? "none" : flags.text.substr(0, 255);
  if (this->alarms_text_sensor_ != nullptr && this->alarms_text_sensor_->state != alarms)
    this->alarms_text_sensor_->publish_state(alarms);
  if (cells.empty())
    cells = "none";
  if (this->balancing_cells_text_sensor_ != nullptr && this->balancing_cells_text_sensor_->state != cells)
    this->balancing_cells_text_sensor_->publish_state(cells);
#endif
}

void DarenBMS::publish_capacity_(const daren::Capacity &data) {
#ifdef USE_SENSOR
  PUBLISH(design_capacity_sensor_, data.design_capacity);
  PUBLISH(total_charge_capacity_sensor_, data.total_charge_capacity);
  PUBLISH(total_discharge_capacity_sensor_, data.total_discharge_capacity);
  PUBLISH(total_charge_energy_sensor_, data.total_charge_energy);
  PUBLISH(total_discharge_energy_sensor_, data.total_discharge_energy);
#endif
}

void DarenBMS::publish_counters_(const uint16_t (&counters)[daren::COUNTER_COUNT]) {
#ifdef USE_SENSOR
  PUBLISH(overcharge_protection_count_sensor_, counters[0]);
  PUBLISH(overdischarge_protection_count_sensor_, counters[1]);
  PUBLISH(overcurrent_protection_count_sensor_, counters[2]);
  PUBLISH(temperature_protection_count_sensor_, counters[3]);
  PUBLISH(short_circuit_protection_count_sensor_, counters[4]);
  PUBLISH(mos_temperature_protection_count_sensor_, counters[5]);
  PUBLISH(ambient_high_temperature_protection_count_sensor_, counters[6]);
  PUBLISH(ambient_low_temperature_protection_count_sensor_, counters[7]);
#endif
}

}  // namespace daren_bms
}  // namespace esphome
