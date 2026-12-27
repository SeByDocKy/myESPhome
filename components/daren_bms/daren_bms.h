#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/daren/daren.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

#include <string>

namespace esphome {
namespace daren_bms {

static const size_t CELL_SENSORS = 16;
static const size_t TEMPERATURE_SENSORS = 4;

class DarenBMS : public PollingComponent, public Parented<daren::DarenHub>, public daren::DarenClient {
#ifdef USE_SENSOR
  SUB_SENSOR(voltage)
  SUB_SENSOR(current)
  SUB_SENSOR(power)
  SUB_SENSOR(state_of_charge)
  SUB_SENSOR(state_of_health)
  SUB_SENSOR(remaining_capacity)
  SUB_SENSOR(full_capacity)
  SUB_SENSOR(cycle_count)
  SUB_SENSOR(min_cell_voltage)
  SUB_SENSOR(max_cell_voltage)
  SUB_SENSOR(delta_cell_voltage)
  SUB_SENSOR(ambient_temperature)
  SUB_SENSOR(pack_temperature)
  SUB_SENSOR(mos_temperature)
  SUB_SENSOR(design_capacity)
  SUB_SENSOR(total_charge_capacity)
  SUB_SENSOR(total_discharge_capacity)
  SUB_SENSOR(total_charge_energy)
  SUB_SENSOR(total_discharge_energy)
  SUB_SENSOR(overcharge_protection_count)
  SUB_SENSOR(overdischarge_protection_count)
  SUB_SENSOR(overcurrent_protection_count)
  SUB_SENSOR(temperature_protection_count)
  SUB_SENSOR(short_circuit_protection_count)
  SUB_SENSOR(mos_temperature_protection_count)
  SUB_SENSOR(ambient_high_temperature_protection_count)
  SUB_SENSOR(ambient_low_temperature_protection_count)
#endif
#ifdef USE_BINARY_SENSOR
  SUB_BINARY_SENSOR(online)
  SUB_BINARY_SENSOR(charge_mosfet)
  SUB_BINARY_SENSOR(discharge_mosfet)
  SUB_BINARY_SENSOR(balancing)
  SUB_BINARY_SENSOR(protection)
  SUB_BINARY_SENSOR(alarm)
#endif
#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(serial_number)
  SUB_TEXT_SENSOR(software_version)
  SUB_TEXT_SENSOR(model)
  SUB_TEXT_SENSOR(alarms)
  SUB_TEXT_SENSOR(balancing_cells)
#endif

 public:
#ifdef USE_SENSOR
  void set_cell_voltage_sensor(size_t index, sensor::Sensor *sensor) { this->cell_voltage_sensors_[index] = sensor; }
  void set_temperature_sensor(size_t index, sensor::Sensor *sensor) { this->temperature_sensors_[index] = sensor; }
#endif
  void set_address(uint8_t address) { this->address_ = address; }
  void set_slow_update_interval(uint32_t interval) { this->slow_interval_ = interval; }
  void set_swap_mosfet_bits(bool swap) { this->swap_mosfet_bits_ = swap; }

  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  bool next_request(std::string &request) override;
  void on_reply(const std::string &info) override;
  void on_failure() override;
  uint8_t get_address() const override { return this->address_; }

 protected:
  // Requests waiting to be sent, in order of priority (one bit each).
  enum Request : uint8_t {
    REQUEST_REALTIME = 0,
    REQUEST_MANUFACTURER,
    REQUEST_SERIAL,
    REQUEST_CAPACITY,
    REQUEST_COUNTERS,
    REQUEST_COUNT,
  };

  void publish_realtime_(const daren::Realtime &data);
  void publish_capacity_(const daren::Capacity &data);
  void publish_counters_(const uint16_t (&counters)[daren::COUNTER_COUNT]);
  void set_offline_();

  uint8_t address_{1};
  bool swap_mosfet_bits_{false};
  uint32_t slow_interval_{60000};
  uint32_t last_slow_{0};
  bool slow_started_{false};
  bool info_done_{false};
  uint8_t due_{0};
  uint8_t pending_{REQUEST_REALTIME};
  uint8_t failures_{0};
#ifdef USE_SENSOR
  sensor::Sensor *cell_voltage_sensors_[CELL_SENSORS]{};
  sensor::Sensor *temperature_sensors_[TEMPERATURE_SENSORS]{};
#endif
};

}  // namespace daren_bms
}  // namespace esphome
