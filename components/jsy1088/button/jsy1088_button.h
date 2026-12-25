#pragma once

#include "esphome/components/button/button.h"
#include "../jsy1088.h"

namespace esphome::jsy1088 {

class Jsy1088ResetEnergyButton : public button::Button, public Parented<Jsy1088Hub> {
 public:
  void set_channel(uint8_t channel) { this->channel_ = channel; }

 protected:
  void press_action() override;
  uint8_t channel_{0};
};

class Jsy1088RefreshButton : public button::Button, public Parented<Jsy1088Hub> {
 protected:
  void press_action() override;
};

}  // namespace esphome::jsy1088
