#include "lte_scanner.h"

#include <cstdio>
#include <cstring>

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
  lte_result result;
  if (!lte_engine_poll(&result) || result.carrier >= this->carriers_.size())
    return;
  this->carriers_[result.carrier]->publish(result);
  this->add_to_list_(result);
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
                "  Measurement timeout: %u s",
                static_cast<unsigned>(this->scan_interval_ / 1000),
                static_cast<unsigned>(this->retry_interval_ / 1000), this->measurement_gain_,
                static_cast<unsigned>(this->measurement_timeout_));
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
