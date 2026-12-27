#include "lte_scanner.h"

#include <cstdio>
#include <cmath>
#include <cstring>

#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif

namespace esphome::lte_scanner {

static const char *const TAG = "lte_scanner";
// Longest state Home Assistant accepts
static constexpr size_t MAX_STATE = 255;

// Messages of the scan task, through the ESPHome logger (UART and API)
static void log_message(int level, const char *message) {
  switch (level) {
    case LTE_LOG_ERROR:
      ESP_LOGE(TAG, "%s", message);
      break;
    case LTE_LOG_WARNING:
      ESP_LOGW(TAG, "%s", message);
      break;
    case LTE_LOG_INFO:
      ESP_LOGI(TAG, "%s", message);
      break;
    default:
      ESP_LOGD(TAG, "%s", message);
  }
}

void LteCarrier::publish(const lte_result &result) {
  char text[16];
#ifdef USE_SENSOR
  if (this->tracking_area_code_sensor_ != nullptr)
    this->tracking_area_code_sensor_->publish_state(result.tac);
  if (this->enb_id_sensor_ != nullptr)
    this->enb_id_sensor_->publish_state(result.cell_id >> 8);
  if (this->sector_id_sensor_ != nullptr)
    this->sector_id_sensor_->publish_state(result.cell_id & 0xFF);
  if (this->pci_sensor_ != nullptr)
    this->pci_sensor_->publish_state(result.pci);
  if (this->detection_score_sensor_ != nullptr)
    this->detection_score_sensor_->publish_state(result.score);
  if (this->frequency_offset_sensor_ != nullptr)
    this->frequency_offset_sensor_->publish_state(result.cfo_hz);
  if (this->signal_strength_sensor_ != nullptr)
    this->signal_strength_sensor_->publish_state(result.signal_db);
  if (this->snr_sensor_ != nullptr)
    this->snr_sensor_->publish_state(result.snr_db);
#endif
#ifdef USE_TEXT_SENSOR
  if (this->operator_text_sensor_ != nullptr) {
    snprintf(text, sizeof(text), "%s-%s", result.mcc, result.mnc);
    this->operator_text_sensor_->publish_state(text);
  }
  if (this->cell_identity_text_sensor_ != nullptr) {
    // 28 bits: a float sensor would round it
    snprintf(text, sizeof(text), "%u", static_cast<unsigned>(result.cell_id));
    this->cell_identity_text_sensor_->publish_state(text);
  }
#endif
}

void LteCarrier::publish_age_(uint32_t minutes) {
  this->age_min_ = minutes;
#ifdef USE_SENSOR
  if (this->last_seen_age_sensor_ != nullptr)
    this->last_seen_age_sensor_->publish_state(minutes);
#endif
}

void LteCarrier::seen(uint32_t now) {
  this->last_seen_ = now;
  this->ever_seen_ = true;
  this->detected_ = true;
  this->publish_age_(0);
#ifdef USE_BINARY_SENSOR
  if (this->detected_binary_sensor_ != nullptr)
    this->detected_binary_sensor_->publish_state(true);
#endif
}

void LteCarrier::update_age(uint32_t now, uint32_t timeout_ms) {
  if (!this->ever_seen_)
    return;
  const uint32_t age = now - this->last_seen_;
  if (age / 60000 != this->age_min_)
    this->publish_age_(age / 60000);
  if (this->detected_ && age >= timeout_ms) {
    this->detected_ = false;
#ifdef USE_BINARY_SENSOR
    if (this->detected_binary_sensor_ != nullptr)
      this->detected_binary_sensor_->publish_state(false);
#endif
  }
}

bool LteCarrier::change_cell(const lte_result &result, uint32_t &previous_cell_id) {
  previous_cell_id = this->cell_id_;
  if (this->cell_id_ == result.cell_id && strcmp(this->mcc_, result.mcc) == 0 && strcmp(this->mnc_, result.mnc) == 0)
    return false;
  this->cell_id_ = result.cell_id;
  memcpy(this->mcc_, result.mcc, sizeof(this->mcc_));
  memcpy(this->mnc_, result.mnc, sizeof(this->mnc_));
  return true;
}

void LteCarrier::forget() {
  this->ever_seen_ = false;
  this->detected_ = false;
  this->cell_id_ = 0;
  this->mcc_[0] = this->mnc_[0] = '\0';
#ifdef USE_SENSOR
  if (this->last_seen_age_sensor_ != nullptr)
    this->last_seen_age_sensor_->publish_state(NAN);
#endif
#ifdef USE_BINARY_SENSOR
  if (this->detected_binary_sensor_ != nullptr)
    this->detected_binary_sensor_->publish_state(false);
#endif
}

// The cells read on earlier boots go to the engine: it reports them once detected
void LteScanner::restore_cells_() {
  StoredCells stored{};
  if (!this->pref_.load(&stored) || stored.count > STORED_CELLS)
    return;
  lte_engine_set_board_error(stored.board_error);
  unsigned restored = 0;
  for (uint32_t i = 0; i < stored.count; i++) {
    const StoredCell &cell = stored.cells[i];
    // By frequency: the carriers may have been reordered or changed
    for (size_t c = 0; c < this->carriers_.size(); c++) {
      if (this->carriers_[c]->get_khz() != cell.khz)
        continue;
      lte_result result{};
      result.carrier = c;
      result.pci = cell.pci;
      result.tac = cell.tac;
      result.cell_id = cell.cell_id;
      memcpy(result.mcc, cell.mcc, sizeof(result.mcc) - 1);
      memcpy(result.mnc, cell.mnc, sizeof(result.mnc) - 1);
      result.signal_db = result.snr_db = NAN;
      lte_engine_add_known(&result);
      restored++;
      break;
    }
  }
  ESP_LOGI(TAG, "%u cells remembered from flash", restored);
}

// Written only when a cell is new or has changed
void LteScanner::store_cell_(const lte_result &result) {
  StoredCells stored{};
  if (!this->pref_.load(&stored) || stored.count > STORED_CELLS)
    stored = StoredCells{};
  StoredCell cell{};
  cell.khz = this->carriers_[result.carrier]->get_khz();
  cell.cell_id = result.cell_id;
  cell.pci = result.pci;
  cell.tac = result.tac;
  memcpy(cell.mcc, result.mcc, sizeof(cell.mcc));
  memcpy(cell.mnc, result.mnc, sizeof(cell.mnc));
  uint32_t at = 0;
  while (at < stored.count && (stored.cells[at].khz != cell.khz || stored.cells[at].pci != cell.pci))
    at++;
  if (at < stored.count && memcmp(&stored.cells[at], &cell, sizeof(cell)) == 0)
    return;
  if (at == STORED_CELLS) {  // full: drop the oldest
    memmove(&stored.cells[0], &stored.cells[1], (STORED_CELLS - 1) * sizeof(cell));
    at--;
  }
  stored.cells[at] = cell;
  if (at >= stored.count)
    stored.count = at + 1;
  if (result.cfo_hz != 0)
    stored.board_error = result.cfo_hz / (cell.khz * 1000.0f);
  if (!this->pref_.save(&stored))
    ESP_LOGW(TAG, "Cannot save the cell to flash");
}

void LteScanner::setup() {
  lte_carrier_config config[LTE_MAX_CARRIERS]{};
  int n = 0;
  for (auto *carrier : this->carriers_) {
    strncpy(config[n].name, carrier->get_name(), sizeof(config[n].name) - 1);
    config[n].khz = carrier->get_khz();
    config[n].nrb = carrier->get_nrb();
    n++;
  }
  lte_engine_set_log(log_message);
  this->pref_ = global_preferences->make_preference<StoredCells>(fnv1_hash("lte_scanner_cells"));
  if (this->remember_cells_)
    this->restore_cells_();
  for (auto *carrier : this->carriers_)
    carrier->forget();
  lte_engine_set_measure_gain(this->measurement_gain_);
  lte_engine_set_measure_timeout(this->measurement_timeout_);
  lte_engine_set_dump(this->dump_failed_read_);
  lte_engine_set_search_dump(this->dump_empty_search_);
  if (!lte_engine_start(config, n, this->scan_interval_, this->retry_interval_)) {
    ESP_LOGE(TAG, "Cannot start the scan task");
    this->mark_failed();
  }
}

void LteScanner::loop() {
#ifdef USE_WIFI
  // Safety net: Wi-Fi enabled without lte_scanner.suspend
  if (!this->suspended_ && wifi::global_wifi_component != nullptr && !wifi::global_wifi_component->is_disabled()) {
    ESP_LOGW(TAG, "Wi-Fi is enabled: scan suspended. Call lte_scanner.suspend before wifi.enable");
    this->suspend();
  }
#endif
  const uint32_t now = millis();
  if (now - this->last_age_update_ >= 5000) {
    this->last_age_update_ = now;
    for (auto *carrier : this->carriers_)
      carrier->update_age(now, this->detection_timeout_);
  }
  lte_result result;
  if (!lte_engine_poll(&result) || result.carrier >= this->carriers_.size())
    return;
  LteCarrier *carrier = this->carriers_[result.carrier];
  carrier->publish(result);
  carrier->seen(now);
  this->add_to_list_(result);
  if (this->remember_cells_)
    this->store_cell_(result);
  uint32_t previous = 0;
  if (carrier->change_cell(result, previous)) {
    this->cell_callback_.call(carrier->get_name(), std::string(result.mcc) + "-" + result.mnc, result.cell_id, previous,
                              result.tac, result.pci);
  }
}

void LteScanner::add_to_list_(const lte_result &result) {
  bool known = false;
  for (auto &cell : this->cells_) {
    if (cell.carrier == result.carrier && cell.pci == result.pci) {
      cell = result;
      known = true;
    }
  }
  if (!known && this->cells_.size() < 32)
    this->cells_.push_back(result);
#ifdef USE_TEXT_SENSOR
  if (this->cells_text_sensor_ == nullptr)
    return;
  std::string list;
  for (const auto &cell : this->cells_) {
    char entry[64];
    snprintf(entry, sizeof(entry), "%s%s %s-%s %u", list.empty() ? "" : "; ",
             this->carriers_[cell.carrier]->get_name(), cell.mcc, cell.mnc, static_cast<unsigned>(cell.cell_id));
    if (list.size() + strlen(entry) > MAX_STATE)
      break;
    list += entry;
  }
  this->cells_text_sensor_->publish_state(list);
#endif
}

void LteScanner::rescan() {
  this->cells_.clear();
  lte_engine_rescan();
  StoredCells stored{};
  if (!this->pref_.save(&stored))
    ESP_LOGW(TAG, "Cannot clear the cells in flash");
  for (auto *carrier : this->carriers_)
    carrier->forget();
#ifdef USE_TEXT_SENSOR
  if (this->cells_text_sensor_ != nullptr)
    this->cells_text_sensor_->publish_state("");
#endif
}

void LteScanner::suspend() {
  this->suspended_ = true;
  // The task lets go between two captures; one burst can take about a second to process
  if (!lte_engine_suspend(3000))
    ESP_LOGW(TAG, "The radio was not released in time");
}

void LteScanner::resume() {
  this->suspended_ = false;
  lte_engine_resume();
}

void LteScanner::dump_config() {
  ESP_LOGCONFIG(TAG,
                "LTE scanner (receive only):\n"
                "  Scan interval: %u s\n"
                "  Retry interval: %u s\n"
                "  Measurement gain: %u\n"
                "  Measurement timeout: %u s\n"
                "  Detection timeout: %u s\n"
                "  Remember cells: %s",
                static_cast<unsigned>(this->scan_interval_ / 1000),
                static_cast<unsigned>(this->retry_interval_ / 1000), this->measurement_gain_,
                static_cast<unsigned>(this->measurement_timeout_),
                static_cast<unsigned>(this->detection_timeout_ / 1000), YESNO(this->remember_cells_));
  for (auto *carrier : this->carriers_) {
    ESP_LOGCONFIG(TAG, "  Carrier %s: %u kHz, %u resource blocks", carrier->get_name(),
                  static_cast<unsigned>(carrier->get_khz()), carrier->get_nrb());
  }
  if (this->dump_failed_read_)
    ESP_LOGCONFIG(TAG, "  Dump of the first failed read: enabled");
  if (this->dump_empty_search_)
    ESP_LOGCONFIG(TAG, "  Dump of empty searches: enabled");
}

}  // namespace esphome::lte_scanner
