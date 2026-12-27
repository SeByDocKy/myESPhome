#pragma once

#include <string>
#include <vector>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif

#include "lte_radio.h"

namespace esphome::lte_scanner {

// Cells kept in flash, to show them again after a reboot without reading them
static constexpr size_t STORED_CELLS = 32;
struct StoredCell {
  uint32_t khz;
  uint32_t cell_id;
  uint16_t pci, tac;
  char mcc[4], mnc[4];
};
struct StoredCells {
  float board_error;  // the crystal's, offset over carrier frequency
  uint32_t count;
  StoredCell cells[STORED_CELLS];
};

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
  SUB_SENSOR(last_seen_age)
#endif
#ifdef USE_BINARY_SENSOR
  SUB_BINARY_SENSOR(detected)
#endif
#ifdef USE_TEXT_SENSOR
  SUB_TEXT_SENSOR(operator)
  SUB_TEXT_SENSOR(cell_identity)
#endif

  void publish(const lte_result &result);
  // Freshness: a cell of this carrier was detected now; and the periodic update of the entities that show it
  void seen(uint32_t now);
  void update_age(uint32_t now, uint32_t timeout_ms);
  // The cell shown: true if this one differs from it; previous_cell_id gets the former one (0: none)
  bool change_cell(const lte_result &result, uint32_t &previous_cell_id);
  void forget();

 protected:
  void publish_age_(uint32_t minutes);

  const char *name_;
  uint32_t khz_;
  uint16_t nrb_;
  uint32_t last_seen_{0};
  uint32_t age_min_{0};
  uint32_t cell_id_{0};
  char mcc_[4]{};
  char mnc_[4]{};
  bool ever_seen_{false};
  bool detected_{false};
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
  void set_detection_timeout(uint32_t ms) { this->detection_timeout_ = ms; }
  void set_remember_cells(bool remember) { this->remember_cells_ = remember; }
  // carrier, operator (MCC-MNC), cell identity, previous cell identity (0: none), TAC, PCI
  template<typename F> void add_on_cell_callback(F &&callback) {
    this->cell_callback_.add(std::forward<F>(callback));
  }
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
  void restore_cells_();
  void store_cell_(const lte_result &result);

  std::vector<LteCarrier *> carriers_;
  std::vector<lte_result> cells_;
  uint32_t scan_interval_{60000};
  uint32_t retry_interval_{1800000};
  bool suspended_{false};
  uint8_t measurement_gain_{60};
  uint32_t measurement_timeout_{20};
  uint32_t detection_timeout_{900000};
  uint32_t last_age_update_{0};
  bool remember_cells_{true};
  ESPPreferenceObject pref_;
  LazyCallbackManager<void(std::string, std::string, uint32_t, uint32_t, uint16_t, uint16_t)> cell_callback_;
  bool dump_failed_read_{false};
  bool dump_empty_search_{false};
};

class CellTrigger : public Trigger<std::string, std::string, uint32_t, uint32_t, uint16_t, uint16_t> {
 public:
  explicit CellTrigger(LteScanner *parent) {
    parent->add_on_cell_callback([this](const std::string &carrier, const std::string &operator_code, uint32_t cell_id,
                                        uint32_t previous_cell_id, uint16_t tac, uint16_t pci) {
      this->trigger(carrier, operator_code, cell_id, previous_cell_id, tac, pci);
    });
  }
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
