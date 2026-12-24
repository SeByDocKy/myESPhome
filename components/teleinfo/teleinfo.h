#pragma once

#include "esphome/core/component.h"
#include "esphome/components/uart/uart.h"

#include "power_estimator.h"

#include <string>
#include <vector>

namespace esphome::teleinfo {
/*
 * 198 bytes should be enough to contain a full session in historical mode with
 * three phases. But go with 1024 just to be sure.
 */
static const uint8_t MAX_TAG_SIZE = 64;
static const uint16_t MAX_VAL_SIZE = 256;
static const uint16_t MAX_BUF_SIZE = 2048;
static const uint16_t MAX_TIMESTAMP_SIZE = 14;

// Virtual tags published by the power estimators (never sent by the meter itself)
static const char *const VTAG_COSPHI = "cosphi";
static const char *const VTAG_P_COSPHI = "active_power_cosphi";
static const char *const VTAG_P_EDGE = "active_power_edge";
static const char *const VTAG_P_FUSION = "active_power_fusion";
// Link quality indicators, published at every received frame when power_estimation is enabled
static const char *const VTAG_FRAME_PERIOD = "frame_period";
static const char *const VTAG_CRC_ERRORS = "crc_errors";
static const char *const VTAG_LOST_FRAMES = "lost_frames";
static const char *const VTAG_ESTIMATOR_RESTARTS = "estimator_restarts";

class TeleInfoListener {
 public:
  std::string tag;
  virtual void publish_val(const std::string &val) {};
  // Called from the hub's dump_config()
  virtual void dump_child_config() {}
};
class TeleInfo final : public PollingComponent, public uart::UARTDevice {
 public:
  TeleInfo(bool historical_mode);
  void register_teleinfo_listener(TeleInfoListener *listener);
  void loop() override;
  void setup() override;
  void update() override;
  void dump_config() override;
  std::vector<TeleInfoListener *> teleinfo_listeners_{};

  // Power estimation (optional). Calling enable_power_estimation() switches the hub to
  // continuous reading: every frame is parsed so that the estimators see ~1 s samples, while
  // the regular tag sensors are still published once per update_interval.
  void enable_power_estimation(const std::string &apparent_power_tag, uint8_t default_cosphi_percent, uint8_t samples,
                               uint8_t min_wh);
  void configure_fusion(float tau_s, float max_gain, float injection_w, float min_w) {
    this->estimator_.configure_fusion(tau_s, max_gain, injection_w, min_w);
  }
  void add_energy_tag(const std::string &tag) { this->energy_tags_.push_back(tag); }
  void set_subscribed_power(uint32_t va) { this->subscribed_power_override_ = va; }

 protected:
  int checksum_area_end_;
  int separator_;
  uint8_t buf_[MAX_BUF_SIZE];
  uint32_t buf_index_{0};
  char tag_[MAX_TAG_SIZE];
  char val_[MAX_VAL_SIZE];
  char timestamp_[MAX_TIMESTAMP_SIZE];
  enum State {
    STATE_OFF,
    STATE_ON,
    START_FRAME_RECEIVED,
    END_FRAME_RECEIVED,
  } state_{STATE_OFF};
  bool read_chars_until_(bool drop, uint8_t c);
  bool check_crc_(const uint8_t *grp, const uint8_t *grp_end);
  void publish_value_(const std::string &tag, const std::string &val);
  void publish_virtual_(const char *tag, float value, const char *fmt);
  void collect_estimator_input_(const char *tag, const char *val);
  void run_estimator_(uint32_t frame_end_ms);
  void publish_diagnostics_(uint32_t frame_end_ms);

  // ---- power estimation ----
  bool estimation_enabled_{false};
  bool publish_pending_{false};  // continuous mode: tag sensors publish on the next frame
  PowerEstimator estimator_;
  std::string apparent_power_tag_;
  std::vector<std::string> energy_tags_;
  uint32_t subscribed_power_override_{0};
  uint32_t frame_end_ms_{0};
  // per-frame inputs
  bool have_apparent_{false};
  uint32_t apparent_va_{0};
  uint64_t energy_sum_wh_{0};
  uint8_t energy_found_{0};
  uint32_t subscribed_from_tic_{0};
  // link quality counters
  uint32_t crc_errors_{0};
  uint32_t partial_frames_{0};
  uint32_t buffer_overflows_{0};
  uint32_t estimator_restarts_{0};
  bool have_last_frame_{false};
  uint32_t last_frame_ms_{0};
};
}  // namespace esphome::teleinfo
