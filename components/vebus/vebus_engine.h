#pragma once

// Request scheduler: decides what to send in the next transmit slot and decodes
// the answers. Plain C++ (no ESPHome / ESP-IDF dependency) so that it can be
// tested on a PC. Not thread safe: the caller must hold a lock.
//
// Command formats and scaling follow Victron's "Interfacing with VE.Bus
// products - MK2 protocol" and the ESS mode 2/3 documentation.

#include <cmath>
#include <initializer_list>

#include "vebus_proto.h"

namespace esphome {
namespace vebus {

// RAM variable ids
static constexpr uint8_t RAM_AC_IN_VOLTAGE = 0;
static constexpr uint8_t RAM_AC_IN_CURRENT = 1;
static constexpr uint8_t RAM_AC_OUT_VOLTAGE = 2;
static constexpr uint8_t RAM_AC_OUT_CURRENT = 3;
static constexpr uint8_t RAM_BATTERY_VOLTAGE = 4;
static constexpr uint8_t RAM_BATTERY_CURRENT = 5;
static constexpr uint8_t RAM_BATTERY_RIPPLE = 6;
static constexpr uint8_t RAM_AC_OUT_PERIOD = 7;
static constexpr uint8_t RAM_AC_IN_PERIOD = 8;
static constexpr uint8_t RAM_VIRTUAL_SWITCH = 10;
static constexpr uint8_t RAM_IGNORE_AC_INPUT = 11;
static constexpr uint8_t RAM_RELAY = 12;
static constexpr uint8_t RAM_SOC = 13;
static constexpr uint8_t RAM_INVERTER_POWER = 14;
static constexpr uint8_t RAM_AC_IN_POWER = 15;
static constexpr uint8_t RAM_AC_OUT_POWER = 16;
static constexpr uint8_t RAM_COUNT = 17;

static constexpr uint8_t SETTING_AC_INPUT_LIMIT = 6;

// Switch states of the 0x3F command
static constexpr uint8_t SWITCH_OFF = 0x04;
static constexpr uint8_t SWITCH_CHARGER_ONLY = 0x05;
static constexpr uint8_t SWITCH_INVERTER_ONLY = 0x06;
static constexpr uint8_t SWITCH_ON = 0x07;

// Actions of the device state command
static constexpr uint8_t FORCE_ABSORPTION = 2;
static constexpr uint8_t FORCE_FLOAT = 3;

static constexpr uint8_t ESS_ASSISTANT_ID = 5;
static constexpr uint8_t ASSISTANT_RAM_START = 128;
static constexpr uint8_t ASSISTANT_RAM_END = 192;

static constexpr uint32_t RESPONSE_TIMEOUT_MS = 200;
static constexpr uint8_t MAX_ATTEMPTS = 3;
static constexpr uint32_t REQUEST_GAP_MS = 60;
static constexpr uint32_t READ_CYCLE_MS = 1000;
static constexpr uint32_t ESS_REFRESH_MS = 5000;
static constexpr uint32_t DISCOVERY_RETRY_MS = 10000;
static constexpr uint32_t VALUE_MAX_AGE_MS = 5000;

struct RamInfo {
  bool known{false};
  bool supported{false};
  bool is_signed{false};
  bool is_bit{false};
  uint8_t bit{0};
  float scale{1};
  int16_t offset{0};

  static RamInfo decode(uint16_t scale_word, uint16_t offset_word) {
    RamInfo info;
    info.known = true;
    const int16_t sc = static_cast<int16_t>(scale_word);
    if (sc == 0)
      return info;
    info.supported = true;
    if (offset_word == 0x8000) {
      info.is_bit = true;
      info.bit = static_cast<uint8_t>(sc - 1) & 0x0F;
      return info;
    }
    info.is_signed = sc < 0;
    const int32_t s = sc < 0 ? -static_cast<int32_t>(sc) : sc;
    info.scale = s >= 0x4000 ? 1.0f / static_cast<float>(0x8000 - s) : static_cast<float>(s);
    info.offset = static_cast<int16_t>(offset_word);
    return info;
  }

