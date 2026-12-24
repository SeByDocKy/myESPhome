#include "teleinfo.h"
#include "esphome/core/log.h"

#include <cstdio>
#include <cstdlib>

namespace esphome::teleinfo {

ESPHOME_LOG_TAG(TAG, "teleinfo");

/* Helpers */
static int get_field(char *dest, uint8_t *buf_start, uint8_t *buf_end, int sep, int max_len) {
  uint8_t *field_end;
  int len;

  field_end = static_cast<uint8_t *>(memchr(buf_start, sep, buf_end - buf_start));
  if (!field_end)
    return 0;
  len = field_end - buf_start;
  if (len >= max_len)
    return len;
  memcpy(dest, buf_start, len);
  dest[len] = '\0';

  return len;
}
/* TeleInfo methods */
bool TeleInfo::check_crc_(const uint8_t *grp, const uint8_t *grp_end) {
  int grp_len = grp_end - grp;
  if (grp_len < this->checksum_area_end_) {
    ESP_LOGE(TAG, "Empty or too short group");
    return false;
  }
  uint8_t raw_crc = grp[grp_len - 1];
  uint8_t crc_tmp = sum_bytes(grp, grp_len - this->checksum_area_end_);

  crc_tmp &= 0x3F;
  crc_tmp += 0x20;
  if (raw_crc != crc_tmp) {
    ESP_LOGE(TAG, "bad crc: got %d except %d", raw_crc, crc_tmp);
    crc_errors_++;
    return false;
  }

  return true;
}
bool TeleInfo::read_chars_until_(bool drop, uint8_t c) {
  uint8_t received;
  int j = 0;

  while (available() > 0 && j < 128) {
    j++;
    if (!read_byte(&received))
      break;
    if (received == c)
      return true;
    if (drop)
      continue;
    /*
     * A frame never contains STX: seeing one while collecting means the end of the previous
     * frame was lost (UART overflow). Drop the partial frame and resynchronise on this one.
     */
    if (received == 0x2) {
      buf_index_ = 0;
      partial_frames_++;
      continue;
    }
    /*
     * Internal buffer is full, switch to OFF mode.
     * Data will be retrieved on next update.
     */
    if (buf_index_ >= (MAX_BUF_SIZE - 1)) {
      ESP_LOGW(TAG, "Internal buffer full");
      buffer_overflows_++;
      if (estimation_enabled_) {
        // Continuous mode has no update() to restart the state machine: resynchronise right away
        buf_index_ = 0;
        state_ = STATE_ON;
      } else {
        state_ = STATE_OFF;
      }
      return false;
    }
    buf_[buf_index_++] = received;
  }

  return false;
}
void TeleInfo::setup() {
  // Continuous mode (power estimation) never goes back to STATE_OFF
  state_ = estimation_enabled_ ? STATE_ON : STATE_OFF;
  buf_index_ = 0;
}
void TeleInfo::update() {
  if (this->estimation_enabled_) {
    // Continuous mode: the state machine never stops, just let the next frame publish the tags
    this->publish_pending_ = true;
    return;
  }
  if (state_ == STATE_OFF) {
    buf_index_ = 0;
    state_ = STATE_ON;
  }
}
void TeleInfo::loop() {
  switch (state_) {
    case STATE_OFF:
      break;
    case STATE_ON:
      /* Dequeue chars until start frame (0x2) */
      if (read_chars_until_(true, 0x2)) {
        buf_index_ = 0;
        state_ = START_FRAME_RECEIVED;
      }
      break;
    case START_FRAME_RECEIVED:
      /* Dequeue chars until end frame (0x3) */
      if (read_chars_until_(false, 0x3)) {
        // Timestamp taken before parsing, so that the parsing time does not jitter the frame period
        frame_end_ms_ = millis();
        state_ = END_FRAME_RECEIVED;
      }
      break;
    case END_FRAME_RECEIVED:
      uint8_t *buf_finger;
      uint8_t *grp_end;
      uint8_t *buf_end;
      int field_len;

      buf_finger = buf_;
      buf_end = buf_ + buf_index_;
      const bool publish_tags = !estimation_enabled_ || publish_pending_;
      have_apparent_ = false;
      energy_sum_wh_ = 0;
      energy_found_ = 0;

      /* Each frame is composed of multiple groups starting by 0xa(Line Feed) and ending by
       * 0xd ('\r').
       *
       * Historical mode: each group contains tag, data and a CRC separated by 0x20 (Space)
       * 0xa | Tag | 0x20 | Data | 0x20 | CRC | 0xd
       *     ^^^^^^^^^^^^^^^^^^^^
       * Checksum is computed on the above in historical mode.
       *
       * Standard mode: each group contains tag, data and a CRC separated by 0x9 (\t)
       * 0xa | Tag | 0x9 | Data | 0x9 | CRC | 0xd
       *     ^^^^^^^^^^^^^^^^^^^^^^^^^
       * Checksum is computed on the above in standard mode.
       *
       * Note that some Tags may have a timestamp in Standard mode. In this case
       * the group would looks like this:
       * 0xa | Tag | 0x9 | Timestamp | 0x9 | Data | 0x9 | CRC | 0xd
       *
       * The DATE tag is a special case. The group looks like this
       * 0xa | Tag | 0x9 | Timestamp | 0x9 | 0x9 | CRC | 0xd
       *
       */
      while ((buf_finger = static_cast<uint8_t *>(memchr(buf_finger, (int) 0xa, buf_end - buf_finger)))) {
        /*
         * Make sure timestamp is nullified between each tag as some tags don't
         * have a timestamp
         */
        timestamp_[0] = '\0';
        /* Point to the first char of the group after 0xa */
        buf_finger += 1;

        /* Group len */
        grp_end = static_cast<uint8_t *>(memchr(buf_finger, 0xd, buf_end - buf_finger));
        if (!grp_end) {
          ESP_LOGE(TAG, "No group found");
          break;
        }

        if (!check_crc_(buf_finger, grp_end))
          continue;

        /* Get tag */
        field_len = get_field(tag_, buf_finger, grp_end, separator_, MAX_TAG_SIZE);
        if (!field_len || field_len >= MAX_TAG_SIZE) {
          ESP_LOGE(TAG, "Invalid tag.");
          continue;
        }

        /* Advance buf_finger to after the tag and the separator. */
        buf_finger += field_len + 1;

        /*
         * If there is two separators and the tag is not equal to "DATE" or
         * historical mode is not in use (separator_ != 0x20), it means there is a
         * timestamp to read first.
         */
        if (std::count(buf_finger, grp_end, separator_) == 2 && strcmp(tag_, "DATE") != 0 && separator_ != 0x20) {
          field_len = get_field(timestamp_, buf_finger, grp_end, separator_, MAX_TIMESTAMP_SIZE);
          if (!field_len || field_len >= MAX_TIMESTAMP_SIZE) {
            ESP_LOGE(TAG, "Invalid timestamp for tag %s", tag_);
            continue;
          }

          /* Advance buf_finger to after the first data and the separator. */
          buf_finger += field_len + 1;
        }

        field_len = get_field(val_, buf_finger, grp_end, separator_, MAX_VAL_SIZE);
        if (!field_len || field_len >= MAX_VAL_SIZE) {
          ESP_LOGE(TAG, "Invalid value for tag %s", tag_);
          continue;
        }

        /* Resume after the group's 0xd; grp_end < buf_end, so this stays in bounds. */
        buf_finger = grp_end + 1;

        if (estimation_enabled_)
          collect_estimator_input_(tag_, val_);
        if (publish_tags)
          publish_value_(std::string(tag_), std::string(val_));
      }
      if (estimation_enabled_) {
        publish_pending_ = false;
        publish_diagnostics_(frame_end_ms_);
        run_estimator_(frame_end_ms_);
        // Keep reading: the next STX starts a new frame
        buf_index_ = 0;
        state_ = STATE_ON;
      } else {
        state_ = STATE_OFF;
      }
      break;
  }
}
void TeleInfo::publish_value_(const std::string &tag, const std::string &val) {
  for (auto *element : teleinfo_listeners_) {
    if (tag != element->tag)
      continue;
    element->publish_val(val);
  }
}
void TeleInfo::dump_config() {
  ESP_LOGCONFIG(TAG, "TeleInfo:");
  if (this->estimation_enabled_) {
    ESP_LOGCONFIG(TAG, "  Power estimation: enabled (continuous frame reading)");
    ESP_LOGCONFIG(TAG, "    Apparent power tag: %s", this->apparent_power_tag_.c_str());
    for (const auto &t : this->energy_tags_)
      ESP_LOGCONFIG(TAG, "    Energy tag: %s", t.c_str());
    if (this->subscribed_power_override_ > 0)
      ESP_LOGCONFIG(TAG, "    Subscribed power: %" PRIu32 " VA (configured)", this->subscribed_power_override_);
    else
      ESP_LOGCONFIG(TAG, "    Subscribed power: from the TIC (PREF/PCOUP/ISOUSC)");
  }
  for (auto *listener : this->teleinfo_listeners_)
    listener->dump_child_config();
}
TeleInfo::TeleInfo(bool historical_mode) {
  if (historical_mode) {
    /*
     * Historical mode doesn't contain last separator between checksum and data.
     */
    checksum_area_end_ = 2;
    separator_ = 0x20;
  } else {
    checksum_area_end_ = 1;
    separator_ = 0x9;
  }
}
/* ---- Power estimation ---- */
void TeleInfo::enable_power_estimation(const std::string &apparent_power_tag, uint8_t default_cosphi_percent,
                                       uint8_t samples, uint8_t min_wh) {
  this->estimation_enabled_ = true;
  this->apparent_power_tag_ = apparent_power_tag;
  this->estimator_.configure(default_cosphi_percent / 100.0f, samples, min_wh);
}

// Called for every valid group of every frame
void TeleInfo::collect_estimator_input_(const char *tag, const char *val) {
  char *end = nullptr;
  if (this->apparent_power_tag_ == tag) {
    unsigned long v = strtoul(val, &end, 10);
    if (end != val) {
      this->apparent_va_ = static_cast<uint32_t>(v);
      this->have_apparent_ = true;
    }
    return;
  }
  for (const auto &t : this->energy_tags_) {
    if (t == tag) {
      unsigned long long v = strtoull(val, &end, 10);
      if (end != val) {
        this->energy_sum_wh_ += v;
        this->energy_found_++;
      }
      return;
    }
  }
  // Subscribed power, only needed when not configured: standard mode PREF/PCOUP are in kVA,
  // historical ISOUSC is in A (x 200 V as the reference voltage)
  if (this->subscribed_power_override_ == 0) {
    if (strcmp(tag, "PREF") == 0 || strcmp(tag, "PCOUP") == 0) {
      unsigned long v = strtoul(val, &end, 10);
      if (end != val && v > 0)
        this->subscribed_from_tic_ = static_cast<uint32_t>(v) * 1000;
    } else if (strcmp(tag, "ISOUSC") == 0 && this->subscribed_from_tic_ == 0) {
      unsigned long v = strtoul(val, &end, 10);
      if (end != val && v > 0)
        this->subscribed_from_tic_ = static_cast<uint32_t>(v) * 200;
    }
  }
}

// Link quality indicators, published for every received frame (even when the estimators skip it)
void TeleInfo::publish_diagnostics_(uint32_t frame_end_ms) {
  if (this->have_last_frame_) {
    this->publish_virtual_(VTAG_FRAME_PERIOD, static_cast<float>(frame_end_ms - this->last_frame_ms_) / 1000.0f, "%.2f");
  }
  this->have_last_frame_ = true;
  this->last_frame_ms_ = frame_end_ms;
  this->publish_virtual_(VTAG_CRC_ERRORS, static_cast<float>(this->crc_errors_), "%.0f");
  this->publish_virtual_(VTAG_LOST_FRAMES, static_cast<float>(this->partial_frames_ + this->buffer_overflows_), "%.0f");
  this->publish_virtual_(VTAG_ESTIMATOR_RESTARTS, static_cast<float>(this->estimator_restarts_), "%.0f");
}

void TeleInfo::publish_virtual_(const char *tag, float value, const char *fmt) {
  char buf[24];
  snprintf(buf, sizeof(buf), fmt, value);
  this->publish_value_(std::string(tag), std::string(buf));
}

void TeleInfo::run_estimator_(uint32_t frame_end_ms) {
  // Every input must be present in this frame, otherwise the sample is skipped (the estimator
  // detects the resulting gap and restarts its accumulation)
  if (!this->have_apparent_ || this->energy_found_ != this->energy_tags_.size() || this->energy_tags_.empty())
    return;
  this->estimator_.set_subscribed_power(this->subscribed_power_override_ > 0 ? this->subscribed_power_override_
                                                                           : this->subscribed_from_tic_);
  const auto &o = this->estimator_.on_frame(frame_end_ms, this->apparent_va_, this->energy_sum_wh_);
  if (o.restarted)
    this->estimator_restarts_++;
  if (o.restarted)
    ESP_LOGW(TAG, "Estimators restarted: frame period %" PRIu32 " ms, index step %" PRId64 " Wh", o.period_ms,
             o.energy_step_wh);
  ESP_LOGV(TAG, "S=%" PRIu32 " VA, index=%" PRIu64 " Wh, period=%" PRIu32 " ms, dE=%" PRId64 " Wh", this->apparent_va_,
           this->energy_sum_wh_, o.period_ms, o.energy_step_wh);
  if (o.cosphi_valid)
    this->publish_virtual_(VTAG_COSPHI, o.cosphi, "%.3f");
  if (o.p_cosphi_valid)
    this->publish_virtual_(VTAG_P_COSPHI, o.p_cosphi, "%.1f");
  if (o.p_edge_valid)
    this->publish_virtual_(VTAG_P_EDGE, o.p_edge, "%.1f");
  if (o.p_fusion_valid)
    this->publish_virtual_(VTAG_P_FUSION, o.p_fusion, "%.1f");
}

void TeleInfo::register_teleinfo_listener(TeleInfoListener *listener) { teleinfo_listeners_.push_back(listener); }

}  // namespace esphome::teleinfo
