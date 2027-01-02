#pragma once
// SAMDUO Open API V1.0: framing and CRC. No ESPHome dependency, so it can be unit tested on a PC.
#include <cstddef>
#include <cstdint>
#include <string>

namespace esphome {
namespace samduo {

enum Framing : uint8_t { FRAMING_JSON = 0, FRAMING_RS485 = 1 };

static const uint8_t FRAME_REQUEST = 0x10;
static const uint8_t FRAME_RESPONSE = 0x20;
static const uint8_t FRAME_ERROR = 0x30;
static const uint8_t TARGET_ID = 0x01;
static const size_t MAX_PAYLOAD = 4096;

inline uint16_t crc16_modbus(const uint8_t *data, size_t len, uint16_t crc = 0xFFFF) {
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++)
      crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

// 55 AA | target | source | type | length (LE) | JSON | CRC16-Modbus (LE, over everything before it)
inline std::string wrap_rs485(const std::string &json, uint8_t source_id, uint8_t type = FRAME_REQUEST) {
  std::string out;
  out.reserve(json.size() + 9);
  const uint8_t head[7] = {0x55, 0xAA, TARGET_ID, source_id, type, uint8_t(json.size() & 0xFF),
                           uint8_t(json.size() >> 8)};
  out.append(reinterpret_cast<const char *>(head), sizeof(head));
  out += json;
  const uint16_t crc = crc16_modbus(reinterpret_cast<const uint8_t *>(out.data()), out.size());
  out += char(crc & 0xFF);
  out += char(crc >> 8);
  return out;
}

// Byte-by-byte receiver. feed() returns true when json() holds a complete message.
class FrameParser {
 public:
  void set_framing(Framing framing) { this->framing_ = framing; }
  void reset() {
    this->buf_.clear();
    this->depth_ = 0;
    this->in_string_ = this->escaped_ = false;
  }
  const std::string &json() const { return this->json_; }
  uint8_t type() const { return this->type_; }
  uint32_t crc_errors() const { return this->crc_errors_; }

  bool feed(uint8_t byte) {
    return this->framing_ == FRAMING_RS485 ? this->feed_rs485_(byte) : this->feed_json_(byte);
  }

 protected:
  // Bare concatenated JSON objects: split on brace depth, ignoring braces inside strings.
  bool feed_json_(uint8_t byte) {
    const char c = char(byte);
    if (this->depth_ == 0) {
      if (c != '{')
        return false;  // noise between two objects
      this->buf_.clear();
      this->in_string_ = this->escaped_ = false;
    }
    this->buf_ += c;
    if (this->buf_.size() > MAX_PAYLOAD) {
      this->reset();
      return false;
    }
    if (this->in_string_) {
      if (this->escaped_) {
        this->escaped_ = false;
      } else if (c == '\\') {
        this->escaped_ = true;
      } else if (c == '"') {
        this->in_string_ = false;
      }
      return false;
    }
    if (c == '"') {
      this->in_string_ = true;
    } else if (c == '{') {
      this->depth_++;
    } else if (c == '}' && --this->depth_ == 0) {
      this->json_ = this->buf_;
      this->type_ = FRAME_RESPONSE;
      this->buf_.clear();
      return true;
    }
    return false;
  }

  bool feed_rs485_(uint8_t byte) {
    const size_t n = this->buf_.size();
    if (n == 0 && byte != 0x55)
      return false;
    if (n == 1 && byte != 0xAA) {
      this->buf_.clear();
      if (byte == 0x55)
        this->buf_ += char(byte);
      return false;
    }
    this->buf_ += char(byte);
    if (this->buf_.size() < 7)
      return false;
    const auto *data = reinterpret_cast<const uint8_t *>(this->buf_.data());
    const size_t len = data[5] | (size_t(data[6]) << 8);
    if (len > MAX_PAYLOAD) {
      this->buf_.clear();
      return false;
    }
    if (this->buf_.size() < len + 9)
      return false;
    const uint16_t crc = data[len + 7] | (uint16_t(data[len + 8]) << 8);
    const bool ok = crc == crc16_modbus(data, len + 7);
    const uint8_t type = data[4];
    if (ok)
      this->json_ = this->buf_.substr(7, len);
    else
      this->crc_errors_++;
    this->buf_.clear();
    // Request frames are ignored: a half-duplex transceiver may echo what we send.
    if (!ok || type == FRAME_REQUEST)
      return false;
    this->type_ = type;
    return true;
  }

  Framing framing_{FRAMING_JSON};
  std::string buf_;
  std::string json_;
  uint32_t crc_errors_{0};
  int depth_{0};
  bool in_string_{false};
  bool escaped_{false};
  uint8_t type_{FRAME_RESPONSE};
};

}  // namespace samduo
}  // namespace esphome