  float apply(uint16_t raw) const {
    if (this->is_bit)
      return (raw >> this->bit) & 1;
    const int32_t value = this->is_signed ? static_cast<int16_t>(raw) : static_cast<int32_t>(raw);
    return this->scale * static_cast<float>(value + this->offset);
  }
};

// Settings use another scale encoding than RAM variables
struct SettingInfo {
  bool known{false};
  float scale{1};
  int16_t offset{0};
  uint16_t minimum{0};
  uint16_t maximum{0};

  float apply(uint16_t raw) const { return this->scale * static_cast<float>(static_cast<int32_t>(raw) + this->offset); }
  uint16_t to_raw(float value) const {
    long raw = lroundf(value / this->scale) - this->offset;
    if (raw < this->minimum)
      raw = this->minimum;
    if (raw > this->maximum)
      raw = this->maximum;
    return static_cast<uint16_t>(raw);
  }
};

struct EngineConfig {
  uint32_t ram_mask{0};  // RAM variables to poll, one bit per id
  bool read_state{false};
  bool read_version{false};
  bool find_ess{false};
  bool read_ac_limit{false};
  uint32_t ess_timeout_ms{60000};  // 0: no timeout
};

struct Values {
  float ram[RAM_COUNT];
  uint32_t ram_ms[RAM_COUNT]{};
  bool has_state{false};
  uint8_t state{0};
  uint8_t substate{0};
  uint32_t state_ms{0};
  bool has_version{false};
  uint32_t version{0};
  bool ess_searched{false};
  uint8_t ess_setpoint_id{0};  // 0: no ESS assistant found
  bool has_ess_flags{false};
  uint16_t ess_flags{0};  // bit0 disable charge, bit1 disable feed-in
  bool has_ac_limit{false};
  float ac_limit{0};
  float ac_limit_min{0};
  float ac_limit_max{0};

  Values() {
    for (float &value : this->ram)
      value = NAN;
  }
};

class Engine {
 public:
  void configure(const EngineConfig &config) { this->config_ = config; }

  // Forget everything: values, device information, pending commands and the ESS setpoint
  void reset() {
    const EngineConfig config = this->config_;
    const uint8_t id = this->next_id_;
    *this = Engine{};
    this->config_ = config;
    this->next_id_ = id;
  }

  const Values &values() const { return this->values_; }
  uint32_t timeouts() const { return this->timeouts_; }
  uint32_t errors() const { return this->errors_; }

  // ---- commands ----
  // Raw setpoint as understood by the ESS assistant: negative takes power from AC input
  void set_ess_setpoint(int16_t raw, uint32_t now) {
    this->ess_active_ = true;
    this->ess_expired_ = false;
    this->ess_value_ = raw;
    this->ess_set_ms_ = now;
    this->ess_dirty_ = true;
    this->ess_attempts_ = 0;
  }
  bool ess_active() const { return this->ess_active_; }
  // True once after the setpoint was replaced by 0 W because it was not renewed in time
  bool take_ess_expired() {
    const bool expired = this->ess_expired_;
    this->ess_expired_ = false;
    return expired;
  }
  void set_switch_state(uint8_t state) { this->switch_pending_ = state; }
  void force_charge_state(uint8_t action) { this->force_pending_ = action; }
  bool set_ac_limit(float amps) {
    if (!this->ac_info_.known)
      return false;
    this->ac_write_raw_ = this->ac_info_.to_raw(amps);
    this->ac_write_pending_ = true;
    return true;
  }
  // bit 0: disable charge, bit 1: disable feed-in
  bool set_ess_flag(uint8_t bit, bool state) {
    if (!this->values_.has_ess_flags)
      return false;
    // Build on the value not yet written, so that two quick changes are both kept
    uint16_t flags = this->flags_pending_ ? this->flags_value_ : this->values_.ess_flags;
    flags = state ? (flags | (1 << bit)) : (flags & ~(1 << bit));
    this->flags_value_ = flags;
    this->flags_pending_ = true;
    return true;
  }
  bool switch_pending() const { return this->switch_pending_ != 0; }

  // ---- scheduling ----
  // True when next_frame() would produce a frame
  bool has_work(uint32_t now) {
    Request request;
    return this->switch_pending_ != 0 || this->select_(now, request);
  }

