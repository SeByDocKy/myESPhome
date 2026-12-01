#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

#include "../vebus.h"

#ifdef USE_ESP32

namespace esphome {
namespace vebus {

class VEBusTxEnableSwitch : public switch_::Switch, public Component, public Parented<VEBusComponent> {
 public:
  // After the hub, which keeps transmission off until this point
  float get_setup_priority() const override { return setup_priority::DATA - 1.0f; }
  void setup() override { this->write_state(this->get_initial_state_with_restore_mode().value_or(false)); }

 protected:
  void write_state(bool state) override {
    const bool enabled = state && !this->parent_->is_listen_only();
    this->parent_->set_tx_enabled(enabled);
    this->publish_state(enabled);
  }
};

class VEBusEssFlagSwitch : public switch_::Switch, public Parented<VEBusComponent> {
 public:
  void set_bit(uint8_t bit) { this->bit_ = bit; }

 protected:
  void write_state(bool state) override {
    if (this->parent_->set_ess_flag(this->bit_, state))
      this->publish_state(state);
  }

  uint8_t bit_{0};
};

}  // namespace vebus
}  // namespace esphome

#endif  // USE_ESP32
