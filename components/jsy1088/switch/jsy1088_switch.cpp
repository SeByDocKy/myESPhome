#include "jsy1088_switch.h"

namespace esphome::jsy1088 {

void Jsy1088RelaySwitch::write_state(bool state) {
  if (this->parent_->set_relay(this->channel_, state))
    this->publish_state(state);
}

void Jsy1088TripSwitch::write_state(bool state) {
  if (this->parent_->set_trip(this->channel_, this->type_, state))
    this->publish_state(state);
}

void Jsy1088BuzzerSwitch::write_state(bool state) {
  if (this->parent_->write_setting(REG_BUZZER, state ? 1 : 0))
    this->publish_state(state);
}

}  // namespace esphome::jsy1088