  // Build the frame to send now. "out" must hold at least 32 bytes. Returns 0 if there is nothing to do.
  size_t next_frame(uint32_t now, uint8_t frame_nr, uint8_t *out) {
    // The switch command has no answer: the 0x41 frame shows its effect
    if (this->switch_pending_ != 0) {
      const uint8_t payload[] = {0x3F, this->switch_pending_, 0x00, 0x00, 0x00};
      this->switch_pending_ = 0;
      this->last_send_ms_ = now;
      return build_frame(out, frame_nr, payload, sizeof(payload));
    }
    Request request;
    if (!this->select_(now, request))
      return 0;
    // Request ids 0xE0..0xEF, so that a late answer is not taken for the current one
    this->next_id_ = 0xE0 | ((this->next_id_ + 1) & 0x0F);
    this->current_ = request;
    this->waiting_ = true;
    // Sent once only: the button has to be pressed again if the frame gets lost
    if (request.kind == Kind::FORCE)
      this->force_pending_ = 0;
    this->last_send_ms_ = now;
    if (request.kind == Kind::ESS_WRITE) {
      this->ess_dirty_ = false;
      this->ess_sent_ms_ = now;
      this->ess_sent_ = true;
    }
    uint8_t payload[3 + 6] = {0x00, this->next_id_, request.command};
    for (uint8_t i = 0; i < request.len; i++)
      payload[3 + i] = request.args[i];
    return build_frame(out, frame_nr, payload, 3 + request.len);
  }

