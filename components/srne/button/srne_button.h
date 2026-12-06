#pragma once

#include "esphome/core/helpers.h"
#include "esphome/components/button/button.h"
#include "../srne.h"

namespace esphome::srne {

enum class ButtonKind : uint8_t {
  REFRESH,   // read every register now
  LOAD_ON,   // load in manual mode, then on
  LOAD_OFF,  // load off, then previous mode restored
};

class SrneButton : public button::Button, public Parented<SrneHub> {
 public:
  void set_kind(ButtonKind kind) { this->kind_ = kind; }

 protected:
  void press_action() override;

  ButtonKind kind_{ButtonKind::REFRESH};
};

}  // namespace esphome::srne
