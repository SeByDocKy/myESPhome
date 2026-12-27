#pragma once

// Daren / BASEN BMS protocol (YD/T1363.3 style ASCII frames over RS485).
// Pure C++, no ESPHome dependency, so it can be unit tested on a PC.
//
//   ~ VER ADR CID1 CID2|RTN LENGTH INFO CHKSUM \r
//
// Every byte is sent as two hexadecimal ASCII characters (except '~' and '\r').

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace esphome {
namespace daren {

static const uint8_t PROTOCOL_VERSION = 0x22;
static const uint8_t CID1_BATTERY = 0x4A;

static const uint8_t CID2_REALTIME = 0x42;
static const uint8_t CID2_MANUFACTURER = 0x51;
static const uint8_t CID2_COUNTERS = 0x83;
static const uint8_t CID2_PARAMETERS = 0xB0;

static const uint8_t MODULE_MFG = 0x03;
static const uint8_t MODULE_CAPACITY = 0x04;

static const size_t MAX_CELLS = 32;
static const size_t MAX_TEMPERATURES = 8;
static const size_t STATUS_WORDS = 15;

// Index of each 16-bit status word of the realtime (0x42) reply.
enum StatusWord : uint8_t {
  STATUS_VOLTAGE = 0,
  STATUS_CURRENT,
  STATUS_TEMPERATURE,
  STATUS_ALARM,
  STATUS_FET,
  STATUS_CELL_OVP_LOW,
  STATUS_CELL_UVP_LOW,
  STATUS_CELL_OVA_LOW,
  STATUS_CELL_UVA_LOW,
  STATUS_BALANCE_LOW,
  STATUS_BALANCE_HIGH,
  STATUS_CELL_OVP_HIGH,
  STATUS_CELL_UVP_HIGH,
  STATUS_CELL_OVA_HIGH,
  STATUS_CELL_UVA_HIGH,
};

// LENGTH = 4-bit checksum + 12-bit number of INFO characters.
inline uint16_t length_field(uint16_t lenid) {
  const uint16_t sum = (lenid & 0x0F) + ((lenid >> 4) & 0x0F) + ((lenid >> 8) & 0x0F);
  return static_cast<uint16_t>((((~sum) + 1) & 0x0F) << 12) | (lenid & 0x0FFF);
}

// Two's complement of the sum of the ASCII codes between '~' and the checksum.
inline uint16_t checksum(const char *data, size_t len) {
  uint32_t sum = 0;
  for (size_t i = 0; i < len; i++)
    sum += static_cast<uint8_t>(data[i]);
  return static_cast<uint16_t>((~sum) + 1);
}

inline std::string build_request(uint8_t address, uint8_t cid2, const std::string &info) {
  char header[16];
  snprintf(header, sizeof(header), "%02X%02X%02X%02X%04X", PROTOCOL_VERSION, address, CID1_BATTERY, cid2,
           length_field(info.size()));
  std::string body = std::string(header) + info;
  char tail[8];
  snprintf(tail, sizeof(tail), "%04X\r", checksum(body.data(), body.size()));
  return "~" + body + tail;
}

// Sequential reader of hexadecimal fields. Once a read fails, ok() stays false.
class HexReader {
 public:
  HexReader(const std::string &data) : data_(data) {}

  uint32_t read(size_t bytes) {
    uint32_t value = 0;
    for (size_t i = 0; i < bytes * 2; i++) {
      if (this->pos_ >= this->data_.size()) {
        this->ok_ = false;
        return 0;
      }
      const char c = this->data_[this->pos_++];
      uint8_t nibble;
      if (c >= '0' && c <= '9') {
        nibble = c - '0';
      } else if (c >= 'A' && c <= 'F') {
        nibble = c - 'A' + 10;
      } else {
        this->ok_ = false;
        return 0;
      }
      value = (value << 4) | nibble;
    }
    return value;
  }
  uint8_t u8() { return this->read(1); }
  uint16_t u16() { return this->read(2); }
  int16_t s16() { return static_cast<int16_t>(this->read(2)); }
  uint32_t u32() { return this->read(4); }
  // ASCII string of `bytes` characters, without padding (spaces, NUL, 0xFF).
  std::string text(size_t bytes) {
    std::string out;
    for (size_t i = 0; i < bytes; i++) {
      const uint8_t c = this->u8();
      if (c >= 0x20 && c < 0x7F)
        out += static_cast<char>(c);
    }
    while (!out.empty() && out.back() == ' ')
      out.pop_back();
    return out;
  }
  bool ok() const { return this->ok_; }

 protected:
  const std::string &data_;
  size_t pos_{0};
  bool ok_{true};
};

enum class FrameError : uint8_t { NONE, FORMAT, CHECKSUM, LENGTH };

struct Frame {
  uint8_t address{0};
  uint8_t code{0};  // RTN in a reply (0 = OK), CID2 in a request
  std::string info;
};

// `raw` runs from '~' to the last checksum character ('\r' excluded).
inline FrameError parse_frame(const std::string &raw, Frame &frame) {
  if (raw.size() < 17 || raw[0] != '~')
    return FrameError::FORMAT;
  const std::string body = raw.substr(1, raw.size() - 5);
  const std::string tail = raw.substr(raw.size() - 4);
  HexReader check(tail);
  const uint16_t received = check.u16();
  if (!check.ok() || received != checksum(body.data(), body.size()))
    return FrameError::CHECKSUM;
  HexReader reader(body);
  reader.u8();  // version
  frame.address = reader.u8();
  const uint8_t cid1 = reader.u8();
  frame.code = reader.u8();
  const uint16_t length = reader.u16();
  if (!reader.ok() || cid1 != CID1_BATTERY)
    return FrameError::FORMAT;
  if (length != length_field(length & 0x0FFF) || (length & 0x0FFF) != body.size() - 12)
    return FrameError::LENGTH;
  frame.info = body.substr(12);
  return FrameError::NONE;
}

struct Realtime {
  float soc{0}, voltage{0}, current{0}, soh{0}, full_capacity{0}, remaining_capacity{0};
  float ambient_temperature{0}, pack_temperature{0}, mos_temperature{0};
  uint16_t cycles{0};
  uint8_t cell_count{0}, temperature_count{0};
  float cell[MAX_CELLS]{};
  float temperature[MAX_TEMPERATURES]{};
  uint16_t status[STATUS_WORDS]{};

  uint32_t balance_mask() const {
    return status[STATUS_BALANCE_LOW] | (static_cast<uint32_t>(status[STATUS_BALANCE_HIGH]) << 16);
  }
};

// Service 0x42. The layout depends on the number of cells and temperature probes.
inline bool parse_realtime(const std::string &info, Realtime &out) {
  HexReader r(info);
  r.u8();  // DATAFLAG
  out.soc = r.u16() / 100.0f;
  out.voltage = r.u16() / 100.0f;
  out.cell_count = r.u8();
  if (out.cell_count == 0 || out.cell_count > MAX_CELLS)
    return false;
  for (size_t i = 0; i < out.cell_count; i++)
    out.cell[i] = r.u16() / 1000.0f;
  out.ambient_temperature = r.s16() / 10.0f;
  out.pack_temperature = r.s16() / 10.0f;
  out.mos_temperature = r.s16() / 10.0f;
  out.temperature_count = r.u8();
  if (out.temperature_count > MAX_TEMPERATURES)
    return false;
  for (size_t i = 0; i < out.temperature_count; i++)
    out.temperature[i] = r.s16() / 10.0f;
  out.current = r.s16() / 100.0f;  // > 0 charging, < 0 discharging
  r.u16();                         // internal resistance
  out.soh = r.u16();
  r.u8();  // user defined
  out.full_capacity = r.u16() / 100.0f;
  out.remaining_capacity = r.u16() / 100.0f;
  out.cycles = r.u16();
  for (auto &word : out.status)
    word = r.u16();
  return r.ok();
}

struct Manufacturer {
  std::string hardware_type, product_code, project_code, software_version;
};

// Service 0x51
inline bool parse_manufacturer(const std::string &info, Manufacturer &out) {
  HexReader r(info);
  out.hardware_type = r.text(10);
  out.product_code = r.text(10);
  out.project_code = r.text(10);
  const uint8_t major = r.u8(), minor = r.u8(), patch = r.u8();
  char version[16];
  snprintf(version, sizeof(version), "%02u.%02u.%02u", major, minor, patch);
  out.software_version = version;
  return r.ok();
}

// Header of a service 0xB0 reply: B0, group, operation, module, function id, function length.
inline bool skip_parameter_header(HexReader &r, uint8_t module) {
  const uint8_t cid2 = r.u8();
  r.u8();
  r.u8();
  const uint8_t received_module = r.u8();
  r.u8();
  r.u8();
  return r.ok() && cid2 == CID2_PARAMETERS && received_module == module;
}

// Service 0xB0, module 3: only the pack serial number is used.
inline bool parse_serial_number(const std::string &info, std::string &out) {
  HexReader r(info);
  if (!skip_parameter_header(r, MODULE_MFG))
    return false;
  out = r.text(30);
  return r.ok();
}

struct Capacity {
  float design_capacity{0}, total_charge_capacity{0}, total_discharge_capacity{0};
  float total_charge_energy{0}, total_discharge_energy{0};
};

// Service 0xB0, module 4
inline bool parse_capacity(const std::string &info, Capacity &out) {
  HexReader r(info);
  if (!skip_parameter_header(r, MODULE_CAPACITY))
    return false;
  r.u16();  // remaining capacity (already in 0x42)
  r.u16();  // full capacity (already in 0x42)
  out.design_capacity = r.u16() / 100.0f;
  // Totals: 1 Ah per bit (the reference README says 0.01 Ah, which is not plausible
  // for its own example); energy: 0.01 kWh per bit. To be calibrated on hardware.
  out.total_charge_capacity = r.u32();
  out.total_discharge_capacity = r.u32();
  out.total_charge_energy = r.u16() / 100.0f;
  out.total_discharge_energy = r.u16() / 100.0f;
  return r.ok();
}

static const size_t COUNTER_COUNT = 8;

// Service 0x83
inline bool parse_counters(const std::string &info, uint16_t (&out)[COUNTER_COUNT]) {
  HexReader r(info);
  const uint8_t cid2 = r.u8();
  r.u8();  // operation
  for (auto &value : out)
    value = r.u16();
  return r.ok() && cid2 == CID2_COUNTERS;
}

// Active protections and alarms in clear text.
struct Flags {
  bool protection{false};
  bool alarm{false};
  std::string text;
};

struct FlagName {
  uint8_t word;
  uint8_t bit;
  bool protection;
  const char *name;
};

// Source: BASEN protocol document. Voltage bits 13/14 come from the dbus-serialbattery driver.
// Alarm status bits 5/6 only say that the LED/buzzer are enabled: they are not listed.
static const FlagName FLAG_NAMES[] = {
    {STATUS_VOLTAGE, 0, true, "cell overvoltage protection"},
    {STATUS_VOLTAGE, 1, true, "cell undervoltage protection"},
    {STATUS_VOLTAGE, 2, true, "pack overvoltage protection"},
    {STATUS_VOLTAGE, 3, true, "pack undervoltage protection"},
    {STATUS_VOLTAGE, 4, false, "cell overvoltage alarm"},
    {STATUS_VOLTAGE, 5, false, "cell undervoltage alarm"},
    {STATUS_VOLTAGE, 6, false, "pack overvoltage alarm"},
    {STATUS_VOLTAGE, 7, false, "pack undervoltage alarm"},
    {STATUS_VOLTAGE, 8, false, "cell voltage difference alarm"},
    {STATUS_VOLTAGE, 13, true, "blown fuse"},
    {STATUS_VOLTAGE, 14, true, "cell voltage difference protection"},
    {STATUS_CURRENT, 2, true, "charge overcurrent protection"},
    {STATUS_CURRENT, 3, true, "short circuit protection"},
    {STATUS_CURRENT, 4, true, "discharge overcurrent 1 protection"},
    {STATUS_CURRENT, 5, true, "discharge overcurrent 2 protection"},
    {STATUS_CURRENT, 6, false, "charge overcurrent alarm"},
    {STATUS_CURRENT, 7, false, "discharge overcurrent alarm"},
    {STATUS_TEMPERATURE, 0, true, "charge high temperature protection"},
    {STATUS_TEMPERATURE, 1, true, "charge low temperature protection"},
    {STATUS_TEMPERATURE, 2, true, "discharge high temperature protection"},
    {STATUS_TEMPERATURE, 3, true, "discharge low temperature protection"},
    {STATUS_TEMPERATURE, 4, true, "ambient high temperature protection"},
    {STATUS_TEMPERATURE, 5, true, "ambient low temperature protection"},
    {STATUS_TEMPERATURE, 6, true, "MOS high temperature protection"},
    {STATUS_TEMPERATURE, 7, true, "MOS low temperature protection"},
    {STATUS_TEMPERATURE, 8, false, "charge high temperature alarm"},
    {STATUS_TEMPERATURE, 9, false, "charge low temperature alarm"},
    {STATUS_TEMPERATURE, 10, false, "discharge high temperature alarm"},
    {STATUS_TEMPERATURE, 11, false, "discharge low temperature alarm"},
    {STATUS_TEMPERATURE, 12, false, "ambient high temperature alarm"},
    {STATUS_TEMPERATURE, 13, false, "ambient low temperature alarm"},
    {STATUS_TEMPERATURE, 14, false, "MOS high temperature alarm"},
    {STATUS_TEMPERATURE, 15, false, "MOS low temperature alarm"},
    {STATUS_ALARM, 0, false, "cell differential alarm"},
    {STATUS_ALARM, 1, false, "charge MOS damaged"},
    {STATUS_ALARM, 2, false, "SD card failure"},
    {STATUS_ALARM, 3, false, "SPI failure"},
    {STATUS_ALARM, 4, false, "EEPROM failure"},
    {STATUS_ALARM, 7, false, "low battery"},
    {STATUS_ALARM, 8, true, "MOS over temperature protection"},
    {STATUS_ALARM, 9, false, "MOS over temperature alarm"},
    {STATUS_ALARM, 10, false, "current limiting board failure"},
    {STATUS_ALARM, 11, false, "sampling failure"},
    {STATUS_ALARM, 12, false, "battery failure"},
    {STATUS_ALARM, 13, false, "NTC failure"},
    {STATUS_ALARM, 14, false, "charge MOS failure"},
    {STATUS_ALARM, 15, false, "discharge MOS failure"},
    {STATUS_FET, 2, false, "MOS failure (FET status bit 2)"},
    {STATUS_FET, 3, false, "MOS failure (FET status bit 3)"},
};

inline Flags decode_flags(const Realtime &data) {
  Flags flags;
  auto add = [&flags](const std::string &name, bool protection) {
    if (protection) {
      flags.protection = true;
    } else {
      flags.alarm = true;
    }
    if (!flags.text.empty())
      flags.text += ", ";
    flags.text += name;
  };
  for (const auto &flag : FLAG_NAMES) {
    if (data.status[flag.word] & (1u << flag.bit))
      add(flag.name, flag.protection);
  }
  // Per-cell flags, two words (cells 1-16 and 17-32) per kind.
  struct CellFlag {
    uint8_t low, high;
    bool protection;
    const char *name;
  };
  static const CellFlag CELL_FLAGS[] = {
      {STATUS_CELL_OVP_LOW, STATUS_CELL_OVP_HIGH, true, "overvoltage protection"},
      {STATUS_CELL_UVP_LOW, STATUS_CELL_UVP_HIGH, true, "undervoltage protection"},
      {STATUS_CELL_OVA_LOW, STATUS_CELL_OVA_HIGH, false, "overvoltage alarm"},
      {STATUS_CELL_UVA_LOW, STATUS_CELL_UVA_HIGH, false, "undervoltage alarm"},
  };
  for (const auto &flag : CELL_FLAGS) {
    const uint32_t mask = data.status[flag.low] | (static_cast<uint32_t>(data.status[flag.high]) << 16);
    for (size_t i = 0; i < MAX_CELLS; i++) {
      if (mask & (1UL << i))
        add("cell " + std::to_string(i + 1) + " " + flag.name, flag.protection);
    }
  }
  return flags;
}

}  // namespace daren
}  // namespace esphome
