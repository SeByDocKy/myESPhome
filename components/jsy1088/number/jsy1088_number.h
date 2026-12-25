#pragma once

#include "../jsy1088.h"

namespace esphome::jsy1088 {

/// High byte of register 0x0004
class Jsy1088AddressNumber : public number::Number, public Parented<Jsy1088Hub> {
 protected:
  void control(float value) override;
};

}  // namespace esphome::jsy1088