  void on_response(const Response &response, uint32_t now) {
    if (!this->waiting_ || response.id != this->next_id_)
      return;
    const Request &request = this->current_;
    const uint8_t code = response.code;
    // 0x80 unknown command, 0x90 / 0x91 variable or setting not supported, 0x9B access level
    const bool refused = code == 0x80 || code == 0x90 || code == 0x91 || code == 0x9B;
    if (refused)
      this->errors_++;

    switch (request.kind) {
      case Kind::RAM_INFO: {
        if (refused) {
          this->ram_info_[request.index] = RamInfo::decode(0, 0);
        } else if (code == 0x8E && response.len >= 2 && response.u16(0) == 0) {
          // Unsupported variable: no offset is sent
          this->ram_info_[request.index] = RamInfo::decode(0, 0);
        } else if (code == 0x8E && response.len >= 4) {
          // Long format "sc sc of of", or "sc sc 8F of of"
          const size_t offset = (response.len >= 5 && response.data[2] == 0x8F) ? 3 : 2;
          this->ram_info_[request.index] = RamInfo::decode(response.u16(0), response.u16(offset));
        } else {
          return;
        }
        break;
      }
      case Kind::RAM_READ: {
        if (refused)
          break;
        if (code != 0x85 || response.len < 2 * request.len)
          return;
        for (uint8_t i = 0; i < request.len; i++) {
          const uint8_t id = request.args[i];
          this->values_.ram[id] = this->ram_info_[id].apply(response.u16(2 * i));
          this->values_.ram_ms[id] = now;
        }
        break;
      }
      case Kind::STATE:
      case Kind::FORCE: {
        if (refused)
          break;
        if (code != 0x94 || response.len < 2)
          return;
        this->values_.has_state = true;
        this->values_.state = response.data[0];
        this->values_.substate = response.data[1];
        this->values_.state_ms = now;
        break;
      }
      case Kind::VERSION0: {
        if (refused) {
          this->version_failed_ = true;
          break;
        }
        if (code != 0x82 || response.len < 2)
          return;
        if (response.len >= 4) {
          this->values_.version = response.u16(0) | (static_cast<uint32_t>(response.u16(2)) << 16);
          this->values_.has_version = true;
        } else {
          this->version_low_ = response.u16(0);
          this->has_version_low_ = true;
        }
        break;
      }
      case Kind::VERSION1: {
        if (refused) {
          this->version_failed_ = true;
          break;
        }
        if (code != 0x83 || response.len < 2)
          return;
        this->values_.version = this->version_low_ | (static_cast<uint32_t>(response.u16(0)) << 16);
        this->values_.has_version = true;
        break;
      }
      case Kind::ESS_SCAN: {
        if (refused) {
          this->values_.ess_searched = true;
          break;
        }
        if (code != 0x85 || response.len < 2)
          return;
        // Assistant record header: 12-bit assistant id, 4-bit number of words that follow
        const uint16_t header = response.u16(0);
        const uint8_t words = header & 0x0F;
        if (header == 0) {
          this->values_.ess_searched = true;
        } else if ((header >> 4) == ESS_ASSISTANT_ID && words >= 1) {
          this->values_.ess_searched = true;
          this->values_.ess_setpoint_id = this->scan_id_ + 1;
          this->ess_has_flags_word_ = words >= 2;
        } else if (this->scan_id_ + words + 1 >= ASSISTANT_RAM_END) {
          this->values_.ess_searched = true;
        } else {
          this->scan_id_ += words + 1;
        }
        break;
      }
      case Kind::ESS_FLAGS_READ: {
        if (refused) {
          this->ess_has_flags_word_ = false;
          break;
        }
        if (code != 0x85 || response.len < 2)
          return;
        this->values_.ess_flags = response.u16(0);
        this->values_.has_ess_flags = true;
        break;
      }
      case Kind::ESS_WRITE:
        if (!refused && code != 0x87)
          return;
        this->ess_attempts_ = 0;
        break;
      case Kind::ESS_FLAGS_WRITE: {
        if (!refused && code != 0x87)
          return;
        const uint16_t sent = request.args[2] | (request.args[3] << 8);
        if (!refused)
          this->values_.ess_flags = sent;
        // Keep it pending if it was changed again in the meantime
        if (sent == this->flags_value_)
          this->flags_pending_ = false;
        break;
      }
      case Kind::AC_INFO: {
        if (refused) {
          this->ac_info_failed_ = true;
          break;
        }
        // sc offset default min max access
        if (code != 0x89 || response.len < 10)
          return;
        const int16_t sc = static_cast<int16_t>(response.u16(0));
        if (sc == 0) {
          this->ac_info_failed_ = true;
          break;
        }
        this->ac_info_.known = true;
        this->ac_info_.scale = sc > 0 ? static_cast<float>(sc) : -1.0f / static_cast<float>(sc);
        this->ac_info_.offset = static_cast<int16_t>(response.u16(2));
        this->ac_info_.minimum = response.u16(6);
        this->ac_info_.maximum = response.u16(8);
        this->values_.ac_limit_min = this->ac_info_.apply(this->ac_info_.minimum);
        this->values_.ac_limit_max = this->ac_info_.apply(this->ac_info_.maximum);
        break;
      }
      case Kind::AC_READ:
        if (refused)
          break;
        if (code != 0x86 || response.len < 2)
          return;
        this->values_.ac_limit = this->ac_info_.apply(response.u16(0));
        this->values_.has_ac_limit = true;
        break;
      case Kind::AC_WRITE: {
        if (!refused && code != 0x88)
          return;
        const uint16_t sent = request.args[2] | (request.args[3] << 8);
        if (!refused) {
          this->values_.ac_limit = this->ac_info_.apply(sent);
          this->values_.has_ac_limit = true;
        }
        if (sent == this->ac_write_raw_)
          this->ac_write_pending_ = false;
        break;
      }
      default:
        break;
    }
    this->waiting_ = false;
    this->attempts_ = 0;
    this->finish_read_(request.kind);
  }

 protected:
  enum class Kind : uint8_t {
    NONE,
    ESS_WRITE,
    ESS_FLAGS_WRITE,
    AC_WRITE,
    FORCE,
    RAM_INFO,
    AC_INFO,
    VERSION0,
    VERSION1,
    ESS_SCAN,
    RAM_READ,
    STATE,
    ESS_FLAGS_READ,
    AC_READ,
  };

  struct Request {
    Kind kind{Kind::NONE};
    uint8_t command{0};
    uint8_t index{0};  // RAM id for RAM_INFO; number of ids is "len" for RAM_READ
    uint8_t len{0};
    uint8_t args[6]{};
  };

  static Request make_(Kind kind, uint8_t command, std::initializer_list<uint8_t> args) {
    Request request;
    request.kind = kind;
    request.command = command;
    for (uint8_t arg : args)
      request.args[request.len++] = arg;
    return request;
  }

