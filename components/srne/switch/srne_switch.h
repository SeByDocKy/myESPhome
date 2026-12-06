#pragma once

#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/components/switch/switch.h"
#include "../srne.h"

namespace esphome::srne {

enum class SwitchKind : uint8_t {
  RELAY,        // writes 1 / 0 in the load on / off register
  MANUAL_LOAD,  // load put in manual mode, then switched on; off restores the previous mode
};

/// Load output of the controller (bit 0 of 0x010A). The state is the one read back from the controller.
class SrneSwitch : public switch_::Switch, public Component, public SrneItem, public Parented<SrneHub> {
 public:
  void dump_config() override;
  void set_kind(SwitchKind kind) { this->kind_ = kind; }
  void on_registers(const uint16_t *regs) override;

 protected:
  void write_state(bool state) override;

  SwitchKind kind_{SwitchKind::RELAY};
};

}  // namespace esphome::srne
