#pragma once

#include "../jsy1088.h"

namespace esphome::jsy1088 {

/// Relay output of one channel, forced on (0xFF00) or off (0xF000)
class Jsy1088RelaySwitch : public switch_::Switch, public Parented<Jsy1088Hub> {
 public:
  void set_channel(uint8_t channel) { this->channel_ = channel; }

 protected:
  void write_state(bool state) override;
  uint8_t channel_{0};
};

/// One bit of the alarm mask of the relay control register
class Jsy1088TripSwitch : public switch_::Switch, public Parented<Jsy1088Hub> {
 public:
  void set_target(uint8_t channel, AlarmType type) {
    this->channel_ = channel;
    this->type_ = type;
  }

 protected:
  void write_state(bool state) override;
  uint8_t channel_{0};
  AlarmType type_{AlarmType::VOLTAGE};
};

class Jsy1088BuzzerSwitch : public switch_::Switch, public Parented<Jsy1088Hub> {
 protected:
  void write_state(bool state) override;
};

}  // namespace esphome::jsy1088