  void timeout_(uint32_t now) {
    this->waiting_ = false;
    this->timeouts_++;
    if (this->current_.kind == Kind::ESS_WRITE) {
      if (++this->ess_attempts_ < MAX_ATTEMPTS)
        this->ess_dirty_ = true;  // else: next try at the normal refresh
      return;
    }
    if (++this->attempts_ < MAX_ATTEMPTS)
      return;
    this->attempts_ = 0;
    this->finish_read_(this->current_.kind);
    // Drop commands which stay unanswered, pause discovery
    switch (this->current_.kind) {
      case Kind::ESS_FLAGS_WRITE:
        this->flags_pending_ = false;
        break;
      case Kind::AC_WRITE:
        this->ac_write_pending_ = false;
        break;
      case Kind::RAM_INFO:
      case Kind::AC_INFO:
      case Kind::VERSION0:
      case Kind::VERSION1:
      case Kind::ESS_SCAN:
        this->discovery_paused_ = true;
        this->discovery_pause_ms_ = now;
        break;
      default:
        break;
    }
  }

  // Choose the next request. Also handles the timeout of the previous one.
  bool select_(uint32_t now, Request &request) {
    if (this->waiting_) {
      if (now - this->last_send_ms_ < RESPONSE_TIMEOUT_MS)
        return false;
      this->timeout_(now);
    }

    // Dead man's switch of the ESS setpoint
    if (this->ess_active_ && this->config_.ess_timeout_ms != 0 && this->ess_value_ != 0 &&
        now - this->ess_set_ms_ >= this->config_.ess_timeout_ms) {
      this->ess_value_ = 0;
      this->ess_dirty_ = true;
      this->ess_expired_ = true;
    }
    const uint8_t ess_id = this->values_.ess_setpoint_id;
    if (this->ess_active_ && ess_id != 0 &&
        (this->ess_dirty_ || !this->ess_sent_ || now - this->ess_sent_ms_ >= ESS_REFRESH_MS)) {
      const uint16_t value = static_cast<uint16_t>(this->ess_value_);
      // Flags 0x02: RAM variable, not stored in EEPROM
      request = make_(Kind::ESS_WRITE, 0x37, {0x02, ess_id, lo_(value), hi_(value)});
      return true;
    }

    if (this->last_send_ms_ != 0 && now - this->last_send_ms_ < REQUEST_GAP_MS)
      return false;

    if (this->flags_pending_ && ess_id != 0) {
      request = make_(Kind::ESS_FLAGS_WRITE, 0x37,
                      {0x02, static_cast<uint8_t>(ess_id + 1), lo_(this->flags_value_), hi_(this->flags_value_)});
      return true;
    }
    if (this->ac_write_pending_) {
      // Flags 0x03: setting, RAM only, so that the EEPROM does not wear out
      request = make_(Kind::AC_WRITE, 0x37,
                      {0x03, SETTING_AC_INPUT_LIMIT, lo_(this->ac_write_raw_), hi_(this->ac_write_raw_)});
      return true;
    }
    if (this->force_pending_ != 0) {
      request = make_(Kind::FORCE, 0x0E, {this->force_pending_, 0x00});
      return true;
    }

    if (this->discovery_paused_ && now - this->discovery_pause_ms_ >= DISCOVERY_RETRY_MS)
      this->discovery_paused_ = false;
    if (!this->discovery_paused_) {
      for (uint8_t id = 0; id < RAM_COUNT; id++) {
        if (this->wants_(id) && !this->ram_info_[id].known) {
          request = make_(Kind::RAM_INFO, 0x36, {id, 0x00});
          request.index = id;
          return true;
        }
      }
      if (this->config_.read_ac_limit && !this->ac_info_.known && !this->ac_info_failed_) {
        request = make_(Kind::AC_INFO, 0x35, {SETTING_AC_INPUT_LIMIT, 0x00});
        return true;
      }
      if (this->config_.read_version && !this->values_.has_version && !this->version_failed_) {
        request = this->has_version_low_ ? make_(Kind::VERSION1, 0x06, {}) : make_(Kind::VERSION0, 0x05, {});
        return true;
      }
      if (this->config_.find_ess && !this->values_.ess_searched) {
        request = make_(Kind::ESS_SCAN, 0x30, {this->scan_id_});
        return true;
      }
    }

    return this->select_read_(now, request);
  }

