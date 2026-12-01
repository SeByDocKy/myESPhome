#pragma once

// VE.Bus framing, broadcast and response decoding, frame building. Plain C++ (no ESPHome / ESP-IDF
// dependency) so that it can be tested on a PC.

#include <cstddef>
#include <cstdint>

namespace esphome {
namespace vebus {

static constexpr size_t MAX_FRAME = 128;
static constexpr uint8_t END_OF_FRAME = 0xFF;
static constexpr uint8_t ESCAPE = 0xFA;
static constexpr uint8_t SYNC_TYPE = 0xFD;
static constexpr uint8_t DATA_TYPE = 0xFE;
static constexpr uint8_t SYNC_MARK = 0x55;

// LED bits of the 0x41 frame
static constexpr uint8_t LED_MAINS = 1 << 0;
static constexpr uint8_t LED_ABSORPTION = 1 << 1;
static constexpr uint8_t LED_BULK = 1 << 2;
static constexpr uint8_t LED_FLOAT = 1 << 3;
static constexpr uint8_t LED_INVERTER = 1 << 4;
static constexpr uint8_t LED_OVERLOAD = 1 << 5;
static constexpr uint8_t LED_LOW_BATTERY = 1 << 6;
static constexpr uint8_t LED_TEMPERATURE = 1 << 7;

enum class FrameType : uint8_t {
  INCOMPLETE,  // no end-of-frame yet
  INVALID,     // too short or too long
  BAD_CHECKSUM,
  SYNC,
  LEDS,     // 0x41
  CHARGER,  // 0x80
  RESPONSE,  // 0x00, answer to one of our requests
  OTHER,    // valid frame, not decoded
};

struct BusData {
  // 0x41 frame
  bool has_leds{false};
  uint8_t led_on{0};
  uint8_t led_blink{0};
  float ac_limit_min{0};
  float ac_limit_max{0};
  float ac_limit_actual{0};
  uint8_t switch_register{0};  // bit0 charger on, bit1 inverter on
  // 0x80 frame
  bool has_charger{false};
  float dc_current{0};
  bool has_temperature{false};
  float temperature{0};
};

// Answer to a request: 83 83 FE nr 00 <id> <code> <data...> checksum FF
struct Response {
  uint8_t id{0};    // echo of the request id
  uint8_t code{0};  // response code
  uint8_t len{0};
  uint8_t data[32]{};
  uint16_t u16(size_t offset) const { return this->data[offset] | (this->data[offset + 1] << 8); }
};

// Build a complete frame for the wire from the bytes that follow the header "98 F7 FE nr".
// "out" must hold at least 2 * len + 8 bytes. Returns the frame length.
inline size_t build_frame(uint8_t *out, uint8_t frame_nr, const uint8_t *payload, size_t len) {
  size_t n = 0;
  out[n++] = 0x98;
  out[n++] = 0xF7;
  out[n++] = DATA_TYPE;
  out[n++] = frame_nr;
  for (size_t i = 0; i < len; i++) {
    if (payload[i] >= ESCAPE) {
      out[n++] = ESCAPE;
      out[n++] = 0x70 | (payload[i] & 0x0F);
    } else {
      out[n++] = payload[i];
    }
  }
  uint8_t checksum = 1;
  for (size_t i = 2; i < n; i++)
    checksum -= out[i];
  if (checksum >= 0xFB) {
    out[n++] = ESCAPE;
    out[n++] = checksum - ESCAPE;
  } else {
    out[n++] = checksum;
  }
  out[n++] = END_OF_FRAME;
  return n;
}

class FrameParser {
 public:
  // Feed one byte. Returns INCOMPLETE until the end-of-frame byte is seen.
  FrameType feed(uint8_t byte, BusData &data) {
    if (this->complete_) {
      this->len_ = 0;
      this->complete_ = false;
      this->overflow_ = false;
    }
    if (this->len_ < MAX_FRAME) {
      this->raw_[this->len_++] = byte;
    } else {
      this->overflow_ = true;
    }
    if (byte != END_OF_FRAME)
      return FrameType::INCOMPLETE;
    this->complete_ = true;
    return this->decode_(data);
  }

  // Valid after feed() returned RESPONSE
  const Response &response() const { return this->response_; }

  // Last complete frame, as received on the wire. Valid until the next feed().
  const uint8_t *raw() const { return this->raw_; }
  size_t length() const { return this->len_; }

 protected:
  FrameType decode_(BusData &data) {
    const uint8_t *r = this->raw_;
    const size_t n = this->len_;
    if (this->overflow_ || n < 6)
      return FrameType::INVALID;

    const bool sync = n == 10 && r[2] == SYNC_TYPE && r[4] == SYNC_MARK;

    // Sum of bytes [2..end] is 0 modulo 256. The 0x55 mark of a sync frame is excluded.
    uint8_t sum = 0;
    for (size_t i = 2; i < n; i++) {
      if (!(sync && i == 4))
        sum += r[i];
    }
    if (sum != 0)
      return FrameType::BAD_CHECKSUM;
    if (sync)
      return FrameType::SYNC;
    // Only frames sent by the inverter (address 83 83) are decoded
    if (r[0] != 0x83 || r[1] != 0x83 || r[2] != DATA_TYPE)
      return FrameType::OTHER;

    uint8_t f[MAX_FRAME];
    const size_t len = destuff_(f);

    if (f[4] == 0x41 && len == 19 && f[5] == 0x10) {
      data.has_leds = true;
      data.led_on = f[6];
      data.led_blink = f[7];
      data.ac_limit_min = u16_(f + 10) * 0.1f;
      data.ac_limit_max = u16_(f + 12) * 0.1f;
      data.ac_limit_actual = u16_(f + 14) * 0.1f;
      data.switch_register = f[16];
      return FrameType::LEDS;
    }
    if (f[4] == 0x80 && len >= 15 && f[5] == 0x80 && (f[6] & 0xFE) == 0x12 && f[8] == 0x80 &&
        (f[11] & 0x10) == 0x10) {
      data.has_charger = true;
      data.dc_current = static_cast<int16_t>(u16_(f + 9)) * 0.1f;
      // Temperature is only present in some variants of this frame
      if ((f[11] & 0xF0) == 0x30 && len >= 18) {
        data.has_temperature = true;
        data.temperature = f[15] * 0.1f;
      }
      return FrameType::CHARGER;
    }
    // len = 4 header + 00 + id + code + data + checksum + FF
    if (f[4] == 0x00 && len >= 9 && len - 9 <= sizeof(this->response_.data)) {
      this->response_.id = f[5];
      this->response_.code = f[6];
      this->response_.len = len - 9;
      for (size_t i = 0; i < len - 9; i++)
        this->response_.data[i] = f[7 + i];
      return FrameType::RESPONSE;
    }
    return FrameType::OTHER;
  }

  // Bytes after the 4-byte header: "FA xx" stands for xx + 0x80
  size_t destuff_(uint8_t *out) const {
    size_t j = 0;
    for (size_t i = 0; i < this->len_; i++) {
      uint8_t c = this->raw_[i];
      if (i >= 4 && c == ESCAPE && i + 1 < this->len_ && this->raw_[i + 1] != END_OF_FRAME)
        c = this->raw_[++i] + 0x80;
      out[j++] = c;
    }
    return j;
  }

  static uint16_t u16_(const uint8_t *p) { return p[0] | (p[1] << 8); }

  Response response_;
  uint8_t raw_[MAX_FRAME]{};
  size_t len_{0};
  bool complete_{false};
  bool overflow_{false};
};

}  // namespace vebus
}  // namespace esphome
