#pragma once

#include <string>
#include <vector>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

#include "lte_radio.h"

namespace esphome::lte_scanner {

// One downlink carrier and the entities that show the last cell read on it
class LteCarrier {
 public:
  LteCarrier(const char *name, uint32_t khz, uint16_t nrb) : name_(name), khz_(khz), nrb_(nrb) {}
  const char *get_name() const { return this->name_; }
  uint32_t get_khz() const { return this->khz_; }
  uint16_t get_nrb() const { return this->nrb_; }

#ifdef USE_SENSOR
  SUB_SENSOR(tracking_area_code)
  SUB_SENSOR(enb_id)
  SUB_SENSOR(sector_id)
  SUB_SENSOR(pci)
  SUB_SENSOR(detection_score)
  SUB_SENSOR(frequency_offset)
  SUB_SENSOR(signal_strength)
  SUB_SENSOR(snr)
#endif
#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(operator)
  SUB_TEXT_SENSOR(cell_identity)
#endif

  void publish(const lte_result &result);

 protected:
  const char *name_;
  uint32_t khz_;
  uint16_t nrb_;
};

class LteScanner : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_CONNECTION; }

  void add_carrier(LteCarrier *carrier) { this->carriers_.push_back(carrier); }
  void set_scan_interval(uint32_t ms) { this->scan_interval_ = ms; }
  void set_retry_interval(uint32_t ms) { this->retry_interval_ = ms; }
  void set_measurement_gain(uint8_t gain) { this->measurement_gain_ = gain; }
  void set_measurement_timeout(uint32_t s) { this->measurement_timeout_ = s; }
  void set_dump_failed_read(bool dump) { this->dump_failed_read_ = dump; }
  void set_dump_empty_search(bool dump) { this->dump_empty_search_ = dump; }

  void set_scanning(bool scanning) { lte_engine_set_enabled(scanning); }
  void rescan();
  // Give the radio to the Wi-Fi component (call before wifi.enable), and take it back
  void suspend();
  void resume();

#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(cells)
#endif

 protected:
  void add_to_list_(const lte_result &result);

  std::vector<LteCarrier *> carriers_;
  std::vector<lte_result> cells_;
  uint32_t scan_interval_{60000};
  uint32_t retry_interval_{1800000};
  bool suspended_{false};
  uint8_t measurement_gain_{60};
  uint32_t measurement_timeout_{20};
  bool dump_failed_read_{false};
  bool dump_empty_search_{false};
};

template<typename... Ts> class SuspendAction : public Action<Ts...>, public Parented<LteScanner> {
 public:
  void play(const Ts &...x) override { this->parent_->suspend(); }
};

template<typename... Ts> class ResumeAction : public Action<Ts...>, public Parented<LteScanner> {
 public:
  void play(const Ts &...x) override { this->parent_->resume(); }
};

}  // namespace esphome::lte_scanner