  // Cyclic reads: RAM variables by groups of 6, device state, ESS flags, AC limit
  bool select_read_(uint32_t now, Request &request) {
    for (uint8_t guard = 0; guard < 2; guard++) {
      if (this->read_step_ == 0) {
        if (this->cycle_started_ && now - this->cycle_ms_ < READ_CYCLE_MS)
          return false;
        this->cycle_started_ = true;
        this->cycle_ms_ = now;
        this->read_step_ = 1;
        this->ram_cursor_ = 0;
      }
      if (this->read_step_ == 1) {
        Request read = make_(Kind::RAM_READ, 0x30, {});
        uint8_t id = this->ram_cursor_;
        for (; id < RAM_COUNT && read.len < 6; id++) {
          if (this->wants_(id) && this->ram_info_[id].known && this->ram_info_[id].supported)
            read.args[read.len++] = id;
        }
        if (read.len != 0) {
          request = read;
          // The cursor moves only once this request is answered or given up
          this->next_cursor_ = id;
          return true;
        }
        this->read_step_ = 2;
      }
      if (this->read_step_ == 2) {
        if (this->config_.read_state) {
          request = make_(Kind::STATE, 0x0E, {0x00, 0x00});
          return true;
        }
        this->read_step_ = 3;
      }
      if (this->read_step_ == 3) {
        if (this->values_.ess_setpoint_id != 0 && this->ess_has_flags_word_) {
          request = make_(Kind::ESS_FLAGS_READ, 0x30, {static_cast<uint8_t>(this->values_.ess_setpoint_id + 1)});
          return true;
        }
        this->read_step_ = 4;
      }
      if (this->read_step_ == 4) {
        if (this->config_.read_ac_limit && this->ac_info_.known) {
          request = make_(Kind::AC_READ, 0x31, {SETTING_AC_INPUT_LIMIT, 0x00});
          return true;
        }
      }
      this->read_step_ = 0;
    }
    return false;
  }

  // Move the read cycle forward after a read has been answered or given up
  void finish_read_(Kind kind) {
    if (kind == Kind::RAM_READ) {
      this->ram_cursor_ = this->next_cursor_;
    } else if (kind == Kind::STATE) {
      this->read_step_ = 3;
    } else if (kind == Kind::ESS_FLAGS_READ) {
      this->read_step_ = 4;
    } else if (kind == Kind::AC_READ) {
      this->read_step_ = 0;
    }
  }

  bool wants_(uint8_t id) const { return (this->config_.ram_mask >> id) & 1; }
  static uint8_t lo_(uint16_t value) { return value & 0xFF; }
  static uint8_t hi_(uint16_t value) { return value >> 8; }

  EngineConfig config_;
  Values values_;
  RamInfo ram_info_[RAM_COUNT];
  SettingInfo ac_info_;

  Request current_;
  bool waiting_{false};
  uint8_t next_id_{0xE0};
  uint8_t attempts_{0};
  uint32_t last_send_ms_{0};
  uint32_t timeouts_{0};
  uint32_t errors_{0};

  bool ess_active_{false};
  bool ess_dirty_{false};
  bool ess_sent_{false};
  bool ess_expired_{false};
  bool ess_has_flags_word_{false};
  int16_t ess_value_{0};
  uint8_t ess_attempts_{0};
  uint32_t ess_set_ms_{0};
  uint32_t ess_sent_ms_{0};

  uint8_t switch_pending_{0};
  uint8_t force_pending_{0};
  bool ac_write_pending_{false};
  uint16_t ac_write_raw_{0};
  bool flags_pending_{false};
  uint16_t flags_value_{0};

  bool discovery_paused_{false};
  uint32_t discovery_pause_ms_{0};
  bool ac_info_failed_{false};
  bool version_failed_{false};
  bool has_version_low_{false};
  uint16_t version_low_{0};
  uint8_t scan_id_{ASSISTANT_RAM_START};

  uint8_t read_step_{0};
  uint8_t ram_cursor_{0};
  uint8_t next_cursor_{0};
  bool cycle_started_{false};
  uint32_t cycle_ms_{0};
};

}  // namespace vebus
}  // namespace esphome
