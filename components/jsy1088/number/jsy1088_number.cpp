#include "jsy1088_number.h"

namespace esphome::jsy1088 {

void Jsy1088AddressNumber::control(float value) {
  if (this->parent_->set_address(static_cast<uint8_t>(value)))
    this->publish_state(value);
}

}  // namespace esphome::jsy1088
